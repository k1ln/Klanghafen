// Plucked strings in a reverb, built from the library in lib/c. The contract is in
// core/hafen_dsp.h, the parameters are in plugin.json, the blocks in docs/library.md.
#include <math.h>

#include "hafen_dsp.h"
#include "hafen_lib.h"

enum { string_count = 6 };

static hf_pluck strings[string_count];
static int ids[string_count], channels[string_count], keys[string_count], next;
static hf_dcblock centre; // takes out the constant offset a pluck leaves
static hf_freeverb reverb;
static float output[2][HAFEN_MAX_FRAMES];
static float amount = 0.3f, room = 0.7f, level = 0.5f;

void hafen_reset(void)
{
    for (int s = 0; s < string_count; ++s) {
        hf_pluck_clear(&strings[s]);
        keys[s] = -1;
    }
    hf_dcblock_clear(&centre);
    hf_freeverb_clear(&reverb);
}

void hafen_prepare(float sample_rate)
{
    hafen_run_constructors();
    for (int s = 0; s < string_count; ++s)
        hf_pluck_init(&strings[s], sample_rate);
    hf_dcblock_init(&centre);
    hf_freeverb_init(&reverb, sample_rate);
    hafen_reset();
}

float* hafen_output(int bus, int channel) { (void) bus; return output[channel]; }

void hafen_set_param(int id, float value)
{
    if (id == 0) amount = value / 100;
    if (id == 1) room = value / 100;
    if (id == 2) level = hf_db(value);
    hf_freeverb_set(&reverb, room, 0.25f, amount);
}

void hafen_note_on(int note_id, int channel, int key, float velocity)
{
    const int s = next; // the strings take turns
    next = (next + 1) % string_count;
    ids[s] = note_id;
    channels[s] = channel;
    keys[s] = key;
    hf_pluck_note_on(&strings[s], hf_note_hz((float) key), velocity);
}

// -1 in a note off means "any".
static int matches(int wanted, int actual) { return wanted == -1 || wanted == actual; }

void hafen_note_off(int note_id, int channel, int key, float velocity)
{
    (void) velocity;
    for (int s = 0; s < string_count; ++s)
        if (keys[s] >= 0 && matches(note_id, ids[s]) && matches(channel, channels[s]) && matches(key, keys[s])) {
            hf_pluck_note_off(&strings[s]);
            keys[s] = -1;
        }
}

int hafen_tail(void) { return 6 * 48000; }

void hafen_process(int frames)
{
    for (int i = 0; i < frames; ++i) {
        float x = 0;
        for (int s = 0; s < string_count; ++s)
            x += hf_pluck_tick(&strings[s]);
        x = hf_dcblock_tick(&centre, x);
        output[0][i] = level * hf_freeverb_tick(&reverb, x);
        output[1][i] = level * reverb.right;
    }
}
