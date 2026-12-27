// Lantern: a warm synth from the blocks of the sound library (lib/cpp). Per voice a saw and a
// square an octave below, a ladder filter and an envelope; one chorus for all of them.
// The contract is in core/hafen_dsp.h, the parameters are in plugin.json.
#include <array>

#include "hafen_dsp.h"
#include "hafen_lib.hpp"

namespace {

struct Voice {
    hf::Osc saw, sub;
    hf::Adsr envelope;
    hf::Ladder filter;
    int noteId = -1, channel = 0, key = -1;
    float hz = 440, velocity = 0;
    unsigned age = 0;
};

std::array<Voice, 8> voices;
hf::Chorus chorus;
unsigned notes;
float cutoff = 900, resonance = 0.35f, sweep = 0.55f, level = 0.25f;
float attack = 0.008f, decay = 0.5f, sustain = 0.6f, release = 0.5f;
float output[2][HAFEN_MAX_FRAMES];

// -1 in a note off means "any".
bool matches(int wanted, int actual) { return wanted == -1 || wanted == actual; }

} // namespace

void hafen_reset()
{
    for (auto& v : voices) {
        v.envelope.clear();
        v.filter.clear();
        v.key = -1;
    }
    chorus.clear();
}

void hafen_prepare(float sampleRate)
{
    hafen_run_constructors();
    for (auto& v : voices) {
        v.saw.init(sampleRate);
        v.sub.init(sampleRate);
        v.envelope.init(sampleRate);
        v.filter.init(sampleRate);
    }
    chorus.init(sampleRate);
    hafen_reset();
}

float* hafen_output(int, int channel) { return output[channel]; }

void hafen_set_param(int id, float value)
{
    if (id == 0) cutoff = value;
    if (id == 1) resonance = value / 100 * 0.95f;
    if (id == 2) sweep = value / 100;
    if (id == 3) attack = value / 1000;
    if (id == 4) decay = value / 1000;
    if (id == 5) sustain = value / 100;
    if (id == 6) release = value / 1000;
    if (id == 7) chorus.set(18, 0.6f, 0.08f, value / 200);
    if (id == 8) level = hf_db(value);
    for (auto& v : voices)
        v.envelope.set(attack, decay, sustain, release);
}

void hafen_note_on(int noteId, int channel, int key, float velocity)
{
    Voice* voice = &voices[0];
    for (auto& v : voices) { // a silent voice, or else the oldest
        if (!v.envelope.active()) { voice = &v; break; }
        if (v.age < voice->age) voice = &v;
    }
    voice->noteId = noteId;
    voice->channel = channel;
    voice->key = key;
    voice->velocity = velocity;
    voice->hz = hf_note_hz(static_cast<float>(key));
    voice->age = ++notes;
    voice->envelope.on();
}

void hafen_note_off(int noteId, int channel, int key, float)
{
    for (auto& v : voices)
        if (v.key >= 0 && matches(noteId, v.noteId) && matches(channel, v.channel) && matches(key, v.key)) {
            v.envelope.off();
            v.key = -1;
        }
}

int hafen_tail() { return 4 * 48000; }

void hafen_process(int frames)
{
    for (int i = 0; i < frames; ++i)
        output[0][i] = 0;

    for (auto& v : voices) {
        if (!v.envelope.active())
            continue;
        v.saw.freq(v.hz);
        v.sub.freq(v.hz / 2);
        for (int at = 0; at < frames; at += 32) { // the filter is set every 32 samples
            const int end = at + 32 < frames ? at + 32 : frames;
            float e = v.envelope.tick();
            v.filter.set(cutoff * (1 + 8 * sweep * e * e), resonance, 1.2f);
            for (int i = at; i < end; ++i) {
                if (i > at)
                    e = v.envelope.tick();
                const float x = 0.6f * v.saw.saw() + 0.4f * v.sub.square();
                output[0][i] += v.filter.tick(x) * e * v.velocity;
            }
        }
    }

    for (int i = 0; i < frames; ++i) {
        const float x = output[0][i] * level;
        output[0][i] = chorus.tick(x);
        output[1][i] = chorus.right;
    }
}
