#include "pool.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <locale>
#include <optional>
#include <sstream>

#include "plugin.h"
#include "streams.h"

namespace hafen::pool {
namespace {

// The most a project or the window may hand over.
constexpr std::size_t wasmLimit = 32u << 20, descriptionLimit = 1u << 20, documentLimit = 64u << 20;

std::vector<std::string> split(const std::string& text, char at)
{
    std::vector<std::string> out { "" };
    for (const char c : text)
        if (c == at)
            out.emplace_back();
        else
            out.back() += c;
    return out;
}

bool number(const std::string& text, double& out)
{
    std::istringstream in(text);
    in.imbue(std::locale::classic()); // the DAW's locale may use a comma
    return static_cast<bool>(in >> out) && std::isfinite(out);
}

std::optional<Slots> parse(const std::string& description)
{
    Slots slots(Params::count);
    for (const std::string& line : split(description, '\n')) {
        if (line.empty())
            continue;
        const auto field = split(line, '\t');
        double id = 0;
        Slot slot;
        if (field.size() != 8 || !number(field[0], id) || id != std::floor(id) || id < 0
            || id >= static_cast<double>(Params::count) || !number(field[1], slot.min) || !number(field[2], slot.max)
            || !number(field[3], slot.def) || !(slot.min < slot.max))
            return std::nullopt;
        slot.used = true;
        slot.def = std::clamp(slot.def, slot.min, slot.max);
        slot.stepped = field[4] == "1";
        slot.name = field[5];
        slot.unit = field[6];
        if (!field[7].empty())
            slot.labels = split(field[7], '|');
        slots[static_cast<std::size_t>(id)] = std::move(slot);
    }
    return slots;
}

std::vector<Range> rangesOf(const Slots& slots)
{
    std::vector<Range> out(slots.size());
    for (std::size_t i = 0; i < slots.size(); ++i)
        out[i] = { slots[i].used, slots[i].stepped, slots[i].min, slots[i].max };
    return out;
}

Range rangeOf(const Slot& slot) { return { slot.used, slot.stepped, slot.min, slot.max }; }

std::string quote(const std::string& text)
{
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (static_cast<unsigned char>(c) < 0x20) {
            char escaped[8];
            std::snprintf(escaped, sizeof escaped, "\\u%04x", c);
            out += escaped;
        } else {
            out += c;
        }
    }
    return out + '"';
}

std::string json(double value) // no locale in JSON
{
    const long long n = std::llround(std::clamp(value, -1.0e12, 1.0e12) * 10000.0);
    char text[48];
    std::snprintf(text, sizeof text, "%s%lld.%04lld", n < 0 ? "-" : "", std::llabs(n) / 10000, std::llabs(n) % 10000);
    return text;
}

std::optional<std::string> base64(const std::string& text)
{
    std::string out;
    unsigned bits = 0, count = 0;
    for (const char c : text) {
        const int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26
            : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : c == '=' ? -2 : -1;
        if (v == -2)
            break;
        if (v < 0)
            return std::nullopt;
        bits = (bits << 6) | static_cast<unsigned>(v);
        if ((count += 6) >= 8)
            out += static_cast<char>((bits >> (count -= 8)) & 0xff);
    }
    return out;
}

template <class Extension>
const Extension* hostExtension(const Plugin& s, const char* id)
{
    return static_cast<const Extension*>(s.host->get_extension(s.host, id));
}

// Names, ranges and values are new: tell the host and the window.
void changed(Plugin& s)
{
    ++s.loaded.version;
    if (const auto* params = hostExtension<clap_host_params_t>(s, CLAP_EXT_PARAMS))
        params->rescan(s.host, CLAP_PARAM_RESCAN_INFO | CLAP_PARAM_RESCAN_TEXT | CLAP_PARAM_RESCAN_VALUES);
}

void defaults(Plugin& s)
{
    for (std::size_t i = 0; i < Params::count; ++i)
        s.params.set(i, host(rangeOf(s.loaded.slots[i]), s.loaded.slots[i].def));
}

// Puts the module for the current code where the audio thread will find it.
bool offer(Plugin& s)
{
    collect(s);
    if (!s.loaded.active)
        return true; // activate() builds it
    auto swap = std::make_unique<Swap>();
    swap->engine = build(s, static_cast<float>(s.sampleRate));
    if (!swap->engine)
        return false;
    swap->ranges = rangesOf(s.loaded.slots);
    delete s.loaded.next.exchange(swap.release()); // one the audio thread never took
    s.host->request_process(s.host);
    return true;
}

// New code from the window. It stays only if it can be run.
bool replace(Plugin& s, std::vector<std::uint8_t> wasm, std::string description)
{
    auto slots = parse(description);
    if (!slots || wasm.empty() || wasm.size() > wasmLimit || description.size() > descriptionLimit)
        return false;
    // Tried first, also while inactive: broken code must not replace working code.
    auto trial = makeLoadedEngine(wasm.data(), wasm.size());
    if (!trial || !trial->prepare(static_cast<float>(s.sampleRate), layout()))
        return false;
    trial.reset();
    s.loaded.wasm = std::move(wasm);
    s.loaded.description = std::move(description);
    s.loaded.slots = std::move(*slots);
    defaults(s);
    const bool ok = offer(s);
    changed(s);
    if (const auto* state = hostExtension<clap_host_state_t>(s, CLAP_EXT_STATE))
        state->mark_dirty(s.host);
    return ok;
}

std::string paramsJson(const Plugin& s)
{
    std::string out = std::string("{\"name\":") + quote(manifest::name) + ",\"instrument\":"
        + (manifest::instrument ? "true" : "false") + ",\"code\":" + std::to_string(s.loaded.version) + ",\"params\":[";
    bool first = true;
    for (std::size_t i = 0; i < Params::count; ++i) {
        const Slot& slot = s.loaded.slots[i];
        if (!slot.used)
            continue;
        out += std::string(first ? "" : ",") + "{\"id\":" + std::to_string(i) + ",\"name\":" + quote(slot.name)
            + ",\"min\":" + json(slot.min) + ",\"max\":" + json(slot.max) + ",\"default\":" + json(slot.def)
            + ",\"unit\":" + quote(slot.unit);
        if (slot.stepped)
            out += ",\"steps\":true";
        if (!slot.labels.empty()) {
            out += ",\"labels\":[";
            for (std::size_t n = 0; n < slot.labels.size(); ++n)
                out += (n ? "," : "") + quote(slot.labels[n]);
            out += "]";
        }
        out += "}";
        first = false;
    }
    return out + "]}";
}

// The values of the used slots, in the order of paramsJson.
std::string valuesJson(const Plugin& s)
{
    std::string out = "{\"values\":[";
    bool first = true;
    for (std::size_t i = 0; i < Params::count; ++i)
        if (s.loaded.slots[i].used) {
            out += (first ? "" : ",") + json(real(rangeOf(s.loaded.slots[i]), s.params.get(i)));
            first = false;
        }
    return out + "],\"code\":" + std::to_string(s.loaded.version);
}

bool writeChunk(const clap_ostream_t* stream, const void* data, std::size_t size)
{
    const auto length = static_cast<std::uint32_t>(size);
    return writeAll(stream, &length, sizeof length) && writeAll(stream, data, size);
}

template <class Bytes>
bool readChunk(const clap_istream_t* stream, Bytes& out, std::size_t limit)
{
    std::uint32_t length = 0;
    if (!readAll(stream, &length, sizeof length) || length > limit)
        return false;
    out.resize(length);
    return !length || readAll(stream, out.data(), length);
}

} // namespace

double real(const Range& range, double host)
{
    const double value = range.min + std::clamp(host, 0.0, 1.0) * (range.max - range.min);
    return range.stepped ? std::round(value) : value;
}

double host(const Range& range, double real)
{
    return std::clamp((real - range.min) / (range.max - range.min), 0.0, 1.0);
}

void init(Plugin& s)
{
    s.loaded.slots = parse(manifest::builtin).value_or(Slots(Params::count));
    s.loaded.ranges = rangesOf(s.loaded.slots);
    defaults(s);
}

std::unique_ptr<Engine> build(Plugin& s, float sampleRate)
{
    auto engine = s.loaded.wasm.empty() ? makeBuiltinEngine() : makeLoadedEngine(s.loaded.wasm.data(), s.loaded.wasm.size());
    if (engine && !engine->prepare(sampleRate, layout()))
        engine.reset();
    return engine;
}

void activated(Plugin& s)
{
    s.loaded.ranges = rangesOf(s.loaded.slots);
    s.loaded.active = true;
}

void deactivated(Plugin& s)
{
    s.loaded.active = false;
    delete s.loaded.next.exchange(nullptr);
    collect(s);
}

void collect(Plugin& s) { delete s.loaded.old.exchange(nullptr); }

bool take(Plugin& s)
{
    if (s.loaded.old.load()) // the previous one is not freed yet; try again next block
        return false;
    Swap* next = s.loaded.next.exchange(nullptr);
    if (!next)
        return false;
    s.engine.swap(next->engine);
    s.loaded.ranges.swap(next->ranges);
    s.loaded.old.store(next);
    s.host->request_callback(s.host); // onMainThread frees it
    return true;
}

bool fromPage(Plugin& s, const std::string& op, int id, double value, const std::string& text, std::string& answer)
{
    if (op == "params") {
        answer = paramsJson(s);
    } else if (op == "state") {
        answer = valuesJson(s); // the caller closes the object
    } else if (op == "document") {
        answer = "{\"document\":" + quote(s.loaded.document) + "}";
    } else if (op == "document-set") {
        auto decoded = base64(text);
        const bool ok = decoded && decoded->size() <= documentLimit;
        if (ok && *decoded != s.loaded.document) {
            s.loaded.document = std::move(*decoded);
            if (const auto* state = hostExtension<clap_host_state_t>(s, CLAP_EXT_STATE))
                state->mark_dirty(s.host);
        }
        answer = ok ? "{\"ok\":true}" : "{\"ok\":false}";
    } else if (op == "load") { // base64 of the module, a space, base64 of the description
        const auto space = text.find(' ');
        const auto wasm = base64(text.substr(0, space));
        const auto description = base64(space == std::string::npos ? "" : text.substr(space + 1));
        const bool ok = wasm && description && replace(s, { wasm->begin(), wasm->end() }, *description);
        answer = ok ? "{\"ok\":true}" : "{\"ok\":false}";
    } else {
        const std::uint16_t type = op == "begin" ? CLAP_EVENT_PARAM_GESTURE_BEGIN
            : op == "set"                        ? CLAP_EVENT_PARAM_VALUE
            : op == "end"                        ? CLAP_EVENT_PARAM_GESTURE_END
                                                 : 0;
        if (!type)
            return false;
        const int i = Params::indexOf(id);
        if (i >= 0 && s.loaded.slots[static_cast<std::size_t>(i)].used && std::isfinite(value)) {
            const auto range = rangeOf(s.loaded.slots[static_cast<std::size_t>(i)]);
            s.params.fromUi(type, static_cast<std::size_t>(i), host(range, value));
            if (const auto* params = hostExtension<clap_host_params_t>(s, CLAP_EXT_PARAMS))
                params->request_flush(s.host);
        }
        answer = valuesJson(s) + "}";
    }
    return true;
}

bool text(const Plugin& s, std::size_t i, double value, char* out, std::uint32_t size)
{
    const Slot& slot = s.loaded.slots[i];
    if (!slot.used) {
        std::snprintf(out, size, "-");
        return true;
    }
    const double v = real(rangeOf(slot), value);
    const auto n = static_cast<std::size_t>(std::max(0.0, std::round(v - slot.min)));
    if (n < slot.labels.size())
        std::snprintf(out, size, "%s", slot.labels[n].c_str());
    else
        std::snprintf(out, size, "%.*f%s%s", slot.stepped ? 0 : 2, v, slot.unit.empty() ? "" : " ", slot.unit.c_str());
    return true;
}

bool fromText(const Plugin& s, std::size_t i, const char* text, double* value)
{
    const Slot& slot = s.loaded.slots[i];
    double v = 0;
    if (!slot.used) { // shown as "-". Hosts expect text back from all parameters or none
        *value = 0;
        return std::strcmp(text, "-") == 0;
    }
    for (std::size_t n = 0; n < slot.labels.size(); ++n)
        if (slot.labels[n] == text) {
            *value = host(rangeOf(slot), slot.min + static_cast<double>(n));
            return true;
        }
    if (std::sscanf(text, "%lf", &v) != 1)
        return false;
    *value = host(rangeOf(slot), v);
    return true;
}

bool save(const Plugin& s, const clap_ostream_t* stream)
{
    return writeAll(stream, "CODE", 4) && writeChunk(stream, s.loaded.description.data(), s.loaded.description.size())
        && writeChunk(stream, s.loaded.wasm.data(), s.loaded.wasm.size())
        && writeChunk(stream, s.loaded.document.data(), s.loaded.document.size());
}

bool load(Plugin& s, const clap_istream_t* stream, const std::vector<std::pair<std::uint32_t, float>>& values)
{
    char head[4];
    std::string description, document;
    std::vector<std::uint8_t> wasm;
    if (!readAll(stream, head, sizeof head) || std::memcmp(head, "CODE", 4)
        || !readChunk(stream, description, descriptionLimit) || !readChunk(stream, wasm, wasmLimit)
        || !readChunk(stream, document, documentLimit))
        return false;
    // Code that cannot be run is kept all the same: saving the project again must not lose it.
    auto slots = parse(wasm.empty() ? std::string(manifest::builtin) : description);
    s.loaded.slots = slots.value_or(Slots(Params::count));
    s.loaded.wasm = std::move(wasm);
    s.loaded.description = std::move(description);
    s.loaded.document = std::move(document);
    defaults(s);
    for (const auto& [id, value] : values)
        if (const int i = Params::indexOf(id); i >= 0)
            s.params.set(static_cast<std::size_t>(i), value);
    if (!offer(s) && s.loaded.active) { // silence, not the previous project's sound
        auto swap = std::make_unique<Swap>();
        swap->engine = makeSilentEngine();
        swap->engine->prepare(static_cast<float>(s.sampleRate), layout());
        swap->ranges = rangesOf(s.loaded.slots);
        delete s.loaded.next.exchange(swap.release());
    }
    changed(s);
    return true;
}

} // namespace hafen::pool
