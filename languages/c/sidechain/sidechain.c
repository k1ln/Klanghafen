// A sidechain compressor in C. The contract is in core/hafen_dsp.h, the parameters are in plugin.json.
#include <math.h>

#include "hafen_dsp.h"

static float input[2][2][HAFEN_MAX_FRAMES], output[2][HAFEN_MAX_FRAMES]; // input[bus][channel]
static float rate, envelope;
static float threshold = -18, ratio = 4, attack_ms = 10, release_ms = 100;
static int key; // the bus the level is taken from: 0 the input, 1 the sidechain

void hafen_prepare(float sample_rate)
{
    hafen_run_constructors();
    rate = sample_rate;
    envelope = 0;
}

float* hafen_input(int bus, int channel) { return input[bus][channel]; }
float* hafen_output(int bus, int channel) { (void) bus; return output[channel]; }

void hafen_set_param(int id, float value)
{
    if (id == 0) threshold = value;
    if (id == 1) ratio = value;
    if (id == 2) attack_ms = value;
    if (id == 3) release_ms = value;
    if (id == 4) key = value >= 0.5f;
}

void hafen_reset(void) { envelope = 0; }

void hafen_process(int frames)
{
    const float attack = expf(-1.0f / (attack_ms * 0.001f * rate));
    const float release = expf(-1.0f / (release_ms * 0.001f * rate));
    for (int i = 0; i < frames; ++i) {
        const float level = fmaxf(fabsf(input[key][0][i]), fabsf(input[key][1][i]));
        envelope = level + (level > envelope ? attack : release) * (envelope - level);
        const float over = fmaxf(20.0f * log10f(fmaxf(envelope, 1e-6f)) - threshold, 0.0f);
        const float gain = powf(10.0f, -over * (1.0f - 1.0f / ratio) / 20.0f);
        output[0][i] = input[0][0][i] * gain;
        output[1][i] = input[0][1][i] * gain;
    }
}
