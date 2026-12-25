// Events and audio. The block is split at every event, so parameters and notes are sample
// accurate without the DSP knowing about event queues.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#if defined(__aarch64__)
#include <arm_acle.h>
#elif defined(__x86_64__) || defined(_M_X64)
#include <xmmintrin.h>
#endif

#include "plugin.h"

namespace hafen {
namespace {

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

void note(Plugin& s, bool on, int id, int channel, int key, double velocity)
{
    const auto v = static_cast<float>(velocity);
    s.failed = !(on ? s.engine->noteOn(id, channel, key, v) : s.engine->noteOff(id, channel, key, v));
}

void midi(Plugin& s, const uint8_t* data)
{
    const int kind = data[0] & 0xf0, channel = data[0] & 0x0f;
    if (kind == 0x90 && data[2] > 0)
        note(s, true, -1, channel, data[1], data[2] / 127.0);
    else if (kind == 0x80 || kind == 0x90)
        note(s, false, -1, channel, data[1], data[2] / 127.0);
    else
        s.failed = !s.engine->midi(data[0], data[1], data[2]);
}

void event(Plugin& s, const clap_event_header_t* header)
{
    if (header->space_id != CLAP_CORE_EVENT_SPACE_ID)
        return;
    switch (header->type) {
    case CLAP_EVENT_PARAM_VALUE: {
        const auto* e = reinterpret_cast<const clap_event_param_value_t*>(header);
        const int i = Params::indexOf(e->param_id);
        if (i >= 0) {
            s.params.set(static_cast<std::size_t>(i), e->value);
            sendParams(s); // at once, so a note at the same time already sees it
        }
        break;
    }
    case CLAP_EVENT_NOTE_ON:
    case CLAP_EVENT_NOTE_OFF:
    case CLAP_EVENT_NOTE_CHOKE: {
        const auto* e = reinterpret_cast<const clap_event_note_t*>(header);
        if (!s.failed)
            note(s, header->type == CLAP_EVENT_NOTE_ON, e->note_id, e->channel, e->key,
                 header->type == CLAP_EVENT_NOTE_CHOKE ? 0.0 : e->velocity);
        break;
    }
    case CLAP_EVENT_NOTE_EXPRESSION: {
        const auto* e = reinterpret_cast<const clap_event_note_expression_t*>(header);
        if (!s.failed)
            s.failed = !s.engine->noteExpression(e->note_id, e->channel, e->key, e->expression_id,
                                                 static_cast<float>(e->value));
        break;
    }
    case CLAP_EVENT_MIDI:
        if (!s.failed)
            midi(s, reinterpret_cast<const clap_event_midi_t*>(header)->data);
        break;
    }
}

// Where the song is, `frames` after the position in `from`.
Transport transportAt(const clap_event_transport_t& from, uint32_t frames, double sampleRate)
{
    Transport t;
    if (from.flags & CLAP_TRANSPORT_HAS_TEMPO)
        t.tempo = from.tempo;
    if (from.flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE)
        t.beats = static_cast<double>(from.song_pos_beats) / CLAP_BEATTIME_FACTOR;
    if (from.flags & CLAP_TRANSPORT_HAS_SECONDS_TIMELINE)
        t.seconds = static_cast<double>(from.song_pos_seconds) / CLAP_SECTIME_FACTOR;
    if (from.flags & CLAP_TRANSPORT_HAS_TIME_SIGNATURE) {
        t.numerator = from.tsig_num;
        t.denominator = from.tsig_denom;
    }
    t.playing = from.flags & CLAP_TRANSPORT_IS_PLAYING;
    if (t.playing) {
        t.seconds += frames / sampleRate;
        t.beats += frames / sampleRate * t.tempo / 60.0;
    }
    return t;
}

// MIDI the DSP made in the last segment. Notes go out as CLAP notes, which every wrapper
// translates; the rest as MIDI.
void midiOut(Plugin& s, const clap_output_events_t* out, uint32_t start, uint32_t frames)
{
    uint32_t last = 0;
    for (int index = 0; index < 512; ++index) {
        const int64_t packed = s.engine->midiOut(index);
        if (packed < 0)
            return;
        const auto frame = static_cast<uint32_t>(std::min<int64_t>(packed >> 32, frames - 1));
        last = std::max(last, frame); // events must be in order
        const auto status = static_cast<uint8_t>(packed >> 16);
        const auto data1 = static_cast<uint8_t>(packed >> 8 & 0x7f), data2 = static_cast<uint8_t>(packed & 0x7f);
        const int kind = status & 0xf0;
        if (kind == 0x90 || kind == 0x80) {
            clap_event_note_t e {};
            const bool on = kind == 0x90 && data2 > 0;
            e.header = { sizeof e, start + last, CLAP_CORE_EVENT_SPACE_ID,
                         static_cast<uint16_t>(on ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF), 0 };
            e.note_id = -1;
            e.port_index = 0;
            e.channel = static_cast<int16_t>(status & 0x0f);
            e.key = data1;
            e.velocity = data2 / 127.0;
            out->try_push(out, &e.header);
        } else {
            clap_event_midi_t e {};
            e.header = { sizeof e, start + last, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0 };
            e.port_index = 0;
            e.data[0] = status;
            e.data[1] = data1;
            e.data[2] = data2;
            out->try_push(out, &e.header);
        }
    }
}

// Tells the host if the DSP now has another latency or tail.
void measure(Plugin& s)
{
    if (static_cast<std::uint32_t>(s.engine->latency()) != s.latency && !s.restartAsked) {
        s.restartAsked = true; // the host may only learn a new latency while it activates us
        s.host->request_restart(s.host);
    }
    const auto tail = static_cast<std::uint32_t>(s.engine->tail());
    if (tail != s.tail) {
        s.tail = tail;
        if (const auto* host = static_cast<const clap_host_tail_t*>(s.host->get_extension(s.host, CLAP_EXT_TAIL)))
            host->changed(s.host);
    }
}

// One pointer per channel through all buses; nullptr where the host gives none.
template <std::size_t N, class Buses, class Sample>
std::array<Sample*, N> channels(const Buses& buses, const clap_audio_buffer_t* given, std::size_t count)
{
    std::array<Sample*, N> out {};
    std::size_t at = 0;
    for (std::size_t bus = 0; bus < buses.size(); ++bus)
        for (int c = 0; c < buses[bus].channels; ++c, ++at)
            if (bus < count && static_cast<uint32_t>(c) < given[bus].channel_count && given[bus].data32)
                out[at] = given[bus].data32[c];
    return out;
}

} // namespace

void sendParams(Plugin& s)
{
    for (std::size_t i = 0; i < Params::count && !s.failed; ++i) {
        const float value = s.params.get(i);
        if (value == s.sent[i])
            continue;
        s.sent[i] = value;
        float plain = value;
        if (manifest::pool) { // 0..1 to what the loaded code takes
            const auto& range = s.loaded.ranges[i];
            if (!range.used)
                continue;
            plain = static_cast<float>(pool::real(range, value));
        }
        s.failed = !s.engine->setParam(static_cast<int>(manifest::pool ? i : manifest::params[i].id), plain);
    }
}

clap_process_status process(const clap_plugin_t* p, const clap_process_t* data)
{
    const FlushDenormals flushDenormals;
    Plugin& s = self(p);
    s.params.toHost(data->out_events);
    bool fresh = manifest::pool && pool::take(s); // new code from the window or the project
#ifdef HAFEN_DEV_WASM
    if (s.reloader && s.reloader->take(s.engine)) {
        fresh = true;
        s.failed = false; // a new module gets a new chance
        s.sent.fill(std::numeric_limits<float>::quiet_NaN()); // differs from any value: send all
        s.sentOffline = false;
    }
#endif
    if (manifest::pool && fresh) {
        s.failed = false; // a new module gets a new chance
        s.sent.fill(std::numeric_limits<float>::quiet_NaN()); // differs from any value: send all
        s.sentOffline = false;
    }
    if (!s.failed && s.offline != s.sentOffline)
        s.failed = !s.engine->setOffline(s.sentOffline = s.offline);

    const std::size_t most = s.mainBusOnly ? 1 : 8;
    const auto in = channels<inChannels, decltype(manifest::inputs), const float>(
        manifest::inputs, data->audio_inputs, std::min<std::size_t>(data->audio_inputs_count, most));
    const auto out = channels<outChannels, decltype(manifest::outputs), float>(
        manifest::outputs, data->audio_outputs, std::min<std::size_t>(data->audio_outputs_count, most));

    const std::array<float, Params::count> before = s.sent;
    sendParams(s); // before the window's notes, so that they see the current values
    int played = 0;
    for (float velocity = 0; s.page.take(played, velocity);)
        if (!s.failed)
            note(s, velocity > 0, -1, 0, played, velocity);
    const auto* events = data->in_events;
    const uint32_t count = events->size(events);
    const clap_event_transport_t* transport = data->transport;
    uint32_t next = 0, transportTime = 0;
    for (uint32_t done = 0; done < data->frames_count;) {
        for (; next < count && events->get(events, next)->time <= done; ++next) {
            const auto* header = events->get(events, next);
            if (header->space_id == CLAP_CORE_EVENT_SPACE_ID && header->type == CLAP_EVENT_TRANSPORT) {
                transport = reinterpret_cast<const clap_event_transport_t*>(header);
                transportTime = header->time;
            } else {
                event(s, header);
            }
        }
        uint32_t end = std::min(data->frames_count, done + HAFEN_MAX_FRAMES);
        if (next < count)
            end = std::min(end, events->get(events, next)->time);

        sendParams(s); // changes made in the UI
        if (!s.failed && transport)
            s.failed = !s.engine->transport(transportAt(*transport, done - transportTime, s.sampleRate));
        if (!s.failed)
            s.failed = !s.engine->process(in.data(), out.data(), static_cast<int>(done), static_cast<int>(end - done));
        if (!s.failed && manifest::midiOut)
            midiOut(s, data->out_events, done, end - done);
        done = end;
    }
    for (; next < count; ++next) // a block without audio
        event(s, events->get(events, next));

    if (s.failed) // silence rather than garbage
        for (float* channel : out)
            if (channel)
                std::memset(channel, 0, sizeof(float) * data->frames_count);
    // A filter that blew up: what is no number becomes silence, so that it cannot spoil the mix.
    for (float* channel : out)
        for (uint32_t i = 0; channel && i < data->frames_count; ++i)
            if (!std::isfinite(channel[i]))
                channel[i] = 0;
    for (uint32_t i = 0; i < data->audio_outputs_count; ++i)
        data->audio_outputs[i].constant_mask = 0;
    for (int c = 0; c < 2; ++c) // a mono output shows on both sides
        if (const float* channel = out[static_cast<std::size_t>(std::min(c, outChannels - 1))])
            s.page.measure(c, channel, data->frames_count);
    float shown[HAFEN_DISPLAY_SLOTS];
    if (!s.failed && s.engine->display(shown))
        s.page.show(shown);
    if (!s.failed && (fresh || before != s.sent))
        measure(s);
    return s.failed ? CLAP_PROCESS_CONTINUE : CLAP_PROCESS_CONTINUE_IF_NOT_QUIET;
}

} // namespace hafen
