// Faust architecture file: connects the C code Faust generates to core/hafen_dsp.h.
// Edit gain.dsp, not this.
#include <math.h>
#include <stdlib.h>

#include "faust/gui/CInterface.h"
#include "hafen_dsp.h"

<<includeIntrinsic>>
<<includeclass>>

// Channels per bus, from plugin.json (set by language.cmake).
static const int in_buses[] = { HAFEN_IN_CHANNELS }, out_buses[] = { HAFEN_OUT_CHANNELS };

enum { max_params = 128, max_channels = 32 };
static mydsp dsp;
static float input[max_channels][HAFEN_MAX_FRAMES], output[max_channels][HAFEN_MAX_FRAMES];
static FAUSTFLOAT* zones[max_params];
static int zone_count;

// Faust counts channels through; a bus starts after those before it.
static int flat(const int* buses, int bus, int channel)
{
    for (int b = 0; b < bus; ++b)
        channel += buses[b];
    return channel;
}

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

float* hafen_input(int bus, int channel) { return input[flat(in_buses, bus, channel)]; }
float* hafen_output(int bus, int channel) { return output[flat(out_buses, bus, channel)]; }

void hafen_set_param(int id, float value)
{
    if (id >= 0 && id < zone_count)
        *zones[id] = value;
}

void hafen_process(int frames)
{
    FAUSTFLOAT* in[max_channels];
    FAUSTFLOAT* out[max_channels];
    for (int c = 0; c < max_channels; ++c) {
        in[c] = input[c];
        out[c] = output[c];
    }
    computemydsp(&dsp, frames, in, out);
}
