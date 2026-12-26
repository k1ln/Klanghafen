// Lifecycle, parameters, state, latency, tail, offline rendering and the factory.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <clap/clap.h>

#include <clapwrapper/vst3.h> // after clap.h, which it does not include itself
#include <clapwrapper/wrapper_host.h>

#ifndef __wasm__
#include "dsp_wasm.h" // generated: the plugin's audio code
#endif
#ifdef HAFEN_APP
#include "app.h"
#endif
#include "entry.h"
#include "files.h"
#include "menu.h"
#include "plugin.h"
#include "presets.h"
#include "product.h"
#ifndef __wasm__
#include "base64.h"
#include "services.h"
#endif
#include "streams.h"
#ifdef __wasm__
#include "webview.h"
#endif

namespace hafen {
namespace {

// --- parameters
uint32_t paramCount(const clap_plugin_t*) { return Params::count; }

bool paramInfo(const clap_plugin_t* plugin, uint32_t index, clap_param_info_t* info)
{
    if (index >= Params::count)
        return false;
    const auto& p = manifest::params[index];
    *info = {};
    info->id = p.id;
    if (manifest::pool) { // 0..1 for the host; the loaded code says what it means
        const auto& slot = self(plugin).loaded.slots[index];
        info->flags = CLAP_PARAM_IS_AUTOMATABLE;
        std::snprintf(info->name, sizeof info->name, "%s", slot.used ? slot.name.c_str() : p.name);
        info->max_value = 1;
        info->default_value = slot.used ? pool::host({ true, slot.stepped, slot.min, slot.max }, slot.def) : 0;
        if (!self(plugin).starts.empty()) // a product: "reset" goes back to how it was made
            info->default_value = self(plugin).starts[index];
        return true;
    }
    info->flags = CLAP_PARAM_IS_AUTOMATABLE | (p.stepped ? CLAP_PARAM_IS_STEPPED : 0);
    std::snprintf(info->name, sizeof info->name, "%s", p.name);
    info->min_value = p.min;
    info->max_value = p.max;
    info->default_value = p.def;
    return true;
}

bool paramValue(const clap_plugin_t* plugin, clap_id id, double* out)
{
    const int i = Params::indexOf(id);
    if (i < 0)
        return false;
    *out = self(plugin).params.get(static_cast<std::size_t>(i));
    return true;
}

bool paramText(const clap_plugin_t* plugin, clap_id id, double value, char* out, uint32_t size)
{
    const int i = Params::indexOf(id);
    if (i < 0)
        return false;
    if (manifest::pool)
        return pool::text(self(plugin), static_cast<std::size_t>(i), value, out, size);
    const auto& p = manifest::params[static_cast<std::size_t>(i)];
    if (p.labels) {
        const auto n = std::llround(std::clamp(value, p.min, p.max) - p.min);
        std::snprintf(out, size, "%s", p.labels[n]);
    } else {
        std::snprintf(out, size, "%.*f%s%s", p.stepped ? 0 : 2, value, *p.unit ? " " : "", p.unit);
    }
    return true;
}

bool paramFromText(const clap_plugin_t* plugin, clap_id id, const char* text, double* out)
{
    const int i = Params::indexOf(id);
    if (i < 0)
        return false;
    if (manifest::pool)
        return pool::fromText(self(plugin), static_cast<std::size_t>(i), text, out);
    const auto& p = manifest::params[static_cast<std::size_t>(i)];
    for (int n = 0; p.labels && n <= static_cast<int>(p.max - p.min); ++n)
        if (!std::strcmp(text, p.labels[n])) {
            *out = p.min + n;
            return true;
        }
    return std::sscanf(text, "%lf", out) == 1;
}

void paramFlush(const clap_plugin_t* plugin, const clap_input_events_t* in, const clap_output_events_t* out)
{
    Plugin& s = self(plugin);
    s.params.toHost(out);
    for (uint32_t i = 0; i < in->size(in); ++i) {
        const auto* header = in->get(in, i);
        if (header->space_id != CLAP_CORE_EVENT_SPACE_ID || header->type != CLAP_EVENT_PARAM_VALUE)
            continue;
        const auto* e = reinterpret_cast<const clap_event_param_value_t*>(header);
        const int at = Params::indexOf(e->param_id);
        if (at >= 0)
            s.params.set(static_cast<std::size_t>(at), e->value); // process() sends it on
    }
}
const clap_plugin_params_t paramsExtension { paramCount, paramInfo, paramValue, paramText, paramFromText, paramFlush };

// --- state: "HFN2", how many, then (id, value) pairs
constexpr char magic[4] { 'H', 'F', 'N', '2' };
struct Entry {
    std::uint32_t id;
    float value;
};

bool stateSave(const clap_plugin_t* plugin, const clap_ostream_t* stream)
{
    const std::uint32_t count = Params::count;
    if (!writeAll(stream, magic, sizeof magic) || !writeAll(stream, &count, sizeof count))
        return false;
    for (std::size_t i = 0; i < Params::count; ++i) {
        const Entry entry { manifest::params[i].id, self(plugin).params.get(i) };
        if (!writeAll(stream, &entry, sizeof entry))
            return false;
    }
    return !manifest::pool || pool::save(self(plugin), stream);
}

// Parameters the state does not have keep their default; ids the plugin lost are skipped.
bool stateLoad(const clap_plugin_t* plugin, const clap_istream_t* stream)
{
    char head[4];
    std::uint32_t count = 0;
    if (!readAll(stream, head, sizeof head))
        return false;
#ifdef HAFEN_APP
    if (std::memcmp(head, magic, sizeof magic)) // not ours: what the plugin saved before
        return pool::import(self(plugin), stream, { head, sizeof head });
#endif
    if (std::memcmp(head, magic, sizeof magic)
        || !readAll(stream, &count, sizeof count) || count > 4096)
        return false;
    std::vector<Entry> entries(count);
    if (count && !readAll(stream, entries.data(), count * sizeof(Entry)))
        return false;
    for (const auto& entry : entries)
        if (!std::isfinite(entry.value))
            return false;

    Plugin& s = self(plugin);
    if (manifest::pool) {
        std::vector<std::pair<std::uint32_t, float>> values;
        for (const auto& entry : entries)
            values.emplace_back(entry.id, entry.value);
        return pool::load(s, stream, values);
    }
    for (std::size_t i = 0; i < Params::count; ++i)
        s.params.set(i, manifest::params[i].def);
    for (const auto& entry : entries)
        if (const int i = Params::indexOf(entry.id); i >= 0)
            s.params.set(static_cast<std::size_t>(i), entry.value);
    // Tell the host that parameter values changed.
    if (const auto* host = static_cast<const clap_host_params_t*>(s.host->get_extension(s.host, CLAP_EXT_PARAMS)))
        host->rescan(s.host, CLAP_PARAM_RESCAN_VALUES);
    return true;
}
const clap_plugin_state_t stateExtension { stateSave, stateLoad };

// --- latency, tail, offline rendering
uint32_t latencyGet(const clap_plugin_t* p) { return self(p).latency; }
const clap_plugin_latency_t latencyExtension { latencyGet };

uint32_t tailGet(const clap_plugin_t* p) { return self(p).tail; }
const clap_plugin_tail_t tailExtension { tailGet };

bool realtimeOnly(const clap_plugin_t*) { return false; }
bool renderMode(const clap_plugin_t* p, clap_plugin_render_mode mode)
{
    self(p).offline = mode == CLAP_RENDER_OFFLINE;
    return true;
}
const clap_plugin_render_t renderExtension { realtimeOnly, renderMode };

// --- plugin
bool stateLoad(const clap_plugin_t* plugin, const clap_istream_t* stream);

// A product starts with its own code and knobs; a project's state comes after and wins.
bool init(const clap_plugin_t* plugin)
{
    if (manifest::pool && product::identity()) {
        const std::string state = product::state();
        std::pair<const std::string*, std::size_t> at { &state, 0 };
        const clap_istream_t stream { &at, [](const clap_istream_t* s, void* out, uint64_t size) -> int64_t {
            auto& [from, done] = *static_cast<std::pair<const std::string*, std::size_t>*>(s->ctx);
            const auto n = std::min<std::size_t>(size, from->size() - done);
            std::memcpy(out, from->data() + done, n);
            done += n;
            return static_cast<int64_t>(n);
        } };
        stateLoad(plugin, &stream);
        Plugin& s = self(plugin);
        for (std::size_t i = 0; i < Params::count; ++i)
            s.starts.push_back(s.params.get(i));
    }
    return true;
}
void destroy(const clap_plugin_t* p) { delete &self(p); }

bool activate(const clap_plugin_t* p, double sampleRate, uint32_t, uint32_t)
{
    Plugin& s = self(p);
    const auto rate = static_cast<float>(sampleRate);
    s.sampleRate = sampleRate;
    s.engine.reset();
#ifdef HAFEN_DEV_WASM
    s.reloader = std::make_unique<Reloader>(HAFEN_DEV_WASM, rate, layout());
    s.engine = s.reloader->first();
#endif
    if (manifest::pool && !s.loaded.wasm.empty()) { // the code of this project
        s.engine = pool::build(s, rate);
        if (!s.engine) { // silence, and the project keeps it
            s.engine = makeSilentEngine();
            s.engine->prepare(rate, layout());
        }
    }
    if (!s.engine) { // the module built into the plugin
        s.engine = makeBuiltinEngine();
        if (!s.engine || !s.engine->prepare(rate, layout()))
            return false;
    }
    if (manifest::pool)
        pool::activated(s);
    // clap-wrapper's AAX connects only the main buses, but still passes a pointer for the others,
    // which leads nowhere. So under AAX they are treated as unconnected.
    const auto* wrapper = static_cast<const clap_wrapper_host_information_t*>(
        s.host->get_extension(s.host, CLAP_WRAPPER_HOST_INFORMATION));
    s.mainBusOnly = wrapper && !std::strcmp(wrapper->get_wrapper_flavor(s.host), CLAP_WRAPPER_HOST_FLAVOR_AAX);
    s.failed = false;
    s.restartAsked = false;
    s.sent.fill(std::numeric_limits<float>::quiet_NaN());
    sendParams(s);
    s.sentOffline = s.offline;
    s.failed = s.failed || !s.engine->setOffline(s.sentOffline);
    s.tail = static_cast<std::uint32_t>(s.engine->tail());

    const auto latency = static_cast<std::uint32_t>(s.engine->latency());
    if (latency != s.latency) {
        s.latency = latency;
        if (const auto* host = static_cast<const clap_host_latency_t*>(s.host->get_extension(s.host, CLAP_EXT_LATENCY)))
            host->changed(s.host);
    }
    return !s.failed;
}
void deactivate(const clap_plugin_t* p)
{
#ifdef HAFEN_DEV_WASM
    self(p).reloader.reset();
#endif
    if (manifest::pool)
        pool::deactivated(self(p));
    self(p).engine.reset();
}
bool startProcessing(const clap_plugin_t*) { return true; }
void stopProcessing(const clap_plugin_t*) {}
void reset(const clap_plugin_t* p)
{
    Plugin& s = self(p);
    if (s.engine && !s.failed)
        s.failed = !s.engine->reset();
}

// VST3 hosts only offer the note expressions a plugin names. Without this: pressure only.
uint32_t vst3MidiChannels(const clap_plugin_t*, uint32_t) { return 16; }
uint32_t vst3Expressions(const clap_plugin_t*) { return AS_VST3_NOTE_EXPRESSION_ALL; }
const clap_plugin_as_vst3_t vst3Extension { vst3MidiChannels, vst3Expressions };

const void* extension(const clap_plugin_t*, const char* id)
{
    if (!std::strcmp(id, CLAP_EXT_AUDIO_PORTS)) return &audioPorts;
    if (!std::strcmp(id, CLAP_EXT_NOTE_PORTS) && (manifest::midiIn || manifest::midiOut)) return &notePorts;
    if (!std::strcmp(id, CLAP_EXT_SURROUND) && hasSurround()) return &surround;
    if (!std::strcmp(id, CLAP_EXT_PARAMS)) return &paramsExtension;
    if (!std::strcmp(id, CLAP_EXT_STATE)) return &stateExtension;
    if (!std::strcmp(id, CLAP_EXT_LATENCY)) return &latencyExtension;
    if (!std::strcmp(id, CLAP_EXT_TAIL)) return &tailExtension;
    if (!std::strcmp(id, CLAP_EXT_RENDER)) return &renderExtension;
    if (!std::strcmp(id, CLAP_EXT_GUI)) return &guiExtension;
#ifdef __wasm__
    if (!std::strcmp(id, CLAP_EXT_WEBVIEW)) return &webviewExtension;
#endif
    if (!std::strcmp(id, CLAP_PLUGIN_AS_VST3) && manifest::midiIn) return &vst3Extension;
    if ((!std::strcmp(id, CLAP_EXT_PRESET_LOAD) || !std::strcmp(id, CLAP_EXT_PRESET_LOAD_COMPAT)) && presets::any())
        return &presets::loadExtension;
    return nullptr;
}
void onMainThread(const clap_plugin_t* p)
{
    if (manifest::pool)
        pool::collect(self(p));
}

// --- factory
const char* const features[] {
    manifest::instrument ? CLAP_PLUGIN_FEATURE_INSTRUMENT : CLAP_PLUGIN_FEATURE_AUDIO_EFFECT,
    manifest::outputs[0].channels == 1 ? CLAP_PLUGIN_FEATURE_MONO
    : manifest::outputs[0].channels == 2 ? CLAP_PLUGIN_FEATURE_STEREO : CLAP_PLUGIN_FEATURE_SURROUND,
    nullptr };

// Not const: a copy made as a product has names of its own (product.h).
clap_plugin_descriptor_t descriptor {
    CLAP_VERSION_INIT, manifest::id, manifest::name,
    manifest::vendor, "", "", "", manifest::version, "", features };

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
    if (manifest::pool)
        pool::init(*p);
    p->clap = { &descriptor, p, init, destroy, activate, deactivate, startProcessing,
                stopProcessing, reset, process, extension, onMainThread };
    return &p->clap;
}
const clap_plugin_factory_t factory { pluginCount, pluginDescriptor, create };

// What the VST3 wrapper is told: the vendor, and for a plugin replacing a JUCE one its class id.
const clap_plugin_info_as_vst3_t* vst3Info(const clap_plugin_factory_as_vst3*, uint32_t index)
{
    static const clap_plugin_info_as_vst3_t info { descriptor.vendor,
        manifest::hasComponentId && !product::identity()
            ? reinterpret_cast<const array_of_16_bytes*>(&manifest::componentId) : nullptr, nullptr };
    return index == 0 ? &info : nullptr;
}
clap_plugin_factory_as_vst3 vst3Factory { manifest::vendor, "", "", vst3Info };

} // namespace

std::unique_ptr<Engine> makeBuiltinEngine()
{
#ifdef __wasm__
    return makeCompiledEngine();
#else
    return makeWasmtimeEngine(dsp_wasm, sizeof dsp_wasm);
#endif
}

std::unique_ptr<Engine> makeLoadedEngine([[maybe_unused]] const std::uint8_t* wasm, [[maybe_unused]] std::size_t size)
{
#ifdef __wasm__
    return nullptr; // a WebCLAP cannot compile code
#else
#ifdef HAFEN_APP
    if (auto engine = app::makeEngine(wasm, size))
        return engine;
#endif
    return makeWasmtimeEngine(wasm, size);
#endif
}

Gui& guiOf(const clap_plugin_t* p) { return self(p).gui; }

#ifndef __wasm__
namespace {

// The copy starts with what a project would keep now, with `document` as the app's text.
std::string exportProduct(const clap_plugin_t* p, const std::string& text)
{
    // base64 of the name, the vendor, the app's text and the notary profile, then 1 to ask where and
    // the formats to make
    std::vector<std::string> words { {} };
    for (const char c : text)
        if (c == ' ')
            words.emplace_back();
        else
            words.back().push_back(c);
    words.resize(6);
    auto name = fromBase64(words[0]), vendor = fromBase64(words[1]), document = fromBase64(words[2]),
         notary = fromBase64(words[3]);
    if (!name || !vendor || !document || name->empty())
        return "{\"error\":\"The export was not understood.\"}";
    std::string state;
    const clap_ostream_t stream { &state, [](const clap_ostream_t* s, const void* data, uint64_t size) -> int64_t {
        static_cast<std::string*>(s->ctx)->append(static_cast<const char*>(data), size);
        return static_cast<int64_t>(size);
    } };
    Plugin& s = self(p);
    s.loaded.document.swap(*document);
    const bool saved = stateSave(p, &stream);
    s.loaded.document.swap(*document);
    std::vector<std::string> knobs; // the host's parameters, for the description of an LV2 plugin
    std::vector<double> values;
    for (std::size_t i = 0; i < Params::count; ++i) {
        const auto& slot = self(p).loaded.slots[i];
        knobs.push_back(slot.used && !slot.name.empty() ? slot.name : "Param " + std::to_string(i + 1));
        values.push_back(self(p).params.get(i));
    }
    return saved ? product::start(*name, *vendor, std::move(state), std::move(knobs), std::move(values), *notary,
        words[4] == "1", words[5])
                 : "{\"error\":\"The plugin's state could not be read.\"}";
}

} // namespace
#endif

ui::Callbacks uiCallbacks(const clap_plugin_t* p)
{
    ui::Callbacks callbacks;
    callbacks.file = ui::file;
    // What hafen.js asks for: "params" and "state", a change the user made to parameter `id`, a
    // note played in the window, or something about presets.
    callbacks.call = [p](const std::string& op, int id, double value, const std::string& text) -> std::string {
        Plugin& s = self(p);
        if (op == "menu" || op == "menu-pick") { // id: the parameter, value: the item picked
            // With a pool the page names a knob by its number, not by the host's id of it.
            const int i = manifest::pool ? id : Params::indexOf(id);
            if (i < 0 || i >= static_cast<int>(Params::count))
                return "{\"items\":[]}";
            const auto param = static_cast<clap_id>(manifest::params[static_cast<std::size_t>(i)].id);
            return op == "menu" ? openHostMenu(s.host, param, text)
                                : pickHostMenu(s.host, param, static_cast<clap_id>(value));
        }
        if (op.rfind("preset", 0) != 0 && op != "note" && manifest::pool) {
            std::string answer;
#ifndef __wasm__
            if (services::fromPage(op, text, answer))
                return answer;
            if (op == "export")
                return exportProduct(p, text);
            if (op == "export-result")
                return product::result(id);
            if (op == "keep-alive") { // the page goes on running while its window is closed
                s.gui.keep = id != 0;
                return "{}";
            }
#endif
            if (pool::fromPage(s, op, id, value, text, answer)) {
                if (op == "state") {
                    const std::string display = s.page.display();
                    answer += ",\"level\":" + s.page.level() + (display.empty() ? "" : ",\"display\":" + display) + "}";
                }
                return answer;
            }
        }
        if (op == "params")
            return manifest::paramsJson;
        if (op.rfind("preset", 0) == 0)
            return presets::fromPage(p, op, id != 0, text);
        if (op == "note" && (manifest::instrument || manifest::midiIn)) {
            s.page.note(id, value, manifest::pool); // id is the key, value the velocity
            s.host->request_process(s.host); // it may be asleep
            return s.params.json();
        }
        if (op == "state") {
            std::string state = s.params.json();
            state.pop_back(); // the closing brace
            const std::string display = s.page.display();
            return state + ",\"level\":" + s.page.level() + (display.empty() ? "" : ",\"display\":" + display) + "}";
        }
        const std::uint16_t type = op == "begin" ? CLAP_EVENT_PARAM_GESTURE_BEGIN
            : op == "set"                        ? CLAP_EVENT_PARAM_VALUE
            : op == "end"                        ? CLAP_EVENT_PARAM_GESTURE_END
                                                 : 0;
        const int i = Params::indexOf(id);
        if (type && i >= 0 && std::isfinite(value)) {
            s.params.fromUi(type, static_cast<std::size_t>(i), value);
            // Ask the host to collect it, also while audio is not running.
            if (const auto* host = static_cast<const clap_host_params_t*>(s.host->get_extension(s.host, CLAP_EXT_PARAMS)))
                host->request_flush(s.host);
        }
        return s.params.json();
    };
    return callbacks;
}

} // namespace hafen

bool hafenEntryInit(const char*)
{
    if (hafen::manifest::pool)
        if (const auto* as = hafen::product::identity()) {
            hafen::descriptor.id = as->id.c_str();
            hafen::descriptor.name = as->name.c_str();
            hafen::descriptor.vendor = hafen::vst3Factory.vendor = as->vendor.c_str();
        }
    return true;
}
void hafenEntryDeinit() {}
const void* hafenEntryFactory(const char* id)
{
    if (!std::strcmp(id, CLAP_PLUGIN_FACTORY_ID))
        return &hafen::factory;
    if (!std::strcmp(id, CLAP_PLUGIN_FACTORY_INFO_VST3))
        return &hafen::vst3Factory;
    return hafen::presets::factory(id);
}
