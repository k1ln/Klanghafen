// Gain in C. The contract is in core/hafen_dsp.h.
#include <math.h>

#include "hafen_dsp.h"

static float buffers[2][HAFEN_MAX_FRAMES];
static float gain_db = 0.0f; // parameter 0
static float current;
static int snap;             // jump to the value on the first block after prepare

static float target(void) { return powf(10.0f, gain_db / 20.0f); }

void hafen_prepare(float sample_rate)
{
    (void) sample_rate;
    hafen_run_constructors();
    snap = 1;
}

float* hafen_buffer(int channel) { return buffers[channel]; }

void hafen_set_param(int index, float value)
{
    if (index == 0)
        gain_db = value;
}

void hafen_process(int frames)
{
    const float end = target();
    if (snap) {
        current = end;
        snap = 0;
    }
    const float step = (end - current) / (float) frames;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < frames; ++i)
            buffers[c][i] *= current + step * (float) (i + 1);
    current = end;
}
