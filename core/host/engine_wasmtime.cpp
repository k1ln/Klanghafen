// Runs a .wasm module with Wasmtime, in development and release. Modules are loaded at run
// time, so they can be swapped while the plugin runs.
#include "engine.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include <wasmtime.h>

namespace hafen {
namespace {

// An export the module may have.
struct Function {
    wasmtime_func_t func {};
    bool present = false;
};

class Wasmtime final : public Engine {
public:
    ~Wasmtime() override
    {
        if (store_) wasmtime_store_delete(store_);
        if (module_) wasmtime_module_delete(module_);
        if (engine_) wasm_engine_delete(engine_);
    }

    bool load(const std::uint8_t* wasm, std::size_t size)
    {
        wasm_config_t* config = wasm_config_new();
        // Explicit bounds checks: a plugin must not install signal handlers in its host.
        wasmtime_config_signals_based_traps_set(config, false);
        wasmtime_config_macos_use_mach_ports_set(config, false);
        wasmtime_config_max_wasm_stack_set(config, 128 * 1024); // audio threads have small stacks
        // Compile on the calling thread. Wasmtime's compile threads outlive the plugin, and crash a
        // Windows host that unloads the DLL. Modules are small.
        wasmtime_config_parallel_compilation_set(config, false);
        engine_ = wasm_engine_new_with_config(config);

        if (!check(wasmtime_module_new(engine_, wasm, size, &module_), nullptr))
            return false;
        store_ = wasmtime_store_new(engine_, nullptr, nullptr);
        context_ = wasmtime_store_context(store_);

        wasm_trap_t* trap = nullptr;
        wasmtime_error_t* error = wasmtime_instance_new(context_, module_, nullptr, 0, &instance_, &trap);
        if (!check(error, trap))
            return false;
        wasmtime_extern_t memory;
        if (!find("memory", memory) || memory.kind != WASMTIME_EXTERN_MEMORY) {
            std::fprintf(stderr, "hafen: the DSP module does not export memory\n");
            return false;
        }
        memory_ = memory.of.memory;

        // The signature: parameters ':' result, with i = i32, I = i64, f = f32, d = f64.
        return required(prepare_, "hafen_prepare", "f:") && required(setParam_, "hafen_set_param", "if:")
            && required(process_, "hafen_process", "i:") && required(output_, "hafen_output", "ii:i")
            && optional(input_, "hafen_input", "ii:i") && optional(reset_, "hafen_reset", ":")
            && optional(noteOn_, "hafen_note_on", "iiif:") && optional(noteOff_, "hafen_note_off", "iiif:")
            && optional(expression_, "hafen_note_expression", "iiiif:") && optional(midi_, "hafen_midi", "iii:")
            && optional(midiOut_, "hafen_midi_out", "i:I") && optional(transport_, "hafen_transport", "dddiii:")
            && optional(offline_, "hafen_set_offline", "i:") && optional(latency_, "hafen_latency", ":i")
            && optional(tail_, "hafen_tail", ":i") && optional(display_, "hafen_display", ":i");
    }

    bool prepare(float sampleRate, const Layout& layout) override
    {
        wasmtime_val_raw_t arg {};
        arg.f32 = sampleRate;
        if (!call(prepare_, &arg, 1))
            return false;
        if (!layout.inputs.empty() && !input_.present) {
            std::fprintf(stderr, "hafen: the plugin has inputs, but the module has no hafen_input\n");
            return ok_ = false;
        }
        if (!buffers(input_, layout.inputs, in_) || !buffers(output_, layout.outputs, out_))
            return false;
        inputs_ = static_cast<int>(in_.size());
        outputs_ = static_cast<int>(out_.size());
        wasmtime_val_raw_t shown {};
        hasDisplay_ = display_.present;
        if (hasDisplay_ && !call(display_, &shown, 1))
            return false;
        displayAt_ = static_cast<std::uint32_t>(shown.i32);
        return true;
    }

    bool setParam(int id, float value) override
    {
        wasmtime_val_raw_t args[2] {};
        args[0].i32 = id;
        args[1].f32 = value;
        return call(setParam_, args, 2);
    }

    bool reset() override { return offer(reset_, nullptr, 0); }

    bool noteOn(int id, int channel, int key, float velocity) override { return note(noteOn_, id, channel, key, velocity); }
    bool noteOff(int id, int channel, int key, float velocity) override { return note(noteOff_, id, channel, key, velocity); }

    bool noteExpression(int id, int channel, int key, int expression, float value) override
    {
        wasmtime_val_raw_t args[5] {};
        args[0].i32 = id;
        args[1].i32 = channel;
        args[2].i32 = key;
        args[3].i32 = expression;
        args[4].f32 = value;
        return offer(expression_, args, 5);
    }

    bool midi(int status, int data1, int data2) override
    {
        wasmtime_val_raw_t args[3] {};
        args[0].i32 = status;
        args[1].i32 = data1;
        args[2].i32 = data2;
        return offer(midi_, args, 3);
    }

    std::int64_t midiOut(int index) override
    {
        wasmtime_val_raw_t arg {};
        arg.i32 = index;
        if (!midiOut_.present || !call(midiOut_, &arg, 1))
            return -1;
        return arg.i64;
    }

    bool transport(const Transport& t) override
    {
        wasmtime_val_raw_t args[6] {};
        args[0].f64 = t.tempo;
        args[1].f64 = t.beats;
        args[2].f64 = t.seconds;
        args[3].i32 = t.playing;
        args[4].i32 = t.numerator;
        args[5].i32 = t.denominator;
        return offer(transport_, args, 6);
    }

    bool setOffline(bool offline) override
    {
        wasmtime_val_raw_t arg {};
        arg.i32 = offline;
        return offer(offline_, &arg, 1);
    }

    int latency() override { return samples(latency_); }
    int tail() override { return samples(tail_); }

    bool display(float* into) override
    {
        constexpr std::uint64_t bytes = sizeof(float) * HAFEN_DISPLAY_SLOTS;
        if (!ok_ || !hasDisplay_ || displayAt_ % sizeof(float)
            || std::uint64_t { displayAt_ } + bytes > wasmtime_memory_data_size(context_, &memory_))
            return false;
        std::memcpy(into, wasmtime_memory_data(context_, &memory_) + displayAt_, bytes);
        return true;
    }

private:
    float* input(int channel) override
    {
        const auto c = static_cast<std::size_t>(channel);
        // A module that does not tell its buses apart hands out one buffer for several: the first
        // keeps it, or a silent sidechain would be written over the main input.
        for (std::size_t before = 0; before < c; ++before)
            if (in_[before] == in_[c])
                return spare_;
        return pointer(in_[c]);
    }
    float* output(int channel) override { return pointer(out_[static_cast<std::size_t>(channel)]); }

    bool run(int frames) override
    {
        wasmtime_val_raw_t arg {};
        arg.i32 = frames;
        return call(process_, &arg, 1);
    }

    // Checked at every use: the module's memory can grow and move.
    float* pointer(std::uint32_t offset)
    {
        const std::size_t size = wasmtime_memory_data_size(context_, &memory_);
        if (!ok_ || offset % sizeof(float) || std::uint64_t { offset } + sizeof(float) * HAFEN_MAX_FRAMES > size)
            return nullptr;
        return reinterpret_cast<float*>(wasmtime_memory_data(context_, &memory_) + offset);
    }

    bool buffers(Function& function, const std::vector<int>& buses, std::vector<std::uint32_t>& offsets)
    {
        offsets.clear();
        for (std::size_t bus = 0; bus < buses.size(); ++bus)
            for (int c = 0; c < buses[bus]; ++c) {
                wasmtime_val_raw_t args[2] {};
                args[0].i32 = static_cast<int>(bus);
                args[1].i32 = c;
                if (!call(function, args, 2))
                    return false;
                offsets.push_back(static_cast<std::uint32_t>(args[0].i32));
                if (!pointer(offsets.back())) {
                    std::fprintf(stderr, "hafen: bad buffer address for bus %zu channel %d\n", bus, c);
                    return ok_ = false;
                }
            }
        return true;
    }

    bool note(Function& function, int id, int channel, int key, float velocity)
    {
        wasmtime_val_raw_t args[4] {};
        args[0].i32 = id;
        args[1].i32 = channel;
        args[2].i32 = key;
        args[3].f32 = velocity;
        return offer(function, args, 4);
    }

    int samples(Function& function)
    {
        wasmtime_val_raw_t result {};
        if (!function.present || !call(function, &result, 1))
            return 0;
        return result.i32 < 0 ? 0 : result.i32;
    }

    // An optional function: nothing to do without it.
    bool offer(Function& function, wasmtime_val_raw_t* args, std::size_t count)
    {
        return function.present ? call(function, args, count) : ok_;
    }

    bool call(Function& function, wasmtime_val_raw_t* args, std::size_t count)
    {
        if (!ok_)
            return false;
        wasmtime_val_raw_t none {}; // Wasmtime wants an address even without arguments
        wasm_trap_t* trap = nullptr;
        wasmtime_error_t* error = wasmtime_func_call_unchecked(context_, &function.func,
            count ? args : &none, count ? count : 1, &trap);
        return ok_ = check(error, trap);
    }

    bool find(const char* name, wasmtime_extern_t& out)
    {
        return wasmtime_instance_export_get(context_, &instance_, name, std::strlen(name), &out);
    }

    bool required(Function& out, const char* name, const char* signature)
    {
        if (!optional(out, name, signature))
            return false;
        if (!out.present)
            std::fprintf(stderr, "hafen: the DSP module does not export %s\n", name);
        return out.present;
    }

    // False only if the export exists with the wrong type: calling it would be wrong.
    bool optional(Function& out, const char* name, const char* signature)
    {
        wasmtime_extern_t item;
        if (!find(name, item))
            return true;
        if (item.kind != WASMTIME_EXTERN_FUNC || signatureOf(item.of.func) != signature) {
            std::fprintf(stderr, "hafen: %s has the wrong type, see core/hafen_dsp.h\n", name);
            return false;
        }
        out = { item.of.func, true };
        return true;
    }

    std::string signatureOf(const wasmtime_func_t& func)
    {
        wasm_functype_t* type = wasmtime_func_type(context_, &func);
        std::string out;
        const auto append = [&out](const wasm_valtype_vec_t* values) {
            for (std::size_t i = 0; i < values->size; ++i) {
                const auto kind = wasm_valtype_kind(values->data[i]);
                out += kind == WASM_I32 ? 'i' : kind == WASM_I64 ? 'I' : kind == WASM_F32 ? 'f'
                     : kind == WASM_F64 ? 'd' : '?';
            }
        };
        append(wasm_functype_params(type));
        out += ':';
        append(wasm_functype_results(type));
        wasm_functype_delete(type);
        return out;
    }

    static bool check(wasmtime_error_t* error, wasm_trap_t* trap)
    {
        if (!error && !trap)
            return true;
        wasm_byte_vec_t message;
        if (error) {
            wasmtime_error_message(error, &message);
            wasmtime_error_delete(error);
        } else {
            wasm_trap_message(trap, &message);
            wasm_trap_delete(trap);
        }
        std::fprintf(stderr, "hafen: %.*s\n", static_cast<int>(message.size), message.data);
        wasm_byte_vec_delete(&message);
        return false;
    }

    wasm_engine_t* engine_ = nullptr;
    wasmtime_module_t* module_ = nullptr;
    wasmtime_store_t* store_ = nullptr;
    wasmtime_context_t* context_ = nullptr;
    wasmtime_instance_t instance_ {};
    wasmtime_memory_t memory_ {};
    Function prepare_, setParam_, process_, input_, output_, reset_, noteOn_, noteOff_, expression_,
        midi_, midiOut_, transport_, offline_, latency_, tail_, display_;
    std::uint32_t displayAt_ = 0;
    bool hasDisplay_ = false;
    std::vector<std::uint32_t> in_, out_;
    float spare_[HAFEN_MAX_FRAMES] {}; // an input the module has no buffer of its own for
    bool ok_ = true;
};

} // namespace

std::unique_ptr<Engine> makeWasmtimeEngine(const std::uint8_t* wasm, std::size_t size)
{
    auto engine = std::make_unique<Wasmtime>();
    if (!engine->load(wasm, size)) {
        std::fprintf(stderr, "hafen: cannot load the DSP module\n");
        return nullptr;
    }
    return engine;
}

} // namespace hafen
