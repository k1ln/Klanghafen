// The LV2 plugin: a small CLAP host around the plugin of core/host/, so events, ports and audio
// run through the same code as in every other format. The window is ui.cpp.
//
// Parameters are control ports, which the host also saves; there is no other state.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>

#include <lv2/atom/atom.h>
#include <lv2/atom/util.h>
#include <lv2/core/lv2.h>
#include <lv2/midi/midi.h>
#include <lv2/time/time.h>
#include <lv2/urid/urid.h>

#include "product.h"
#include "entry.h"
#include "plugin.h"

namespace {

namespace lv2 = hafen::manifest::lv2;
using hafen::Params;

struct Urids {
    LV2_URID midiEvent, sequence, object, blank, intType, longType, floatType, doubleType;
    LV2_URID position, frame, speed, bar, barBeat, beatUnit, beatsPerBar, beatsPerMinute;
};

union Event {
    clap_event_header_t header;
    clap_event_midi_t midi;
    clap_event_transport_t transport;
};

// Where the song is. LV2 hosts only say so when something changes.
struct Song {
    bool known = false;
    double speed = 0, tempo = 120, bar = 0, barBeat = 0, beatsPerBar = 4, beatUnit = 4, frame = 0;
};

struct Instance {
    const clap_plugin_t* plugin = nullptr;
    clap_host_t host {};
    Urids urid {};
    double rate = 48000;
    bool active = false;

    const LV2_Atom_Sequence* eventsIn = nullptr;
    LV2_Atom_Sequence* eventsOut = nullptr;
    float* latency = nullptr;
    const float* freewheel = nullptr;
    std::array<const float*, Params::count> params {};
    std::array<float, Params::count> seen {}; // the port values already passed on
    std::array<float*, hafen::inChannels> in {};
    std::array<float*, hafen::outChannels> out {};

    Song song;
    std::array<Event, 2048> events; // of one run(), in time order
    std::uint32_t eventCount = 0;
    std::uint32_t capacity = 0; // of eventsOut
};

const void* hostExtension(const clap_host_t*, const char*) { return nullptr; }
void hostIgnore(const clap_host_t*) {} // a new latency is reported through its port

clap_event_header_t headerOf(std::uint32_t size, std::uint32_t time, std::uint16_t type)
{
    return { size, time, CLAP_CORE_EVENT_SPACE_ID, type, 0 };
}

clap_event_transport_t transportAt(const Song& song, double rate, std::uint32_t time)
{
    clap_event_transport_t t {};
    t.header = headerOf(sizeof t, time, CLAP_EVENT_TRANSPORT);
    t.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | CLAP_TRANSPORT_HAS_SECONDS_TIMELINE
        | CLAP_TRANSPORT_HAS_TIME_SIGNATURE | (song.speed != 0 ? CLAP_TRANSPORT_IS_PLAYING : 0);
    t.tempo = song.tempo;
    const double quarters = (song.bar * song.beatsPerBar + song.barBeat) * 4.0 / song.beatUnit;
    t.song_pos_beats = static_cast<clap_beattime>(std::llround(quarters * CLAP_BEATTIME_FACTOR));
    t.song_pos_seconds = static_cast<clap_sectime>(std::llround(song.frame / rate * CLAP_SECTIME_FACTOR));
    t.tsig_num = static_cast<std::uint16_t>(song.beatsPerBar);
    t.tsig_denom = static_cast<std::uint16_t>(song.beatUnit);
    return t;
}

void readNumber(const Urids& urid, const LV2_Atom* atom, double& out)
{
    if (!atom)
        return;
    const void* body = atom + 1;
    if (atom->type == urid.floatType) out = *static_cast<const float*>(body);
    else if (atom->type == urid.doubleType) out = *static_cast<const double*>(body);
    else if (atom->type == urid.intType) out = *static_cast<const std::int32_t*>(body);
    else if (atom->type == urid.longType) out = static_cast<double>(*static_cast<const std::int64_t*>(body));
}

void readPosition(Instance& s, const LV2_Atom_Object* object)
{
    const Urids& u = s.urid;
    const LV2_Atom *frame = nullptr, *speed = nullptr, *bar = nullptr, *barBeat = nullptr, *beatUnit = nullptr,
                   *beatsPerBar = nullptr, *tempo = nullptr;
    lv2_atom_object_get(object, u.frame, &frame, u.speed, &speed, u.bar, &bar, u.barBeat, &barBeat, u.beatUnit,
                        &beatUnit, u.beatsPerBar, &beatsPerBar, u.beatsPerMinute, &tempo, 0);
    Song& song = s.song;
    readNumber(u, frame, song.frame);
    readNumber(u, speed, song.speed);
    readNumber(u, bar, song.bar);
    readNumber(u, barBeat, song.barBeat);
    readNumber(u, beatUnit, song.beatUnit);
    readNumber(u, beatsPerBar, song.beatsPerBar);
    readNumber(u, tempo, song.tempo);
    if (song.beatUnit <= 0)
        song.beatUnit = 4;
    song.known = true;
}

// MIDI and song positions from the host, as CLAP events.
void readEvents(Instance& s, std::uint32_t frames)
{
    s.eventCount = 0;
    if (!s.eventsIn)
        return;
    LV2_ATOM_SEQUENCE_FOREACH (s.eventsIn, event) {
        if (s.eventCount == s.events.size())
            break;
        const auto last = frames ? frames - 1 : 0;
        const auto time = static_cast<std::uint32_t>(std::clamp<std::int64_t>(event->time.frames, 0, last));
        const LV2_Atom& body = event->body;
        if (body.type == s.urid.midiEvent && body.size >= 1 && body.size <= 3) {
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(&body + 1);
            auto& midi = s.events[s.eventCount++].midi;
            midi = {};
            midi.header = headerOf(sizeof midi, time, CLAP_EVENT_MIDI);
            for (std::uint32_t i = 0; i < body.size; ++i)
                midi.data[i] = bytes[i];
        } else if (body.type == s.urid.object || body.type == s.urid.blank) {
            const auto* object = reinterpret_cast<const LV2_Atom_Object*>(&body);
            if (object->body.otype != s.urid.position)
                continue;
            readPosition(s, object);
            s.events[s.eventCount++].transport = transportAt(s.song, s.rate, time);
        }
    }
}

std::uint32_t eventsSize(const clap_input_events_t* list)
{
    return static_cast<const Instance*>(list->ctx)->eventCount;
}
const clap_event_header_t* eventsGet(const clap_input_events_t* list, std::uint32_t i)
{
    return &static_cast<const Instance*>(list->ctx)->events[i].header;
}

// MIDI made by the DSP, into the output port.
bool eventsPush(const clap_output_events_t* list, const clap_event_header_t* header)
{
    Instance& s = *static_cast<Instance*>(list->ctx);
    if (!s.eventsOut)
        return false;
    struct {
        LV2_Atom_Event event;
        std::uint8_t data[3];
    } out {};
    out.event.time.frames = header->time;
    out.event.body = { 3, s.urid.midiEvent };
    if (header->type == CLAP_EVENT_NOTE_ON || header->type == CLAP_EVENT_NOTE_OFF) {
        const auto* note = reinterpret_cast<const clap_event_note_t*>(header);
        out.data[0] = static_cast<std::uint8_t>((header->type == CLAP_EVENT_NOTE_ON ? 0x90 : 0x80) | (note->channel & 0x0f));
        out.data[1] = static_cast<std::uint8_t>(note->key);
        out.data[2] = static_cast<std::uint8_t>(std::lround(note->velocity * 127));
    } else if (header->type == CLAP_EVENT_MIDI) {
        const auto* midi = reinterpret_cast<const clap_event_midi_t*>(header);
        std::memcpy(out.data, midi->data, 3);
        const int kind = out.data[0] & 0xf0;
        if (out.data[0] >= 0xf8)
            out.event.body.size = 1;
        else if (kind == 0xc0 || kind == 0xd0)
            out.event.body.size = 2;
    } else {
        return false;
    }
    return lv2_atom_sequence_append_event(s.eventsOut, s.capacity, &out.event) != nullptr;
}

LV2_Handle instantiate(const LV2_Descriptor*, double rate, const char*, const LV2_Feature* const* features)
{
    const LV2_URID_Map* map = nullptr;
    for (int i = 0; features && features[i]; ++i)
        if (!std::strcmp(features[i]->URI, LV2_URID__map))
            map = static_cast<const LV2_URID_Map*>(features[i]->data);
    if (!map)
        return nullptr;

    auto* s = new Instance;
    s->rate = rate;
    const auto id = [map](const char* uri) { return map->map(map->handle, uri); };
    s->urid = { id(LV2_MIDI__MidiEvent), id(LV2_ATOM__Sequence), id(LV2_ATOM__Object), id(LV2_ATOM__Blank),
                id(LV2_ATOM__Int), id(LV2_ATOM__Long), id(LV2_ATOM__Float), id(LV2_ATOM__Double),
                id(LV2_TIME__Position), id(LV2_TIME__frame), id(LV2_TIME__speed), id(LV2_TIME__bar),
                id(LV2_TIME__barBeat), id(LV2_TIME__beatUnit), id(LV2_TIME__beatsPerBar),
                id(LV2_TIME__beatsPerMinute) };
    s->host = { CLAP_VERSION, s, "Klanghafen LV2", "Klanghafen", "", "1", hostExtension, hostIgnore,
                hostIgnore, hostIgnore };
    s->seen.fill(std::numeric_limits<float>::quiet_NaN());

    const auto* factory = static_cast<const clap_plugin_factory_t*>(hafenEntryFactory(CLAP_PLUGIN_FACTORY_ID));
    s->plugin = factory->create_plugin(factory, &s->host, factory->get_plugin_descriptor(factory, 0)->id);
    if (!s->plugin || !s->plugin->init(s->plugin)) {
        delete s;
        return nullptr;
    }
    return s;
}

void connectPort(LV2_Handle handle, std::uint32_t port, void* data)
{
    Instance& s = *static_cast<Instance*>(handle);
    const int n = static_cast<int>(port);
    if (n == lv2::events)
        s.eventsIn = static_cast<const LV2_Atom_Sequence*>(data);
    else if (n == lv2::eventsOut)
        s.eventsOut = static_cast<LV2_Atom_Sequence*>(data);
    else if (n == lv2::latency)
        s.latency = static_cast<float*>(data);
    else if (n == lv2::freewheel)
        s.freewheel = static_cast<const float*>(data);
    else if (n >= lv2::params && n < lv2::params + static_cast<int>(Params::count))
        s.params[static_cast<std::size_t>(n - lv2::params)] = static_cast<const float*>(data);
    else if (n >= lv2::inputs && n < lv2::outputs)
        s.in[static_cast<std::size_t>(n - lv2::inputs)] = static_cast<float*>(data);
    else if (n >= lv2::outputs && n < lv2::count)
        s.out[static_cast<std::size_t>(n - lv2::outputs)] = static_cast<float*>(data);
}

// Ports whose value changed, into the plugin. process() hands them to the DSP.
void readParams(Instance& s)
{
    auto& plugin = hafen::self(s.plugin);
    for (std::size_t i = 0; i < Params::count; ++i)
        if (s.params[i] && *s.params[i] != s.seen[i])
            plugin.params.set(i, s.seen[i] = *s.params[i]);
}

void activate(LV2_Handle handle)
{
    Instance& s = *static_cast<Instance*>(handle);
    s.song = {};
    s.active = s.plugin->activate(s.plugin, s.rate, 1, 8192);
}

void deactivate(LV2_Handle handle)
{
    Instance& s = *static_cast<Instance*>(handle);
    if (s.active)
        s.plugin->deactivate(s.plugin);
    s.active = false;
}

// The channels of each bus, as CLAP wants them.
template <std::size_t N, class Buses, std::size_t B>
void buffers(const Buses& buses, std::array<float*, N>& channels, std::array<clap_audio_buffer_t, B>& out)
{
    std::size_t at = 0;
    for (std::size_t bus = 0; bus < B; ++bus) {
        out[bus] = {};
        out[bus].data32 = channels.data() + at;
        out[bus].channel_count = static_cast<std::uint32_t>(buses[bus].channels);
        at += static_cast<std::size_t>(buses[bus].channels);
    }
}

void run(LV2_Handle handle, std::uint32_t frames)
{
    Instance& s = *static_cast<Instance*>(handle);
    auto& plugin = hafen::self(s.plugin);
    if (s.eventsOut) { // the host says how much room there is, we start an empty list
        s.capacity = s.eventsOut->atom.size;
        lv2_atom_sequence_clear(s.eventsOut);
        s.eventsOut->atom.type = s.urid.sequence;
        s.eventsOut->body = { 0, 0 };
    }
    if (!s.active) {
        for (float* channel : s.out)
            if (channel)
                std::memset(channel, 0, sizeof(float) * frames);
        return;
    }
    readParams(s);
    plugin.offline = s.freewheel && *s.freewheel > 0.5f;

    const bool known = s.song.known;
    const clap_event_transport_t start = transportAt(s.song, s.rate, 0);
    readEvents(s, frames);

    std::array<clap_audio_buffer_t, hafen::manifest::inputs.size()> inputs;
    std::array<clap_audio_buffer_t, hafen::manifest::outputs.size()> outputs;
    buffers(hafen::manifest::inputs, s.in, inputs);
    buffers(hafen::manifest::outputs, s.out, outputs);

    const clap_input_events_t in { &s, eventsSize, eventsGet };
    const clap_output_events_t out { &s, eventsPush };
    clap_process_t process {};
    process.steady_time = -1;
    process.frames_count = frames;
    process.transport = known ? &start : nullptr;
    process.audio_inputs = inputs.data();
    process.audio_inputs_count = static_cast<std::uint32_t>(inputs.size());
    process.audio_outputs = outputs.data();
    process.audio_outputs_count = static_cast<std::uint32_t>(outputs.size());
    process.in_events = &in;
    process.out_events = &out;
    s.plugin->process(s.plugin, &process);

    if (s.latency)
        *s.latency = plugin.failed || !plugin.engine ? 0.0f : static_cast<float>(plugin.engine->latency());
    if (s.song.speed != 0) { // move on; the next position from the host corrects this
        const double passed = frames * s.song.speed;
        s.song.frame += passed;
        s.song.barBeat += passed / s.rate * s.song.tempo / 60.0;
        while (s.song.beatsPerBar > 0 && s.song.barBeat >= s.song.beatsPerBar) {
            s.song.barBeat -= s.song.beatsPerBar;
            s.song.bar += 1;
        }
    }
}

void cleanup(LV2_Handle handle)
{
    Instance* s = static_cast<Instance*>(handle);
    deactivate(handle);
    s->plugin->destroy(s->plugin);
    delete s;
}

const void* extensionData(const char*) { return nullptr; }

} // namespace

LV2_SYMBOL_EXPORT const LV2_Descriptor* lv2_descriptor(std::uint32_t index)
{
    const auto* product = hafen::product::identity(); // an exported copy goes by its own id
    static const std::string uri
        = std::string("urn:klanghafen:") + (product ? product->id : std::string(hafen::manifest::id));
    static const LV2_Descriptor descriptor { uri.c_str(), instantiate, connectPort, activate,
                                             run, deactivate, cleanup, extensionData };
    return index == 0 ? &descriptor : nullptr;
}
