// Misbehaves on purpose, to prove that a broken DSP cannot take the host down.
#include "hafen_dsp.h"

static float input[2][HAFEN_MAX_FRAMES], output[2][HAFEN_MAX_FRAMES];
static int mode;
static volatile unsigned far_away = 0x7fffff00u;

static int recurse(int depth)
{
    volatile int here = depth;
    return recurse(here + 1) + here;
}

void hafen_prepare(float sample_rate) { (void) sample_rate; mode = 0; }
float* hafen_input(int bus, int channel) { (void) bus; return input[channel]; }
float* hafen_output(int bus, int channel) { (void) bus; return output[channel]; }
void hafen_set_param(int id, float value) { (void) id; mode = (int) value; }

void hafen_process(int frames)
{
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < frames; ++i)
            output[c][i] = input[c][i];
    if (mode == 1)
        __builtin_trap();
    if (mode == 2)
        output[0][0] = *(volatile float*) far_away;  // outside the module's memory
    if (mode == 3)
        output[0][0] = (float) recurse(0);            // stack overflow
}
