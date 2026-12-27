// Tide: a tremolo. The volume rises and falls, like the water in a harbour.
// The contract is in core/hafen_dsp.h, the parameters are in plugin.json.
#include <math.h>

#include "hafen_dsp.h"

static float input[2][HAFEN_MAX_FRAMES], output[2][HAFEN_MAX_FRAMES];
static float display[HAFEN_DISPLAY_SLOTS];

static float rate = 5.0f, depth = 0.6f; // parameters 0 and 1
static int square;                      // parameter 2

static float sample_rate = 48000.0f;
static float phase; // where the wave is, 0..1
static float gain;  // the volume now, smoothed so that a square wave does not click
static int fresh;   // jump to the value on the first sample after prepare

void hafen_prepare(float new_sample_rate)
{
    hafen_run_constructors();
    sample_rate = new_sample_rate;
    phase = 0;
    fresh = 1;
}

float* hafen_input(int bus, int channel) { (void) bus; return input[channel]; }
float* hafen_output(int bus, int channel) { (void) bus; return output[channel]; }
float* hafen_display(void) { return display; }

void hafen_set_param(int id, float value)
{
    if (id == 0) rate = value;
    if (id == 1) depth = value / 100.0f;
    if (id == 2) square = value > 0.5f;
}

void hafen_process(int frames)
{
    for (int i = 0; i < frames; ++i) {
        float wave = sinf(6.2831853f * phase); // -1..1
        if (square)
            wave = wave >= 0 ? 1.0f : -1.0f;

        const float target = 1.0f - depth * 0.5f * (1.0f - wave);
        gain = fresh ? target : gain + (target - gain) * 0.005f;
        fresh = 0;

        output[0][i] = input[0][i] * gain;
        output[1][i] = input[1][i] * gain;

        phase += rate / sample_rate;
        if (phase >= 1.0f)
            phase -= 1.0f;
    }
    display[0] = gain; // for the window: the volume right now
}
