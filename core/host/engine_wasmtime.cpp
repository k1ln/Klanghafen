// Runs a .wasm module with Wasmtime, in development and release. Modules are loaded at run
// time, so they can be swapped while the plugin runs.
#include "engine.h"

#include <cstdint>
#include <cstdio>
#include <cstring>

#include <wasmtime.h>

namespace hafen {
namespace {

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
        wasmtime_extern_t memory;
        if (!check(error, trap) || !find("memory", WASMTIME_EXTERN_MEMORY, memory))
            return false;
        memory_ = memory.of.memory;
        return function("hafen_prepare", prepare_) && function("hafen_buffer", buffer_)
            && function("hafen_set_param", setParam_) && function("hafen_process", process_);
    }

    bool prepare(float sampleRate) override
    {
        wasmtime_val_raw_t arg {};
        arg.f32 = sampleRate;
        if (!call(prepare_, &arg, 1))
            return false;
        for (int c = 0; c < 2; ++c) {
            arg.i32 = c;
            if (!call(buffer_, &arg, 1))
                return false;
            offset_[c] = static_cast<std::uint32_t>(arg.i32);
        }
        return true;
    }

    bool setParam(int index, float value) override
    {
        wasmtime_val_raw_t args[2] {};
        args[0].i32 = index;
        args[1].f32 = value;
        return call(setParam_, args, 2);
    }

private:
    float* buffer(int channel) override
    {
        const std::uint64_t offset = offset_[channel];
        const std::size_t size = wasmtime_memory_data_size(context_, &memory_);
        if (!ok_ || offset % sizeof(float) || offset + sizeof(float) * HAFEN_MAX_FRAMES > size)
            return nullptr;
        return reinterpret_cast<float*>(wasmtime_memory_data(context_, &memory_) + offset);
    }

    bool run(int frames) override
    {
        wasmtime_val_raw_t arg {};
        arg.i32 = frames;
        return call(process_, &arg, 1);
    }

    bool call(const wasmtime_func_t& f, wasmtime_val_raw_t* args, std::size_t count)
    {
        if (!ok_)
            return false;
        wasm_trap_t* trap = nullptr;
        wasmtime_error_t* error = wasmtime_func_call_unchecked(context_, &f, args, count, &trap);
        return ok_ = check(error, trap);
    }

    bool find(const char* name, wasmtime_extern_kind_t kind, wasmtime_extern_t& out)
    {
        if (wasmtime_instance_export_get(context_, &instance_, name, std::strlen(name), &out) && out.kind == kind)
            return true;
        std::fprintf(stderr, "hafen: the DSP module does not export %s\n", name);
        return false;
    }

    bool function(const char* name, wasmtime_func_t& out)
    {
        wasmtime_extern_t item;
        if (!find(name, WASMTIME_EXTERN_FUNC, item))
            return false;
        out = item.of.func;
        return true;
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
    wasmtime_func_t prepare_ {}, buffer_ {}, setParam_ {}, process_ {};
    std::uint32_t offset_[2] {};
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
