// A plugin with a pool: this is the code built in. The tests replace it with other.c.
#include "hafen_dsp.h"

static float input[2][HAFEN_MAX_FRAMES], output[2][HAFEN_MAX_FRAMES];
static float level = 1;

void hafen_prepare(float sample_rate) { (void) sample_rate; }
float* hafen_input(int bus, int channel) { (void) bus; return input[channel]; }
float* hafen_output(int bus, int channel) { (void) bus; return output[channel]; }
void hafen_set_param(int id, float value)
{
    if (id == 0)
        level = value;
}
void hafen_process(int frames)
{
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < frames; ++i)
            output[c][i] = input[c][i] * level;
}
