// Test plugin: shows what the host passed to the DSP. 5.1 in and out, MIDI in and out.
// Audio goes through, turned down by Trim (0 dB: unchanged); notes come back a fifth higher. With Report on, the first four
// outputs hold tempo, song position in beats, offline and playing.
#include <math.h>

#include "hafen_dsp.h"

enum { channels = 6, room = 64 };
static float input[channels][HAFEN_MAX_FRAMES], output[channels][HAFEN_MAX_FRAMES];
static int report, offline, playing;
static int broken;
static float shown[HAFEN_DISPLAY_SLOTS];
static float gain = 1.0f;
static double tempo, beats;
static long long waiting[room], made[room];
static int waiting_count, made_count;

void hafen_prepare(float sample_rate)
{
    (void) sample_rate;
    waiting_count = made_count = 0;
}

float* hafen_input(int bus, int channel) { (void) bus; return input[channel]; }
float* hafen_output(int bus, int channel) { (void) bus; return output[channel]; }
void hafen_set_param(int id, float value)
{
    if (id == 0)
        report = value >= 0.5f;
    if (id == 1)
        gain = powf(10.0f, value / 20.0f);
}
void hafen_set_offline(int value) { offline = value; }

void hafen_transport(double new_tempo, double new_beats, double seconds, int is_playing, int numerator, int denominator)
{
    (void) seconds;
    (void) numerator;
    (void) denominator;
    tempo = new_tempo;
    beats = new_beats;
    playing = is_playing;
}

static void echo(int status, int channel, int key, float velocity)
{
    if (waiting_count < room && key >= 0 && key + 7 < 128)
        waiting[waiting_count++] = HAFEN_MIDI(0, status | (channel & 0x0f), key + 7, (int) (velocity * 127.0f + 0.5f));
}

void hafen_note_on(int id, int channel, int key, float velocity)
{
    (void) id;
    if (key == 127)
        broken = 1; /* what a filter that blew up sends */
    echo(0x90, channel, key, velocity);
}
void hafen_note_off(int id, int channel, int key, float velocity) { (void) id; echo(0x80, channel, key, velocity); }

float* hafen_display(void)
{
    shown[0] = 0.25f;
    shown[15] = 42.0f;
    return shown;
}

long long hafen_midi_out(int index) { return index < made_count ? made[index] : -1; }

void hafen_process(int frames)
{
    made_count = waiting_count;
    for (int i = 0; i < made_count; ++i)
        made[i] = waiting[i];
    waiting_count = 0;

    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < frames; ++i)
            output[c][i] = input[c][i] * gain;
    if (report)
        for (int i = 0; i < frames; ++i) {
            output[0][i] = (float) tempo;
            output[1][i] = (float) beats;
            output[2][i] = (float) offline;
            output[3][i] = (float) playing;
        }
    if (broken)
        for (int i = 0; i + 1 < frames; i += 2) {
            output[0][i] = __builtin_nanf("");
            output[0][i + 1] = __builtin_inff();
        }
}
