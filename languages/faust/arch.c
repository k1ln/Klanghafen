// Faust architecture file: connects the C code Faust generates to core/hafen_dsp.h.
// Edit gain.dsp, not this.
#include <math.h>
#include <stdlib.h>

#include "faust/gui/CInterface.h"
#include "hafen_dsp.h"

<<includeIntrinsic>>
<<includeclass>>

enum { max_params = 128 };
static mydsp dsp;
static float input[2][HAFEN_MAX_FRAMES], output[2][HAFEN_MAX_FRAMES];
static FAUSTFLOAT* zones[max_params];
static int zone_count;

static void add(FAUSTFLOAT* zone) { if (zone_count < max_params) zones[zone_count++] = zone; }
static void button(void* u, const char* l, FAUSTFLOAT* z) { add(z); }
static void slider(void* u, const char* l, FAUSTFLOAT* z, FAUSTFLOAT init, FAUSTFLOAT lo, FAUSTFLOAT hi,
                   FAUSTFLOAT step) { add(z); }
static void bargraph(void* u, const char* l, FAUSTFLOAT* z, FAUSTFLOAT lo, FAUSTFLOAT hi) {}
static void open_box(void* u, const char* l) {}
static void close_box(void* u) {}
static void soundfile(void* u, const char* l, const char* f, struct Soundfile** s) {}
static void declare(void* u, FAUSTFLOAT* z, const char* k, const char* v) {}

static UIGlue glue = {
    .openTabBox = open_box, .openHorizontalBox = open_box, .openVerticalBox = open_box,
    .closeBox = close_box, .addButton = button, .addCheckButton = button,
    .addVerticalSlider = slider, .addHorizontalSlider = slider, .addNumEntry = slider,
    .addHorizontalBargraph = bargraph, .addVerticalBargraph = bargraph,
    .addSoundfile = soundfile, .declare = declare,
};

void hafen_prepare(float sample_rate)
{
    hafen_run_constructors();
    initmydsp(&dsp, (int) sample_rate); // also resets the sliders; the host sends them again
    zone_count = 0;
    buildUserInterfacemydsp(&dsp, &glue);
}

float* hafen_buffer(int channel) { return input[channel]; }

void hafen_set_param(int index, float value)
{
    if (index >= 0 && index < zone_count)
        *zones[index] = value;
}

void hafen_process(int frames)
{
    FAUSTFLOAT* in[2] = { input[0], input[1] };
    FAUSTFLOAT* out[2] = { output[0], output[1] };
    computemydsp(&dsp, frames, in, out);
    for (int c = 0; c < 2; ++c)
        __builtin_memcpy(input[c], output[c], sizeof(float) * (size_t) frames);
}
