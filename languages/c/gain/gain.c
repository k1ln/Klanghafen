// Gain in C. The contract is in core/hafen_dsp.h, the parameters are in plugin.json.
#include <math.h>

#include "hafen_dsp.h"

static float input[2][HAFEN_MAX_FRAMES], output[2][HAFEN_MAX_FRAMES];
static float gain_db = 0.0f; // parameter 0
static float current;
static int snap;             // jump to the value on the first block after prepare

void hafen_prepare(float sample_rate)
{
    (void) sample_rate;
    hafen_run_constructors();
    snap = 1;
}

float* hafen_input(int bus, int channel) { (void) bus; return input[channel]; }
float* hafen_output(int bus, int channel) { (void) bus; return output[channel]; }

void hafen_set_param(int id, float value)
{
    if (id == 0)
        gain_db = value;
}

void hafen_process(int frames)
{
    const float end = powf(10.0f, gain_db / 20.0f);
    if (snap) {
        current = end;
        snap = 0;
    }
    const float step = (end - current) / (float) frames;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < frames; ++i)
            output[c][i] = input[c][i] * (current + step * (float) (i + 1));
    current = end;
}
