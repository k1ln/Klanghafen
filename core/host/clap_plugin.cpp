// A CLAP effect around one DSP module. Milestone 0: one hard-coded parameter.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>

#include <clap/clap.h>
#if defined(__aarch64__)
#include <arm_acle.h>
#elif defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#endif

#include "dsp_wasm.h" // generated: the plugin's audio code
#include "engine.h"
#include "entry.h"
#include "files.h"
#include "gui.h"
#include "params.h"
#ifdef HAFEN_DEV_WASM
#include "reload.h"
#endif

namespace {

using hafen::Params;
constexpr clap_id gainId = Params::gainId;
constexpr double gainMin = Params::gainMin, gainMax = Params::gainMax, gainDefault = Params::gainDefault;

struct Plugin {
    clap_plugin_t clap {};
    const clap_host_t* host = nullptr;
    std::unique_ptr<hafen::Engine> engine;
#ifdef HAFEN_DEV_WASM
    std::unique_ptr<hafen::Reloader> reloader; // development builds: replaces the engine
#endif
    Params params;
    hafen::Gui gui;
    float sent = 0; // what the engine has; audio thread
    bool failed = false;
};

Plugin& self(const clap_plugin_t* p) { return *static_cast<Plugin*>(p->plugin_data); }

void readEvent(Plugin& p, const clap_event_header_t* e)
{
    if (e->space_id != CLAP_CORE_EVENT_SPACE_ID || e->type != CLAP_EVENT_PARAM_VALUE)
        return;
    const auto* v = reinterpret_cast<const clap_event_param_value_t*>(e);
    if (v->param_id == gainId)
        p.params.set(v->value);
}

// --- audio ports: one stereo in, one stereo out
uint32_t portCount(const clap_plugin_t*, bool) { return 1; }
bool portGet(const clap_plugin_t*, uint32_t index, bool isInput, clap_audio_port_info_t* info)
{
    if (index != 0)
        return false;
    *info = {};
    info->id = isInput ? 0 : 1;
    std::snprintf(info->name, sizeof info->name, "%s", isInput ? "Input" : "Output");
    info->flags = CLAP_AUDIO_PORT_IS_MAIN;
    info->channel_count = 2;
    info->port_type = CLAP_PORT_STEREO;
    info->in_place_pair = isInput ? 1 : 0;
    return true;
}
const clap_plugin_audio_ports_t audioPorts { portCount, portGet };

// --- parameters
uint32_t paramCount(const clap_plugin_t*) { return 1; }
bool paramInfo(const clap_plugin_t*, uint32_t index, clap_param_info_t* info)
{
    if (index != 0)
        return false;
    *info = {};
    info->id = gainId;
    info->flags = CLAP_PARAM_IS_AUTOMATABLE;
    std::snprintf(info->name, sizeof info->name, "Gain");
    info->min_value = gainMin;
    info->max_value = gainMax;
    info->default_value = gainDefault;
    return true;
}
bool paramValue(const clap_plugin_t* p, clap_id id, double* out)
{
    if (id != gainId)
        return false;
    *out = self(p).params.gain.load();
    return true;
}
bool paramText(const clap_plugin_t*, clap_id, double value, char* out, uint32_t size)
{
    std::snprintf(out, size, "%.2f dB", value);
    return true;
}
bool paramFromText(const clap_plugin_t*, clap_id, const char* text, double* out)
{
    return std::sscanf(text, "%lf", out) == 1;
}
void paramFlush(const clap_plugin_t* p, const clap_input_events_t* in, const clap_output_events_t* out)
{
    self(p).params.toHost(out);
    for (uint32_t i = 0; i < in->size(in); ++i)
        readEvent(self(p), in->get(in, i));
}
const clap_plugin_params_t paramsExtension { paramCount, paramInfo, paramValue, paramText, paramFromText, paramFlush };

// --- state
struct State {
    char magic[4] { 'H', 'F', 'N', '1' };
    float gain = 0;
};

// Hosts may move fewer bytes per call than asked for.
bool writeAll(const clap_ostream_t* stream, const void* data, size_t size)
{
    for (auto* at = static_cast<const char*>(data); size > 0;) {
        const int64_t n = stream->write(stream, at, size);
        if (n <= 0)
            return false;
        at += n;
        size -= static_cast<size_t>(n);
    }
    return true;
}
bool readAll(const clap_istream_t* stream, void* data, size_t size)
{
    for (auto* at = static_cast<char*>(data); size > 0;) {
        const int64_t n = stream->read(stream, at, size);
        if (n <= 0)
            return false;
        at += n;
        size -= static_cast<size_t>(n);
    }
    return true;
}

bool stateSave(const clap_plugin_t* p, const clap_ostream_t* stream)
{
    State saved;
    saved.gain = self(p).params.gain.load();
    return writeAll(stream, &saved, sizeof saved);
}
bool stateLoad(const clap_plugin_t* p, const clap_istream_t* stream)
{
    State loaded;
    if (!readAll(stream, &loaded, sizeof loaded) || std::memcmp(loaded.magic, State {}.magic, 4) != 0
        || !(loaded.gain >= gainMin && loaded.gain <= gainMax))
        return false;
    Plugin& s = self(p);
    s.params.set(loaded.gain);
    // Tell the host that parameter values changed.
    if (const auto* host = static_cast<const clap_host_params_t*>(s.host->get_extension(s.host, CLAP_EXT_PARAMS)))
        host->rescan(s.host, CLAP_PARAM_RESCAN_VALUES);
    return true;
}
const clap_plugin_state_t state { stateSave, stateLoad };

// --- plugin
bool init(const clap_plugin_t*) { return true; }
void destroy(const clap_plugin_t* p) { delete &self(p); }

bool activate(const clap_plugin_t* p, double sampleRate, uint32_t, uint32_t)
{
    Plugin& s = self(p);
    const auto rate = static_cast<float>(sampleRate);
    s.engine.reset();
#ifdef HAFEN_DEV_WASM
    s.reloader = std::make_unique<hafen::Reloader>(HAFEN_DEV_WASM, rate);
    s.engine = s.reloader->first();
#endif
    if (!s.engine) { // the module built into the plugin
        s.engine = hafen::makeWasmtimeEngine(dsp_wasm, sizeof dsp_wasm);
        if (!s.engine || !s.engine->prepare(rate))
            return false;
    }
    s.sent = s.params.gain.load();
    s.failed = false;
    return s.engine->setParam(0, s.sent);
}
void deactivate(const clap_plugin_t* p)
{
#ifdef HAFEN_DEV_WASM
    self(p).reloader.reset();
#endif
    self(p).engine.reset();
}
bool startProcessing(const clap_plugin_t*) { return true; }
void stopProcessing(const clap_plugin_t*) {}
void reset(const clap_plugin_t*) {}

// Very small numbers (reverb and filter tails) are slow to compute. Treat them as zero
// while processing, and give the host its setting back.
struct FlushDenormals {
#if defined(__aarch64__)
    uint64_t before = __builtin_arm_rsr64("fpcr");
    FlushDenormals() { __builtin_arm_wsr64("fpcr", before | (uint64_t { 1 } << 24)); }
    ~FlushDenormals() { __builtin_arm_wsr64("fpcr", before); }
#elif defined(__x86_64__) || defined(_M_X64)
    unsigned before = _mm_getcsr();
    FlushDenormals() { _mm_setcsr(before | 0x8040); } // FTZ and DAZ
    ~FlushDenormals() { _mm_setcsr(before); }
#endif
};

clap_process_status process(const clap_plugin_t* p, const clap_process_t* data)
{
    const FlushDenormals flushDenormals;
    Plugin& s = self(p);
    s.params.toHost(data->out_events);
    if (data->audio_inputs_count < 1 || data->audio_outputs_count < 1)
        return CLAP_PROCESS_CONTINUE;
    const auto& in = data->audio_inputs[0];
    auto& out = data->audio_outputs[0];
    if (in.channel_count < 2 || out.channel_count < 2 || !in.data32 || !out.data32)
        return CLAP_PROCESS_ERROR;

#ifdef HAFEN_DEV_WASM
    if (s.reloader && s.reloader->take(s.engine)) {
        s.failed = false; // a new module gets a new chance
        s.sent = std::numeric_limits<float>::quiet_NaN(); // differs from any value: send them again
    }
#endif

    for (int c = 0; c < 2; ++c)
        if (in.data32[c] != out.data32[c])
            std::memcpy(out.data32[c], in.data32[c], sizeof(float) * data->frames_count);

    // Split the block at each event, so automation is sample accurate.
    const auto* events = data->in_events;
    const uint32_t count = events->size(events);
    uint32_t next = 0;
    for (uint32_t done = 0; done < data->frames_count;) {
        while (next < count && events->get(events, next)->time <= done)
            readEvent(s, events->get(events, next++));
        uint32_t end = data->frames_count;
        if (next < count)
            end = std::min(end, events->get(events, next)->time);

        const float gain = s.params.gain.load();
        if (!s.failed && gain != s.sent)
            s.failed = !s.engine->setParam(0, s.sent = gain);
        if (!s.failed)
            s.failed = !s.engine->process(out.data32[0] + done, out.data32[1] + done, static_cast<int>(end - done));
        done = end;
    }
    if (s.failed) // silence rather than garbage
        for (int c = 0; c < 2; ++c)
            std::memset(out.data32[c], 0, sizeof(float) * data->frames_count);
    return CLAP_PROCESS_CONTINUE;
}

const void* extension(const clap_plugin_t*, const char* id)
{
    if (!std::strcmp(id, CLAP_EXT_AUDIO_PORTS)) return &audioPorts;
    if (!std::strcmp(id, CLAP_EXT_PARAMS)) return &paramsExtension;
    if (!std::strcmp(id, CLAP_EXT_STATE)) return &state;
    if (!std::strcmp(id, CLAP_EXT_GUI)) return &hafen::guiExtension;
    return nullptr;
}
void onMainThread(const clap_plugin_t*) {}

// --- factory
const char* const features[] { CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_STEREO, nullptr };

const clap_plugin_descriptor_t descriptor {
    CLAP_VERSION_INIT, HAFEN_PLUGIN_ID, HAFEN_PLUGIN_NAME,
    "Klanghafen", "", "", "", "0.1.0", "", features };

uint32_t pluginCount(const clap_plugin_factory_t*) { return 1; }
const clap_plugin_descriptor_t* pluginDescriptor(const clap_plugin_factory_t*, uint32_t i)
{
    return i == 0 ? &descriptor : nullptr;
}
const clap_plugin_t* create(const clap_plugin_factory_t*, const clap_host_t* host, const char* id)
{
    if (std::strcmp(id, descriptor.id) != 0)
        return nullptr;
    auto* p = new Plugin;
    p->host = host;
    p->clap = { &descriptor, p, init, destroy, activate, deactivate, startProcessing,
                stopProcessing, reset, process, extension, onMainThread };
    return &p->clap;
}
const clap_plugin_factory_t factory { pluginCount, pluginDescriptor, create };

} // namespace

namespace hafen {

Gui& guiOf(const clap_plugin_t* p) { return self(p).gui; }

ui::Callbacks uiCallbacks(const clap_plugin_t* p)
{
    ui::Callbacks callbacks;
    callbacks.file = ui::file;
    // What hafen.js asks for: "state", or a change the user made: "begin", "set", "end".
    callbacks.call = [p](const std::string& op, int index, double value) {
        Plugin& s = self(p);
        const std::uint16_t type = op == "begin" ? CLAP_EVENT_PARAM_GESTURE_BEGIN
            : op == "set"                        ? CLAP_EVENT_PARAM_VALUE
            : op == "end"                        ? CLAP_EVENT_PARAM_GESTURE_END
                                                 : 0;
        if (type && index == 0 && std::isfinite(value)) {
            s.params.fromUi(type, value);
            // Ask the host to collect it, also while audio is not running.
            if (const auto* host = static_cast<const clap_host_params_t*>(s.host->get_extension(s.host, CLAP_EXT_PARAMS)))
                host->request_flush(s.host);
        }
        return s.params.json();
    };
    return callbacks;
}

} // namespace hafen

bool hafenEntryInit(const char*) { return true; }
void hafenEntryDeinit() {}
const void* hafenEntryFactory(const char* id)
{
    return std::strcmp(id, CLAP_PLUGIN_FACTORY_ID) ? nullptr : &factory;
}
