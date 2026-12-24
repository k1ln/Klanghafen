// Drive, filter, echo and reverb in a row, built from the library in lib/c. The contract is in
// core/hafen_dsp.h, the parameters are in plugin.json, the blocks in docs/library.md.
#include "hafen_dsp.h"
#include "hafen_lib.h"

// One of each per channel.
static hf_svf filter[2];
static hf_echo echo[2];
static hf_freeverb reverb[2];
static float input[2][HAFEN_MAX_FRAMES], output[2][HAFEN_MAX_FRAMES];
static float drive = 0.2f;

void hafen_reset(void)
{
    for (int c = 0; c < 2; ++c) {
        hf_svf_clear(&filter[c]);
        hf_echo_clear(&echo[c]);
        hf_freeverb_clear(&reverb[c]);
    }
}

void hafen_prepare(float sample_rate)
{
    hafen_run_constructors();
    for (int c = 0; c < 2; ++c) {
        hf_svf_init(&filter[c], sample_rate);
        hf_echo_init(&echo[c], sample_rate);
        hf_freeverb_init(&reverb[c], sample_rate);
    }
}

float* hafen_input(int bus, int channel) { (void) bus; return input[channel]; }
float* hafen_output(int bus, int channel) { (void) bus; return output[channel]; }

void hafen_set_param(int id, float value)
{
    for (int c = 0; c < 2; ++c) {
        if (id == 0) drive = value / 100;
        if (id == 1) hf_svf_set(&filter[c], value, 0.707f);
        if (id == 2) hf_echo_set(&echo[c], c ? 0.375f : 0.25f, 0.35f, value / 100); // seconds
        if (id == 3) hf_freeverb_set(&reverb[c], 0.7f, 0.25f, value / 100);
    }
}

int hafen_tail(void) { return 6 * 48000; }

void hafen_process(int frames)
{
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < frames; ++i) {
            // The inside runs first: drive, then filter, echo, reverb.
            const float x = hf_freeverb_tick(&reverb[c],
                hf_echo_tick(&echo[c],
                    hf_svf_tick(&filter[c],
                        hf_drive(input[c][i], drive))));
            output[c][i] = c ? reverb[c].right : x; // the right side of the second reverb: wider
        }
}
