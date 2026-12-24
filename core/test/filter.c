// CPU benchmark kernel: 8 lowpass biquads per channel. Recursive, so it cannot be vectorised,
// which makes it closer to real DSP than a gain.
#include <math.h>
#include <string.h>

#include "hafen_dsp.h"

enum { stages = 8 };
static float input[2][HAFEN_MAX_FRAMES], output[2][HAFEN_MAX_FRAMES];
static float z[2][stages][2];
static float b0, b1, b2, a1, a2, gain = 1.0f;

void hafen_prepare(float sample_rate)
{
    hafen_run_constructors();
    const float w = 6.2831853f * 5000.0f / sample_rate, alpha = sinf(w) / 1.4142136f, a0 = 1.0f + alpha;
    b1 = (1.0f - cosf(w)) / a0;
    b0 = b2 = b1 * 0.5f;
    a1 = -2.0f * cosf(w) / a0;
    a2 = (1.0f - alpha) / a0;
    memset(z, 0, sizeof z);
}

float* hafen_input(int bus, int channel) { (void) bus; return input[channel]; }
float* hafen_output(int bus, int channel) { (void) bus; return output[channel]; }

void hafen_set_param(int id, float value)
{
    if (id == 0)
        gain = powf(10.0f, value / 20.0f);
}

void hafen_process(int frames)
{
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < frames; ++i) {
            float x = input[c][i];
            for (int s = 0; s < stages; ++s) {
                const float y = b0 * x + z[c][s][0];
                z[c][s][0] = b1 * x - a1 * y + z[c][s][1];
                z[c][s][1] = b2 * x - a2 * y;
                x = y;
            }
            output[c][i] = x * gain;
        }
}
