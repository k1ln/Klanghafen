// Loads a built .clap the way a DAW does, plays audio and events into it and checks what comes
// out.   plugin_test <file.clap or its binary> <gain|compressor|synth|probe>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <clap/clap.h>
#include <clapwrapper/wrapper_host.h> // after clap.h

#include "choc/platform/choc_DynamicLibrary.h"

namespace {

int failures = 0;

void check(bool ok, const char* what)
{
    failures += !ok;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}

bool near(double a, double b, double tolerance) { return std::fabs(a - b) <= tolerance; }

// A host that offers nothing but what is needed to see restart requests.
bool restartRequested = false;

const void* hostExtension(const clap_host_t*, const char*) { return nullptr; }
void hostRestart(const clap_host_t*) { restartRequested = true; }
void hostIgnore(const clap_host_t*) {}

const clap_host_t host { CLAP_VERSION, nullptr, "plugin_test", "", "", "1", hostExtension, hostRestart,
                         hostIgnore, hostIgnore };

union Event {
    clap_event_header_t header;
    clap_event_param_value_t param;
    clap_event_note_t note;
    clap_event_note_expression_t expression;
    clap_event_midi_t midi;
};

clap_event_header_t headerOf(std::uint32_t size, std::uint32_t time, std::uint16_t type)
{
    return { size, time, CLAP_CORE_EVENT_SPACE_ID, type, 0 };
}

Event param(std::uint32_t time, clap_id id, double value)
{
    Event e {};
    e.param = { headerOf(sizeof e.param, time, CLAP_EVENT_PARAM_VALUE), id, nullptr, -1, -1, -1, -1, value };
    return e;
}

Event note(std::uint32_t time, std::uint16_t type, std::int16_t key, std::int32_t id)
{
    Event e {};
    e.note = { headerOf(sizeof e.note, time, type), id, 0, 0, key, 1.0 };
    return e;
}

Event tuning(std::uint32_t time, std::int16_t key, std::int32_t id, double semitones)
{
    Event e {};
    e.expression = { headerOf(sizeof e.expression, time, CLAP_EVENT_NOTE_EXPRESSION), CLAP_NOTE_EXPRESSION_TUNING,
                     id, 0, 0, key, semitones };
    return e;
}

Event midi(std::uint32_t time, std::uint8_t status, std::uint8_t data1, std::uint8_t data2)
{
    Event e {};
    e.midi = { headerOf(sizeof e.midi, time, CLAP_EVENT_MIDI), 0, { status, data1, data2 } };
    return e;
}

using Channels = std::vector<std::vector<float>>;

struct Output {
    Channels audio; // of the first output bus
    std::vector<Event> events;
};

class Plugin {
public:
    static constexpr std::uint32_t blockSize = 512;

    Plugin(const clap_plugin_factory_t* factory)
    {
        const auto* descriptor = factory->get_plugin_descriptor(factory, 0);
        plugin = factory->create_plugin(factory, &host, descriptor->id);
        ok = plugin && plugin->init(plugin) && activate();
    }

    ~Plugin()
    {
        if (!plugin)
            return;
        deactivate();
        plugin->destroy(plugin);
    }

    bool activate() { return plugin->activate(plugin, 48000, 1, blockSize) && plugin->start_processing(plugin); }

    void deactivate()
    {
        plugin->stop_processing(plugin);
        plugin->deactivate(plugin);
    }

    template <class Extension>
    const Extension* extension(const char* id) const
    {
        return static_cast<const Extension*>(plugin->get_extension(plugin, id));
    }

    double value(clap_id id) const
    {
        double v = std::nan("");
        extension<clap_plugin_params_t>(CLAP_EXT_PARAMS)->get_value(plugin, id, &v);
        return v;
    }

    // Plays `frames`, in blocks, into `outputs` channels. `inputs` holds each bus as constant
    // levels, one per channel; `impulse` adds 0.01 to the first input at that frame.
    Output run(std::uint32_t frames, const std::vector<std::vector<float>>& inputs, int outputs,
               const std::vector<Event>& events = {}, const clap_event_transport_t* transport = nullptr,
               int impulse = -1)
    {
        Output result;
        result.audio.assign(static_cast<std::size_t>(outputs), {});
        for (std::uint32_t at = 0; at < frames; at += blockSize) {
            const std::uint32_t n = std::min(blockSize, frames - at);

            std::vector<Channels> in;
            for (const auto& bus : inputs) {
                in.emplace_back();
                for (const float level : bus)
                    in.back().emplace_back(n, level);
            }
            if (impulse >= static_cast<int>(at) && impulse < static_cast<int>(at + n))
                in[0][0][static_cast<std::size_t>(impulse) - at] += 0.01f;
            Channels out(static_cast<std::size_t>(outputs), std::vector<float>(n, 123.0f));

            std::vector<std::vector<float*>> pointers;
            std::vector<clap_audio_buffer_t> inBuffers;
            pointers.reserve(in.size() + 1);
            for (auto& bus : in) {
                pointers.emplace_back();
                for (auto& channel : bus)
                    pointers.back().push_back(channel.data());
                inBuffers.push_back({ pointers.back().data(), nullptr,
                                      static_cast<std::uint32_t>(pointers.back().size()), 0, 0 });
            }
            pointers.emplace_back();
            for (auto& channel : out)
                pointers.back().push_back(channel.data());
            clap_audio_buffer_t outBuffer { pointers.back().data(), nullptr,
                                            static_cast<std::uint32_t>(outputs), 0, 0 };

            std::vector<Event> now;
            for (const Event& e : events)
                if (e.header.time >= at && e.header.time < at + n) {
                    now.push_back(e);
                    now.back().header.time -= at;
                }
            const clap_input_events_t inEvents { &now,
                [](const clap_input_events_t* list) {
                    return static_cast<std::uint32_t>(static_cast<std::vector<Event>*>(list->ctx)->size());
                },
                [](const clap_input_events_t* list, std::uint32_t i) -> const clap_event_header_t* {
                    return &(*static_cast<std::vector<Event>*>(list->ctx))[i].header;
                } };
            std::vector<Event> made;
            const clap_output_events_t outEvents { &made,
                [](const clap_output_events_t* list, const clap_event_header_t* e) {
                    Event copy {};
                    std::memcpy(&copy, e, std::min<std::size_t>(sizeof copy, e->size));
                    static_cast<std::vector<Event>*>(list->ctx)->push_back(copy);
                    return true;
                } };

            const clap_process_t process { at, n, transport, inBuffers.data(), &outBuffer,
                                           static_cast<std::uint32_t>(inBuffers.size()), 1, &inEvents, &outEvents };
            if (plugin->process(plugin, &process) == CLAP_PROCESS_ERROR)
                ok = false;

            for (std::size_t c = 0; c < out.size(); ++c)
                result.audio[c].insert(result.audio[c].end(), out[c].begin(), out[c].end());
            for (Event& e : made) {
                e.header.time += at;
                result.events.push_back(e);
            }
        }
        return result;
    }

    const clap_plugin_t* plugin = nullptr;
    bool ok = false;
};

float peak(const std::vector<float>& samples, std::size_t from = 0)
{
    float worst = 0;
    for (std::size_t i = from; i < samples.size(); ++i)
        worst = std::max(worst, std::fabs(samples[i]));
    return worst;
}

int risingCrossings(const std::vector<float>& samples)
{
    int n = 0;
    for (std::size_t i = 1; i < samples.size(); ++i)
        n += samples[i - 1] < 0 && samples[i] >= 0;
    return n;
}

// Under AAX the wrapper's pointer for a second bus leads nowhere: the plugin must not follow it.
void aax(const clap_plugin_factory_t* factory)
{
    static const clap_wrapper_host_information_t information {
        [](const clap_host_t*) -> const char* { return CLAP_WRAPPER_HOST_FLAVOR_AAX; },
        [](const clap_host_t*) -> const char* { return "test"; } };
    const clap_host_t wrapper { CLAP_VERSION, nullptr, "plugin_test", "", "", "1",
        [](const clap_host_t*, const char* id) -> const void* {
            return std::strcmp(id, CLAP_WRAPPER_HOST_INFORMATION) ? nullptr : &information;
        },
        hostRestart, hostIgnore, hostIgnore };
    const auto* plugin = factory->create_plugin(factory, &wrapper,
                                                factory->get_plugin_descriptor(factory, 0)->id);
    check(plugin && plugin->init(plugin) && plugin->activate(plugin, 48000, 1, 512)
              && plugin->start_processing(plugin),
          "starts as AAX");

    std::vector<float> left(512, 0.05f), right(512, 0.05f), outLeft(512), outRight(512); // under the threshold
    float *in[] { left.data(), right.data() }, *out[] { outLeft.data(), outRight.data() };
    clap_audio_buffer_t inputs[2] { { in, nullptr, 2, 0, 0 },
                                    { reinterpret_cast<float**>(std::uintptr_t { 16 }), nullptr, 2, 0, 0 } };
    clap_audio_buffer_t output { out, nullptr, 2, 0, 0 };
    const clap_input_events_t events { nullptr, [](const clap_input_events_t*) -> std::uint32_t { return 0; },
                                       [](const clap_input_events_t*, std::uint32_t) -> const clap_event_header_t* {
                                           return nullptr;
                                       } };
    const clap_output_events_t made { nullptr, [](const clap_output_events_t*, const clap_event_header_t*) { return true; } };
    clap_process_t data {};
    data.frames_count = 512;
    data.audio_inputs = inputs;
    data.audio_inputs_count = 2;
    data.audio_outputs = &output;
    data.audio_outputs_count = 1;
    data.in_events = &events;
    data.out_events = &made;
    plugin->process(plugin, &data);
    check(near(outLeft[511], 0.05, 1e-4), "plays its main bus and leaves the sidechain alone");
    plugin->stop_processing(plugin);
    plugin->deactivate(plugin);
    plugin->destroy(plugin);
}

void gain(const clap_plugin_factory_t* factory)
{
    Plugin p(factory);
    check(p.ok, "starts");
    const Output out = p.run(256, { { 0.5f, 0.5f } }, 2, { param(100, 0, -20) });
    const auto& left = out.audio[0];
    check(left[0] == 0.5f && left[99] == 0.5f, "nothing changes before the event");
    check(left[100] < 0.499f, "the change starts at the event's sample");
    check(near(left[255], 0.05, 1e-4), "-20 dB is reached");

    std::string saved;
    const auto* state = p.extension<clap_plugin_state_t>(CLAP_EXT_STATE);
    const clap_ostream_t write { &saved, [](const clap_ostream_t* s, const void* data, std::uint64_t size) {
        static_cast<std::string*>(s->ctx)->append(static_cast<const char*>(data), size);
        return static_cast<std::int64_t>(size);
    } };
    check(state->save(p.plugin, &write), "saves its state");

    struct Reader { const std::string& data; std::size_t at = 0; } reader { saved };
    const clap_istream_t read { &reader, [](const clap_istream_t* s, void* into, std::uint64_t size) {
        auto& r = *static_cast<Reader*>(s->ctx);
        const auto n = std::min<std::size_t>({ static_cast<std::size_t>(size), r.data.size() - r.at, 3 }); // short reads
        std::memcpy(into, r.data.data() + r.at, n);
        r.at += n;
        return static_cast<std::int64_t>(n);
    } };
    Plugin q(factory);
    check(state->load(q.plugin, &read) && near(q.value(0), -20, 1e-4), "a new instance loads it");
    check(near(q.run(64, { { 0.5f, 0.5f } }, 2).audio[1][0], 0.05, 1e-4), "and plays with it at once");
}

void compressor(const clap_plugin_factory_t* factory)
{
    Plugin p(factory);
    check(p.ok, "starts");
    const auto* ports = p.extension<clap_plugin_audio_ports_t>(CLAP_EXT_AUDIO_PORTS);
    check(ports->count(p.plugin, true) == 2 && ports->count(p.plugin, false) == 1, "has a sidechain input");

    // Key on the sidechain. 0 dB there is 18 dB over the threshold: at 4:1, 13.5 dB of reduction.
    const std::vector<std::vector<float>> loud { { 0.25f, 0.25f }, { 1.0f, 1.0f } };
    const std::vector<std::vector<float>> quiet { { 0.25f, 0.25f }, { 0.0f, 0.0f } };
    Output out = p.run(48000, loud, 2, { param(0, 6, 1) });
    check(near(out.audio[0].back(), 0.25 * std::pow(10.0, -13.5 / 20), 5e-4), "the sidechain turns the input down");
    out = p.run(48000, quiet, 2);
    check(near(out.audio[1].back(), 0.25, 1e-3), "a silent sidechain leaves it alone");
    out = p.run(4800, { { 0.25f, 0.25f } }, 2);
    check(near(out.audio[0].back(), 0.25, 1e-3), "so does an unconnected one");

    const auto* latency = p.extension<clap_plugin_latency_t>(CLAP_EXT_LATENCY);
    check(latency->get(p.plugin) == 0 && !restartRequested, "no latency without lookahead");
    p.run(512, quiet, 2, { param(0, 5, 1) });
    check(restartRequested, "lookahead asks the host for a restart");
    p.deactivate();
    check(p.activate() && latency->get(p.plugin) == 240, "and then reports 5 ms of latency");
    check(p.extension<clap_plugin_tail_t>(CLAP_EXT_TAIL)->get(p.plugin) == 240, "and the same tail");
    out = p.run(1024, { { 0.0f, 0.0f }, { 0.0f, 0.0f } }, 2, {}, nullptr, 10);
    check(out.audio[0][250] == 0.01f && out.audio[0][10] == 0.0f, "the audio really is that late");
}

// The factory presets of plugin.json, the way a DAW finds and loads them.
void presets(const clap_plugin_entry_t* entry, const clap_plugin_factory_t* factory)
{
    struct Found { std::vector<std::string> names, keys; } found;
    const auto* discovery = static_cast<const clap_preset_discovery_factory_t*>(
        entry->get_factory(CLAP_PRESET_DISCOVERY_FACTORY_ID));
    check(discovery && discovery->count(discovery) == 1, "offers preset discovery");
    if (!discovery)
        return;
    const clap_preset_discovery_indexer_t indexer {
        CLAP_VERSION, "plugin_test", "", "", "1", nullptr,
        [](const clap_preset_discovery_indexer_t*, const clap_preset_discovery_filetype_t*) { return true; },
        [](const clap_preset_discovery_indexer_t*, const clap_preset_discovery_location_t*) { return true; },
        [](const clap_preset_discovery_indexer_t*, const clap_preset_discovery_soundpack_t*) { return true; },
        [](const clap_preset_discovery_indexer_t*, const char*) -> const void* { return nullptr; } };
    const auto* provider = discovery->create(discovery, &indexer, discovery->get_descriptor(discovery, 0)->id);
    check(provider && provider->init(provider), "with a provider");

    clap_preset_discovery_metadata_receiver_t receiver {};
    receiver.receiver_data = &found;
    receiver.begin_preset = [](const clap_preset_discovery_metadata_receiver_t* r, const char* name, const char* key) {
        static_cast<Found*>(r->receiver_data)->names.emplace_back(name);
        static_cast<Found*>(r->receiver_data)->keys.emplace_back(key);
        return true;
    };
    receiver.add_plugin_id = [](const clap_preset_discovery_metadata_receiver_t*, const clap_universal_plugin_id_t*) {};
    receiver.set_flags = [](const clap_preset_discovery_metadata_receiver_t*, uint32_t) {};
    provider->get_metadata(provider, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, &receiver);
    provider->destroy(provider);
    check(found.names == std::vector<std::string> { "Gentle", "Punchy", "Ducking" }, "that lists them in order");
    if (found.keys.size() != 3)
        return;

    Plugin p(factory);
    const auto* load = p.extension<clap_plugin_preset_load_t>(CLAP_EXT_PRESET_LOAD);
    const auto use = [&](std::size_t i) {
        return load->from_location(p.plugin, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, found.keys[i].c_str());
    };
    check(load && use(2) && near(p.value(0), -30, 1e-4) && near(p.value(1), 8, 1e-4) && near(p.value(6), 1, 0),
          "loads one");
    check(use(0) && near(p.value(0), -18, 1e-4) && near(p.value(6), 0, 0),
          "what a preset leaves out goes back to its default");
    check(!load->from_location(p.plugin, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "9999")
              && near(p.value(1), 2, 1e-4),
          "an unknown one changes nothing");
}

void synth(const clap_plugin_factory_t* factory)
{
    Plugin p(factory);
    check(p.ok, "starts");
    const auto* ports = p.extension<clap_plugin_audio_ports_t>(CLAP_EXT_AUDIO_PORTS);
    const auto* notes = p.extension<clap_plugin_note_ports_t>(CLAP_EXT_NOTE_PORTS);
    check(ports->count(p.plugin, true) == 0 && notes->count(p.plugin, true) == 1, "takes notes, not audio");

    Output out = p.run(4800, {}, 2, { param(0, 0, 0), note(100, CLAP_EVENT_NOTE_ON, 69, 5) });
    bool silent = true;
    for (int i = 0; i <= 100; ++i) // a sine starts at 0, on the note's own sample
        silent = silent && out.audio[0][static_cast<std::size_t>(i)] == 0;
    check(silent && out.audio[0][101] != 0, "a note starts on its sample");
    check(near(risingCrossings(p.run(48000, {}, 2).audio[0]), 440, 2), "A4 sounds at 440 Hz");
    out = p.run(48000, {}, 2, { tuning(0, 69, 5, 12) });
    check(near(risingCrossings(out.audio[1]), 880, 2), "note expression bends it an octave up");
    out = p.run(24000, {}, 2, { note(0, CLAP_EVENT_NOTE_OFF, 69, 5) });
    check(peak(out.audio[0]) > 0 && peak(out.audio[0], 12000) == 0, "it fades out after the note off");

    out = p.run(4800, {}, 2, { midi(0, 0x90, 60, 100) });
    check(peak(out.audio[0]) > 0.1f, "MIDI notes play too");
    out = p.run(24000, {}, 2, { midi(0, 0x80, 60, 0) });
    check(peak(out.audio[0], 12000) == 0, "and stop");
}

void probe(const clap_plugin_factory_t* factory)
{
    Plugin p(factory);
    check(p.ok, "starts");

    const auto* surround = p.extension<clap_plugin_surround_t>(CLAP_EXT_SURROUND);
    std::uint8_t map[16] {};
    const std::uint8_t expected[] { CLAP_SURROUND_FL, CLAP_SURROUND_FR, CLAP_SURROUND_FC,
                                    CLAP_SURROUND_LFE, CLAP_SURROUND_BL, CLAP_SURROUND_BR };
    check(surround && surround->get_channel_map(p.plugin, false, 0, map, sizeof map) == 6
              && !std::memcmp(map, expected, 6),
          "says it is 5.1");

    const std::vector<std::vector<float>> in { { 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f } };
    Output out = p.run(64, in, 6);
    bool through = true;
    for (std::size_t c = 0; c < 6; ++c)
        through = through && out.audio[c][63] == in[0][c];
    check(through, "all six channels arrive in order");

    out = p.run(1024, in, 6, { note(37, CLAP_EVENT_NOTE_ON, 60, -1), note(700, CLAP_EVENT_NOTE_OFF, 60, -1) });
    check(out.events.size() == 2 && out.events[0].header.type == CLAP_EVENT_NOTE_ON && out.events[0].note.key == 67
              && out.events[0].header.time == 37 && out.events[1].header.type == CLAP_EVENT_NOTE_OFF
              && out.events[1].header.time == 700,
          "MIDI comes back out, on its sample");

    clap_event_transport_t transport {};
    transport.header = headerOf(sizeof transport, 0, CLAP_EVENT_TRANSPORT);
    transport.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | CLAP_TRANSPORT_IS_PLAYING;
    transport.tempo = 90;
    transport.song_pos_beats = 8 * CLAP_BEATTIME_FACTOR;
    out = p.run(64, in, 6, { param(0, 0, 1) }, &transport);
    check(out.audio[0][0] == 90 && out.audio[1][0] == 8 && out.audio[3][0] == 1, "sees tempo and position");

    const auto* render = p.extension<clap_plugin_render_t>(CLAP_EXT_RENDER);
    check(out.audio[2][0] == 0 && render->set(p.plugin, CLAP_RENDER_OFFLINE)
              && p.run(64, in, 6).audio[2][0] == 1,
          "is told about offline rendering");

    // Key 127 makes the test module send NaN and infinity, as a filter that blew up would.
    out = p.run(64, in, 6, { param(0, 0, 0), note(0, CLAP_EVENT_NOTE_ON, 127, -1) });
    bool quiet = true;
    for (const float value : out.audio[0])
        quiet = quiet && value == 0.0f;
    check(quiet && out.audio[1][63] == 0.2f, "what is no number reaches the host as silence");
}

} // namespace

namespace {

// A stream over a string, for state.
struct Bytes {
    std::string data;
    std::size_t at = 0;

    void add(const void* from, std::size_t size) { data.append(static_cast<const char*>(from), size); }
    void chunk(const std::string& bytes)
    {
        const auto length = static_cast<std::uint32_t>(bytes.size());
        add(&length, sizeof length);
        data += bytes;
    }
};

bool save(const Plugin& p, Bytes& into)
{
    const clap_ostream_t stream { &into, [](const clap_ostream_t* s, const void* data, std::uint64_t size) {
        const auto n = std::min<std::uint64_t>(size, 1000); // hosts may take less than asked for
        static_cast<Bytes*>(s->ctx)->add(data, n);
        return static_cast<std::int64_t>(n);
    } };
    return p.extension<clap_plugin_state_t>(CLAP_EXT_STATE)->save(p.plugin, &stream);
}

bool load(const Plugin& p, Bytes from)
{
    const clap_istream_t stream { &from, [](const clap_istream_t* s, void* data, std::uint64_t size) {
        auto& bytes = *static_cast<Bytes*>(s->ctx);
        const auto n = std::min<std::uint64_t>({ size, 1000, bytes.data.size() - bytes.at });
        std::memcpy(data, bytes.data.data() + bytes.at, n);
        bytes.at += n;
        return static_cast<std::int64_t>(n);
    } };
    return p.extension<clap_plugin_state_t>(CLAP_EXT_STATE)->load(p.plugin, &stream);
}

// A project of the pool plugin: two values, a description, a module and the app's text.
Bytes project(const std::string& module, float drive, float offset)
{
    Bytes out;
    out.data = "HFN2";
    const std::uint32_t count = 2;
    out.add(&count, sizeof count);
    for (std::uint32_t id = 0; id < count; ++id) {
        const float value = id ? offset : drive;
        out.add(&id, sizeof id);
        out.add(&value, sizeof value);
    }
    out.data += "CODE";
    out.chunk("0\t0\t4\t2\t0\tDrive\tx\t\n1\t-1\t1\t0\t0\tOffset\t\t\n");
    out.chunk(module);
    out.chunk("the app's own text");
    return out;
}

// Code that is replaced while the plugin runs.
void pool(const clap_plugin_factory_t* factory, const char* other)
{
    std::ifstream file(other, std::ios::binary);
    const std::string module { std::istreambuf_iterator<char>(file), {} };
    check(!module.empty(), "has a second module to load");

    Plugin p(factory);
    check(p.ok, "starts");
    const auto* params = p.extension<clap_plugin_params_t>(CLAP_EXT_PARAMS);
    const auto name = [&](const Plugin& of, std::uint32_t index) {
        clap_param_info_t info {};
        params->get_info(of.plugin, index, &info);
        return std::string(info.name);
    };
    const auto shown = [&](const Plugin& of, clap_id id) {
        char text[64] {};
        params->value_to_text(of.plugin, id, of.value(id), text, sizeof text);
        return std::string(text);
    };
    const std::vector<std::vector<float>> in { { 0.25f, 0.25f } };
    check(params->count(p.plugin) == 8 && name(p, 0) == "Level" && name(p, 1) == "Param 2", "the host sees the pool");
    check(p.value(0) == 0.5 && shown(p, 0) == "1.00", "the built-in code's default, as 0..1");
    check(p.run(64, in, 2).audio[0][63] == 0.25f, "and the built-in code plays");

    // While it runs: drive 0.75 of 0..4 is 3, offset 0.75 of -1..1 is 0.5.
    check(load(p, project(module, 0.75f, 0.75f)), "loads a project with other code");
    check(name(p, 0) == "Drive" && name(p, 1) == "Offset" && shown(p, 0) == "3.00 x", "the knobs are the new code's");
    check(near(p.run(64, in, 2).audio[0][63], 0.25 * 3 + 0.5, 1e-6), "and it plays, with its own ranges");
    check(near(p.run(64, in, 2, { param(0, 0, 0.25) }).audio[1][63], 0.25 * 1 + 0.5, 1e-6), "automation is 0..1");
    double value = 0;
    check(params->text_to_value(p.plugin, 0, "2", &value) && value == 0.5, "typed values are in the code's range");

    Bytes saved;
    check(save(p, saved) && saved.data.find("the app's own text") != std::string::npos, "saves the project");
    Plugin q(factory);
    check(load(q, saved) && name(q, 0) == "Drive", "a new instance opens it");
    check(near(q.run(64, in, 2).audio[0][63], 0.25 * 1 + 0.5, 1e-6), "and sounds the same");
    q.deactivate();
    check(q.activate() && near(q.run(64, in, 2).audio[0][63], 0.75, 1e-6), "also after a restart");

    // Code that cannot run: silence, and the project still has it.
    check(load(p, project("no module", 0.5f, 0.5f)), "takes a project with broken code");
    const Output broken = p.run(64, in, 2);
    check(broken.audio[0][63] == 0 && broken.audio[1][63] == 0, "which is silent");
    Bytes kept;
    check(save(p, kept) && kept.data.find("no module") != std::string::npos, "and is not lost");
    check(load(p, saved) && near(p.run(64, in, 2).audio[0][63], 0.75, 1e-6), "good code plays again");
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 3) {
        std::fprintf(stderr, "usage: %s <plugin.clap> <gain|compressor|synth|probe|pool> [module for pool]\n", argv[0]);
        return 2;
    }
    choc::file::DynamicLibrary library(argv[1]);
    const auto* entry = static_cast<const clap_plugin_entry_t*>(library.findFunction("clap_entry"));
    if (!entry || !entry->init(argv[1])) {
        std::fprintf(stderr, "cannot load %s\n", argv[1]);
        return 1;
    }
    const auto* factory = static_cast<const clap_plugin_factory_t*>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
    const std::string scenario = argv[2];
    if (scenario == "gain") gain(factory);
    else if (scenario == "compressor") { compressor(factory); presets(entry, factory); aax(factory); }
    else if (scenario == "synth") synth(factory);
    else if (scenario == "probe") probe(factory);
    else if (scenario == "pool" && argc > 3) pool(factory, argv[3]);
    else return 2;
    entry->deinit();
    return failures ? 1 : 0;
}
