// Misbehaves on purpose, to prove that a broken DSP cannot take the host down.
#include "hafen_dsp.h"

static float buffers[2][HAFEN_MAX_FRAMES];
static int mode;
static volatile unsigned far_away = 0x7fffff00u;

static int recurse(int depth)
{
    volatile int here = depth;
    return recurse(here + 1) + here;
}

void hafen_prepare(float sample_rate) { (void) sample_rate; mode = 0; }
float* hafen_buffer(int channel) { return buffers[channel]; }
void hafen_set_param(int index, float value) { (void) index; mode = (int) value; }

void hafen_process(int frames)
{
    (void) frames;
    if (mode == 1)
        __builtin_trap();
    if (mode == 2)
        buffers[0][0] = *(volatile float*) far_away; // outside the module's memory
    if (mode == 3)
        buffers[0][0] = (float) recurse(0);          // stack overflow
}
