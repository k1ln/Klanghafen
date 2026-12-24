// Plays one block of the library, picked by parameter 0, the same way in every language: an
// effect hears 0.1 s of a saw and noise, an instrument gets one note. library_test.mjs compares
// the languages with this one.
#include "hafen_dsp.h"
#include "hafen_lib.h"

static float output[2][HAFEN_MAX_FRAMES];
static float rate;
static int block, t;

static hf_noise noise;
static hf_osc source, osc;
static hf_adsr adsr;
static hf_onepole onepole;
static hf_dcblock dcblock;
static hf_biquad biquad;
static hf_svf svf;
static hf_delay delay;
static float delay_data[4096];
static hf_echo echo;
static hf_chorus chorus;
static hf_pitchshift pitch;
static hf_compressor compressor;
static hf_prcrev prcrev;
static hf_jcrev jcrev;
static hf_nrev nrev;
static hf_freeverb freeverb;
static hf_pluck pluck;
static hf_clarinet clarinet;
static hf_flute flute;
static hf_ladder ladder;

static void start(void)
{
    t = 0;
    hf_noise_init(&noise);
    hf_osc_init(&source, rate);
    hf_osc_freq(&source, 110);
    hf_osc_init(&osc, rate);
    hf_osc_freq(&osc, 1234);
    switch (block) {
    case 4: hf_adsr_init(&adsr, rate); hf_adsr_set(&adsr, 0.01f, 0.05f, 0.5f, 0.1f); hf_adsr_on(&adsr); break;
    case 5: hf_onepole_init(&onepole, rate); hf_onepole_set(&onepole, 800); break;
    case 6: hf_dcblock_init(&dcblock); break;
    case 7: case 8: case 9: case 10: case 11: case 12: case 13:
        hf_biquad_init(&biquad, rate);
        hf_biquad_set(&biquad, block - 7, 900, 2, 6);
        break;
    case 14: case 15: case 16: hf_svf_init(&svf, rate); hf_svf_set(&svf, 700, 4); break;
    case 17: hf_delay_init(&delay, delay_data, 4096); break;
    case 18: hf_echo_init(&echo, rate); hf_echo_set(&echo, 0.11f, 0.5f, 0.5f); break;
    case 19: hf_chorus_init(&chorus, rate); hf_chorus_set(&chorus, 15, 1.5f, 0.3f, 0.5f); break;
    case 20: hf_pitchshift_init(&pitch, rate); hf_pitchshift_set(&pitch, 1.5f, 0.8f); break;
    case 22: hf_compressor_init(&compressor, rate); break;
    case 23: hf_prcrev_init(&prcrev, rate); hf_prcrev_set(&prcrev, 1.5f, 0.4f); break;
    case 24: hf_jcrev_init(&jcrev, rate); hf_jcrev_set(&jcrev, 1.5f, 0.4f); break;
    case 25: hf_nrev_init(&nrev, rate); hf_nrev_set(&nrev, 1.5f, 0.4f); break;
    case 26: hf_freeverb_init(&freeverb, rate); hf_freeverb_set(&freeverb, 0.6f, 0.4f, 0.5f); break;
    case 27: hf_pluck_init(&pluck, rate); hf_pluck_note_on(&pluck, 220, 0.8f); break;
    case 28: hf_clarinet_init(&clarinet, rate); hf_clarinet_note_on(&clarinet, 220, 0.8f); break;
    case 29: hf_flute_init(&flute, rate); hf_flute_note_on(&flute, 440, 0.8f); break;
    case 30: hf_ladder_init(&ladder, rate); hf_ladder_set(&ladder, 700, 0.8f, 2); break;
    }
}

void hafen_prepare(float sample_rate)
{
    hafen_run_constructors();
    rate = sample_rate;
    block = 0;
    start();
}
float* hafen_output(int bus, int channel) { (void) bus; return output[channel]; }
void hafen_set_param(int id, float value)
{
    (void) id;
    block = (int) value;
    start();
}

void hafen_process(int frames)
{
    for (int i = 0; i < frames; ++i, ++t) {
        float x = 0;
        if (t < 4800) {
            x = 0.4f * hf_osc_saw(&source);
            x += 0.1f * hf_noise_tick(&noise);
        }
        const int release = t == 12000;
        float left = 0, right = 0;
        switch (block) {
        case 0: left = hf_osc_sine(&osc); break;
        case 1: left = hf_osc_saw(&osc); break;
        case 2: left = hf_osc_square(&osc); break;
        case 3: left = hf_osc_triangle(&osc); break;
        case 4: if (release) hf_adsr_off(&adsr); left = hf_adsr_tick(&adsr); break;
        case 5: left = hf_onepole_tick(&onepole, x); break;
        case 6: left = hf_dcblock_tick(&dcblock, x + 0.2f); break;
        case 7: case 8: case 9: case 10: case 11: case 12: case 13: left = hf_biquad_tick(&biquad, x); break;
        case 14: left = hf_svf_tick(&svf, x); break;
        case 15: hf_svf_tick(&svf, x); left = svf.band; break;
        case 16: hf_svf_tick(&svf, x); left = svf.high; break;
        case 17: hf_delay_write(&delay, x); left = hf_delay_read(&delay, 1000.25f); right = hf_delay_tap(&delay, 7); break;
        case 18: left = hf_echo_tick(&echo, x); break;
        case 19: left = hf_chorus_tick(&chorus, x); right = chorus.right; break;
        case 20: left = hf_pitchshift_tick(&pitch, x); break;
        case 21: left = hf_drive(x, 0.6f); break;
        case 22: left = hf_compressor_tick(&compressor, x); break;
        case 23: left = hf_prcrev_tick(&prcrev, x); right = prcrev.right; break;
        case 24: left = hf_jcrev_tick(&jcrev, x); right = jcrev.right; break;
        case 25: left = hf_nrev_tick(&nrev, x); right = nrev.right; break;
        case 26: left = hf_freeverb_tick(&freeverb, x); right = freeverb.right; break;
        case 27: if (release) hf_pluck_note_off(&pluck); left = hf_pluck_tick(&pluck); break;
        case 28: if (release) hf_clarinet_note_off(&clarinet); left = hf_clarinet_tick(&clarinet); break;
        case 29: if (release) hf_flute_note_off(&flute); left = hf_flute_tick(&flute); break;
        case 30: left = hf_ladder_tick(&ladder, x); break;
        }
        output[0][i] = left;
        output[1][i] = right;
    }
}
