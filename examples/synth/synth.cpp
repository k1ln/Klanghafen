// A 16 voice synth: notes, per-note expression and pitch bend. The contract is in
// core/hafen_dsp.h, the parameters are in plugin.json.
#include <cmath>

#include "hafen_dsp.h"

namespace {

constexpr int voiceCount = 16;
constexpr float bendRange = 2.0f; // semitones

// -1 in a note off or an expression means "any".
bool matches(int wanted, int actual) { return wanted == -1 || wanted == actual; }

// Rounds off the jump of a sawtooth, so it does not alias as much.
float polyBlep(float phase, float step)
{
    if (phase < step) {
        const float t = phase / step;
        return t + t - t * t - 1.0f;
    }
    if (phase > 1.0f - step) {
        const float t = (phase - 1.0f) / step;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

struct Voice {
    bool active = false, released = false;
    int noteId = -1, channel = 0, key = 0;
    float velocity = 0, volume = 1, tuning = 0, phase = 0, envelope = 0, fall = 0;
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
        sampleRate_ = sampleRate;
        reset();
    }

    void reset()
    {
        for (Voice& v : voices_)
            v = {};
        for (float& bend : bend_)
            bend = 0;
    }

    void setParam(int id, float value)
    {
        if (id == 0) saw_ = value >= 0.5f;
        if (id == 1) attackMs_ = value;
        if (id == 2) releaseMs_ = value;
        if (id == 3) level_ = std::pow(10.0f, value / 20.0f);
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
            if (v.is(id, channel, key))
                release(v);
    }

    void expression(int id, int channel, int key, int which, float value)
    {
        for (Voice& v : voices_) {
            if (!v.is(id, channel, key))
                continue;
            if (which == HAFEN_EXPRESSION_TUNING) v.tuning = value;
            if (which == HAFEN_EXPRESSION_VOLUME) v.volume = value;
        }
    }

    void midi(int status, int data1, int data2)
    {
        const int kind = status & 0xf0, channel = status & 0x0f;
        if (kind == 0xe0) // pitch bend
            bend_[channel] = bendRange * static_cast<float>((data2 << 7 | data1) - 8192) / 8192.0f;
        if (kind == 0xb0 && data1 == 123) // all notes off
            noteOff(-1, channel, -1);
        if (kind == 0xb0 && data1 == 120) // all sound off
            for (Voice& v : voices_)
                if (v.channel == channel)
                    v.active = false;
    }

    int tail() const { return static_cast<int>(releaseMs_ * 0.001f * sampleRate_) + 1; }
    float* output(int channel) { return output_[channel]; }

    void process(int frames)
    {
        for (int i = 0; i < frames; ++i)
            output_[0][i] = 0;
        const float rise = 1.0f / (attackMs_ * 0.001f * sampleRate_);
        for (Voice& v : voices_)
            if (v.active)
                render(v, frames, rise);
        for (int i = 0; i < frames; ++i)
            output_[1][i] = output_[0][i];
    }

private:
    void release(Voice& v)
    {
        if (v.released)
            return;
        v.released = true;
        v.fall = v.envelope / (releaseMs_ * 0.001f * sampleRate_);
    }

    void render(Voice& v, int frames, float rise)
    {
        const float semitones = static_cast<float>(v.key - 69) + v.tuning + bend_[v.channel & 0x0f];
        const float step = std::fmin(440.0f * std::pow(2.0f, semitones / 12.0f) / sampleRate_, 0.49f);
        const float gain = level_ * v.velocity * v.volume;
        for (int i = 0; i < frames; ++i) {
            if (v.released) {
                v.envelope -= v.fall;
                if (v.envelope <= 0) {
                    v.active = false;
                    return;
                }
            } else {
                v.envelope = std::fmin(v.envelope + rise, 1.0f);
            }
            const float wave = saw_ ? 2.0f * v.phase - 1.0f - polyBlep(v.phase, step)
                                    : std::sin(6.2831853f * v.phase);
            output_[0][i] += wave * v.envelope * gain;
            v.phase += step;
            v.phase -= std::floor(v.phase);
        }
    }

    Voice voices_[voiceCount];
    float output_[2][HAFEN_MAX_FRAMES] {};
    float bend_[16] {};
    float sampleRate_ = 48000, attackMs_ = 5, releaseMs_ = 200, level_ = 0.25f;
    bool saw_ = true;
    unsigned notes_ = 0;
};

Synth synth;

} // namespace

void hafen_prepare(float sampleRate) { hafen_run_constructors(); synth.prepare(sampleRate); }
float* hafen_output(int, int channel) { return synth.output(channel); }
void hafen_set_param(int id, float value) { synth.setParam(id, value); }
void hafen_process(int frames) { synth.process(frames); }
void hafen_reset() { synth.reset(); }
void hafen_note_on(int id, int channel, int key, float velocity) { synth.noteOn(id, channel, key, velocity); }
void hafen_note_off(int id, int channel, int key, float) { synth.noteOff(id, channel, key); }
void hafen_note_expression(int id, int channel, int key, int which, float value)
{
    synth.expression(id, channel, key, which, value);
}
void hafen_midi(int status, int data1, int data2) { synth.midi(status, data1, data2); }
int hafen_tail() { return synth.tail(); }
