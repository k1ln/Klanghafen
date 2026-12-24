// A synth in C: 8 sine voices, per-note tuning and pitch bend. The contract is in core/hafen_dsp.h,
// the parameters are in plugin.json.
#include <math.h>
#include <string.h>

#include "hafen_dsp.h"

enum { voice_count = 8 };

typedef struct {
    int active, released, note_id, channel, key;
    float velocity, tuning, phase, envelope, fall;
    unsigned age;
} Voice;

static Voice voices[voice_count];
static float output[2][HAFEN_MAX_FRAMES];
static float bend[16]; // semitones, per MIDI channel
static float rate, attack_ms = 5, release_ms = 100, level = 0.25f;
static unsigned notes;

// -1 in a note off or an expression means "any".
static int matches(int wanted, int actual) { return wanted == -1 || wanted == actual; }
static int is(const Voice* v, int note_id, int channel, int key)
{
    return v->active && matches(note_id, v->note_id) && matches(channel, v->channel) && matches(key, v->key);
}

void hafen_reset(void)
{
    memset(voices, 0, sizeof voices);
    memset(bend, 0, sizeof bend);
}

void hafen_prepare(float sample_rate)
{
    hafen_run_constructors();
    rate = sample_rate;
    hafen_reset();
}

float* hafen_output(int bus, int channel) { (void) bus; return output[channel]; }

void hafen_set_param(int id, float value)
{
    if (id == 0) attack_ms = value;
    if (id == 1) release_ms = value;
    if (id == 2) level = powf(10.0f, value / 20.0f);
}

void hafen_note_on(int note_id, int channel, int key, float velocity)
{
    Voice* voice = &voices[0];
    for (int v = 0; v < voice_count; ++v) { // a free voice, or else the oldest
        if (!voices[v].active) { voice = &voices[v]; break; }
        if (voices[v].age < voice->age) voice = &voices[v];
    }
    memset(voice, 0, sizeof *voice);
    voice->active = 1;
    voice->note_id = note_id;
    voice->channel = channel;
    voice->key = key;
    voice->velocity = velocity;
    voice->age = ++notes;
}

void hafen_note_off(int note_id, int channel, int key, float velocity)
{
    (void) velocity;
    for (int v = 0; v < voice_count; ++v)
        if (is(&voices[v], note_id, channel, key) && !voices[v].released) {
            voices[v].released = 1;
            voices[v].fall = voices[v].envelope / (release_ms * 0.001f * rate);
        }
}

void hafen_note_expression(int note_id, int channel, int key, int expression, float value)
{
    for (int v = 0; v < voice_count; ++v)
        if (expression == HAFEN_EXPRESSION_TUNING && is(&voices[v], note_id, channel, key))
            voices[v].tuning = value;
}

void hafen_midi(int status, int data1, int data2)
{
    if ((status & 0xf0) == 0xe0) // pitch bend, by 2 semitones
        bend[status & 0x0f] = 2.0f * (float) ((data2 << 7 | data1) - 8192) / 8192.0f;
}

int hafen_tail(void) { return (int) (release_ms * 0.001f * rate) + 1; }

void hafen_process(int frames)
{
    const float rise = 1.0f / (attack_ms * 0.001f * rate);
    memset(output, 0, sizeof output);
    for (int n = 0; n < voice_count; ++n) {
        Voice* v = &voices[n];
        if (!v->active)
            continue;
        const float semitones = (float) (v->key - 69) + v->tuning + bend[v->channel & 0x0f];
        const float step = 440.0f * powf(2.0f, semitones / 12.0f) / rate;
        for (int i = 0; i < frames; ++i) {
            if (v->released) {
                v->envelope -= v->fall;
                if (v->envelope <= 0) {
                    v->active = 0;
                    break;
                }
            } else {
                v->envelope = fminf(v->envelope + rise, 1.0f);
            }
            output[0][i] += sinf(6.2831853f * v->phase) * v->envelope * v->velocity * level;
            v->phase += step;
            v->phase -= floorf(v->phase);
        }
    }
    memcpy(output[1], output[0], sizeof(float) * (size_t) frames);
}
