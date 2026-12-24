// A synth in C++: 8 sine voices, per-note tuning and pitch bend. The contract is in core/hafen_dsp.h,
// the parameters are in plugin.json. examples/synth is a bigger one.
#include <algorithm>
#include <cmath>

#include "hafen_dsp.h"

namespace {

// -1 in a note off or an expression means "any".
bool matches(int wanted, int actual) { return wanted == -1 || wanted == actual; }

struct Voice {
    bool active = false, released = false;
    int noteId = -1, channel = 0, key = 0;
    float velocity = 0, tuning = 0, phase = 0, envelope = 0, fall = 0;
    unsigned age = 0;

    bool is(int id, int ch, int k) const
    {
        return active && matches(id, noteId) && matches(ch, channel) && matches(k, key);
    }
};

class Synth {
public:
    void prepare(float sampleRate)
    {
        rate_ = sampleRate;
        reset();
    }

    void reset()
    {
        for (Voice& v : voices_)
            v = {};
        for (float& b : bend_)
            b = 0;
    }

    void setParam(int id, float value)
    {
        if (id == 0) attackMs_ = value;
        if (id == 1) releaseMs_ = value;
        if (id == 2) level_ = std::pow(10.0f, value / 20.0f);
    }

    void noteOn(int id, int channel, int key, float velocity)
    {
        Voice* voice = &voices_[0];
        for (Voice& v : voices_) { // a free voice, or else the oldest
            if (!v.active) { voice = &v; break; }
            if (v.age < voice->age) voice = &v;
        }
        *voice = {};
        voice->active = true;
        voice->noteId = id;
        voice->channel = channel;
        voice->key = key;
        voice->velocity = velocity;
        voice->age = ++notes_;
    }

    void noteOff(int id, int channel, int key)
    {
        for (Voice& v : voices_)
            if (v.is(id, channel, key) && !v.released) {
                v.released = true;
                v.fall = v.envelope / (releaseMs_ * 0.001f * rate_);
            }
    }

    void tune(int id, int channel, int key, float semitones)
    {
        for (Voice& v : voices_)
            if (v.is(id, channel, key))
                v.tuning = semitones;
    }

    void pitchBend(int channel, int value) { bend_[channel] = 2.0f * static_cast<float>(value - 8192) / 8192.0f; }

    int tail() const { return static_cast<int>(releaseMs_ * 0.001f * rate_) + 1; }
    float* output(int channel) { return output_[channel]; }

    void process(int frames)
    {
        std::fill_n(output_[0], frames, 0.0f);
        for (Voice& v : voices_)
            if (v.active)
                render(v, frames);
        std::copy_n(output_[0], frames, output_[1]);
    }

private:
    void render(Voice& v, int frames)
    {
        const float rise = 1.0f / (attackMs_ * 0.001f * rate_);
        const float semitones = static_cast<float>(v.key - 69) + v.tuning + bend_[v.channel & 0x0f];
        const float step = 440.0f * std::pow(2.0f, semitones / 12.0f) / rate_;
        for (int i = 0; i < frames; ++i) {
            if (v.released) {
                v.envelope -= v.fall;
                if (v.envelope <= 0) {
                    v.active = false;
                    return;
                }
            } else {
                v.envelope = std::min(v.envelope + rise, 1.0f);
            }
            output_[0][i] += std::sin(6.2831853f * v.phase) * v.envelope * v.velocity * level_;
            v.phase += step;
            v.phase -= std::floor(v.phase);
        }
    }

    Voice voices_[8];
    float output_[2][HAFEN_MAX_FRAMES] {};
    float bend_[16] {}; // semitones, per MIDI channel
    float rate_ = 48000, attackMs_ = 5, releaseMs_ = 100, level_ = 0.25f;
    unsigned notes_ = 0;
};

Synth synth;

} // namespace

void hafen_prepare(float sampleRate) { hafen_run_constructors(); synth.prepare(sampleRate); }
float* hafen_output(int, int channel) { return synth.output(channel); }
void hafen_set_param(int id, float value) { synth.setParam(id, value); }
void hafen_reset() { synth.reset(); }
void hafen_process(int frames) { synth.process(frames); }
void hafen_note_on(int id, int channel, int key, float velocity) { synth.noteOn(id, channel, key, velocity); }
void hafen_note_off(int id, int channel, int key, float) { synth.noteOff(id, channel, key); }
void hafen_note_expression(int id, int channel, int key, int expression, float value)
{
    if (expression == HAFEN_EXPRESSION_TUNING)
        synth.tune(id, channel, key, value);
}
void hafen_midi(int status, int data1, int data2)
{
    if ((status & 0xf0) == 0xe0)
        synth.pitchBend(status & 0x0f, data2 << 7 | data1);
}
int hafen_tail() { return synth.tail(); }
