// Faust architecture file: connects the C code Faust generates to core/hafen_dsp.h.
// Edit the .dsp files, not this.
//
// What a .dsp may use:
//   [id:N] in a label     the parameter's id in plugin.json (without it: the order of appearance)
//   [tail:ms] in a label  this parameter, in milliseconds, is how long sound goes on
//   declare tail "6";     or: it goes on for this many seconds
//   freq, gain, gate      in an instrument: the pitch, velocity and key of one voice
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "faust/gui/CInterface.h"
#include "hafen_dsp.h"

// Older Faust (Linux distributions ship it) calls these on integers without defining them.
static inline int max(int a, int b) { return a > b ? a : b; }
static inline int min(int a, int b) { return a < b ? a : b; }

<<includeIntrinsic>>
<<includeclass>>

#ifndef HAFEN_VOICES
#define HAFEN_VOICES 1 // instruments are built with more (language.cmake)
#endif

// Channels per bus, from plugin.json (set by language.cmake).
static const int in_buses[] = { HAFEN_IN_CHANNELS }, out_buses[] = { HAFEN_OUT_CHANNELS };

enum { max_params = 128, max_channels = 32 };
static float input[max_channels][HAFEN_MAX_FRAMES], output[max_channels][HAFEN_MAX_FRAMES];
static float rate;

typedef struct {
    mydsp dsp;
    FAUSTFLOAT* zones[max_params]; // by parameter id
    FAUSTFLOAT *freq, *gain, *gate;
    int active, note_id, channel, key;
    float tuning;
    unsigned age;
} Voice;
static Voice voices[HAFEN_VOICES];
static float bend[16]; // semitones, per MIDI channel
static unsigned notes;

// While one voice's controls are being collected.
static Voice* building;
static int next_id, declared_id;
static FAUSTFLOAT* declared_zone;
static FAUSTFLOAT* tail_zone;
static float tail_seconds; // declare tail "...";

static void global(void* u, const char* key, const char* value)
{
    if (!strcmp(key, "tail"))
        tail_seconds = strtof(value, NULL);
}

static void declare(void* u, FAUSTFLOAT* zone, const char* key, const char* value)
{
    if (!strcmp(key, "id")) {
        declared_zone = zone;
        declared_id = atoi(value);
    }
    if (!strcmp(key, "tail") && building == &voices[0])
        tail_zone = zone;
}

static void add(const char* label, FAUSTFLOAT* zone)
{
#if HAFEN_VOICES > 1
    if (!strcmp(label, "freq")) { building->freq = zone; return; }
    if (!strcmp(label, "gain")) { building->gain = zone; return; }
    if (!strcmp(label, "gate")) { building->gate = zone; return; }
#endif
    const int id = zone == declared_zone ? declared_id : next_id;
    ++next_id;
    if (id >= 0 && id < max_params)
        building->zones[id] = zone;
}
static void button(void* u, const char* l, FAUSTFLOAT* z) { add(l, z); }
static void slider(void* u, const char* l, FAUSTFLOAT* z, FAUSTFLOAT init, FAUSTFLOAT lo, FAUSTFLOAT hi,
                   FAUSTFLOAT step) { add(l, z); }
static void bargraph(void* u, const char* l, FAUSTFLOAT* z, FAUSTFLOAT lo, FAUSTFLOAT hi) {}
static void open_box(void* u, const char* l) {}
static void close_box(void* u) {}
static void soundfile(void* u, const char* l, const char* f, struct Soundfile** s) {}

static UIGlue glue = {
    .openTabBox = open_box, .openHorizontalBox = open_box, .openVerticalBox = open_box,
    .closeBox = close_box, .addButton = button, .addCheckButton = button,
    .addVerticalSlider = slider, .addHorizontalSlider = slider, .addNumEntry = slider,
    .addHorizontalBargraph = bargraph, .addVerticalBargraph = bargraph,
    .addSoundfile = soundfile, .declare = declare,
};

// Faust counts channels through; a bus starts after those before it.
static int flat(const int* buses, int bus, int channel)
{
    for (int b = 0; b < bus; ++b)
        channel += buses[b];
    return channel;
}

static void compute(Voice* voice, int frames, float (*into)[HAFEN_MAX_FRAMES])
{
    FAUSTFLOAT* in[max_channels];
    FAUSTFLOAT* out[max_channels];
    for (int c = 0; c < max_channels; ++c) {
        in[c] = input[c];
        out[c] = into[c];
    }
    computemydsp(&voice->dsp, frames, in, out);
}

void hafen_prepare(float sample_rate)
{
    hafen_run_constructors();
    rate = sample_rate;
    tail_zone = NULL;
    for (int v = 0; v < HAFEN_VOICES; ++v) {
        building = &voices[v];
        memset(building->zones, 0, sizeof building->zones);
        initmydsp(&building->dsp, (int) sample_rate); // also resets the sliders; the host sends them again
        next_id = 0;
        declared_zone = NULL;
        buildUserInterfacemydsp(&building->dsp, &glue);
        building->active = 0;
    }
    memset(bend, 0, sizeof bend);
    MetaGlue meta = { .declare = global };
    metadatamydsp(&meta);
}

float* hafen_input(int bus, int channel) { return input[flat(in_buses, bus, channel)]; }
float* hafen_output(int bus, int channel) { return output[flat(out_buses, bus, channel)]; }

void hafen_set_param(int id, float value)
{
    if (id < 0 || id >= max_params)
        return;
    for (int v = 0; v < HAFEN_VOICES; ++v)
        if (voices[v].zones[id])
            *voices[v].zones[id] = value;
}

void hafen_reset(void)
{
    for (int v = 0; v < HAFEN_VOICES; ++v) {
        instanceClearmydsp(&voices[v].dsp);
        voices[v].active = 0;
    }
}

int hafen_tail(void)
{
    float seconds = tail_zone ? *tail_zone * 0.001f : 0;
    if (tail_seconds > seconds)
        seconds = tail_seconds;
    return seconds > 0 ? (int) (seconds * rate) + 1 : 0;
}

#if HAFEN_VOICES == 1

void hafen_process(int frames) { compute(&voices[0], frames, output); }

#else

// -1 in a note off or an expression means "any".
static int matches(int wanted, int actual) { return wanted == -1 || wanted == actual; }
static int is(const Voice* v, int note_id, int channel, int key)
{
    return v->active && matches(note_id, v->note_id) && matches(channel, v->channel) && matches(key, v->key);
}

static void set_pitch(Voice* v)
{
    if (v->freq)
        *v->freq = 440.0f * powf(2.0f, ((float) (v->key - 69) + v->tuning + bend[v->channel & 0x0f]) / 12.0f);
}

void hafen_note_on(int note_id, int channel, int key, float velocity)
{
    Voice* voice = &voices[0];
    for (int v = 0; v < HAFEN_VOICES; ++v) { // a free voice, or else the oldest
        if (!voices[v].active) { voice = &voices[v]; break; }
        if (voices[v].age < voice->age) voice = &voices[v];
    }
    instanceClearmydsp(&voice->dsp);
    voice->active = 1;
    voice->note_id = note_id;
    voice->channel = channel;
    voice->key = key;
    voice->tuning = 0;
    voice->age = ++notes;
    set_pitch(voice);
    if (voice->gain) *voice->gain = velocity;
    if (voice->gate) *voice->gate = 1;
}

void hafen_note_off(int note_id, int channel, int key, float velocity)
{
    for (int v = 0; v < HAFEN_VOICES; ++v)
        if (is(&voices[v], note_id, channel, key) && voices[v].gate)
            *voices[v].gate = 0;
}

void hafen_note_expression(int note_id, int channel, int key, int expression, float value)
{
    for (int v = 0; v < HAFEN_VOICES; ++v)
        if (expression == HAFEN_EXPRESSION_TUNING && is(&voices[v], note_id, channel, key)) {
            voices[v].tuning = value;
            set_pitch(&voices[v]);
        }
}

void hafen_midi(int status, int data1, int data2)
{
    const int channel = status & 0x0f;
    if ((status & 0xf0) != 0xe0) // only pitch bend, by 2 semitones
        return;
    bend[channel] = 2.0f * (float) ((data2 << 7 | data1) - 8192) / 8192.0f;
    for (int v = 0; v < HAFEN_VOICES; ++v)
        if (voices[v].active && voices[v].channel == channel)
            set_pitch(&voices[v]);
}

void hafen_process(int frames)
{
    static float voice_output[max_channels][HAFEN_MAX_FRAMES];
    const int channels = flat(out_buses, (int) (sizeof out_buses / sizeof *out_buses), 0);
    for (int c = 0; c < channels; ++c)
        memset(output[c], 0, sizeof(float) * (size_t) frames);

    for (int v = 0; v < HAFEN_VOICES; ++v) {
        Voice* voice = &voices[v];
        if (!voice->active)
            continue;
        compute(voice, frames, voice_output);
        float peak = 0;
        for (int c = 0; c < channels; ++c)
            for (int i = 0; i < frames; ++i) {
                output[c][i] += voice_output[c][i];
                peak = fmaxf(peak, fabsf(voice_output[c][i]));
            }
        if (peak < 1e-6f && (!voice->gate || *voice->gate == 0)) // released and faded out
            voice->active = 0;
    }
}

#endif
