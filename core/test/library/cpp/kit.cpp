// core/test/library/c/kit.c with the C++ classes.
// Plays one block of the library, picked by parameter 0, the same way in every language: an
// effect hears 0.1 s of a saw and noise, an instrument gets one note. library_test.mjs compares
// the languages with this one.
#include "hafen_dsp.h"
#include "hafen_lib.hpp"

static float output[2][HAFEN_MAX_FRAMES];
static float rate;
static int block, t;

static hf::Noise noise;
static hf::Osc source, osc;
static hf::Adsr adsr;
static hf::OnePole onepole;
static hf::DcBlock dcblock;
static hf::Biquad biquad;
static hf::Svf svf;
static hf::Delay<4096> delay;
static hf::Echo echo;
static hf::Chorus chorus;
static hf::PitchShift pitch;
static hf::Compressor compressor;
static hf::PrcRev prcrev;
static hf::JcRev jcrev;
static hf::NRev nrev;
static hf::Freeverb freeverb;
static hf::Pluck pluck;
static hf::Clarinet clarinet;
static hf::Flute flute;
static hf::Ladder ladder;

static void start(void)
{
    t = 0;
    noise.init();
    source.init(rate);
    source.freq(110);
    osc.init(rate);
    osc.freq(1234);
    switch (block) {
    case 4: adsr.init(rate); adsr.set(0.01f, 0.05f, 0.5f, 0.1f); adsr.on(); break;
    case 5: onepole.init(rate); onepole.set(800); break;
    case 6: dcblock.init(); break;
    case 7: case 8: case 9: case 10: case 11: case 12: case 13:
        biquad.init(rate);
        biquad.set(block - 7, 900, 2, 6);
        break;
    case 14: case 15: case 16: svf.init(rate); svf.set(700, 4); break;
    case 17: delay.init(); break;
    case 18: echo.init(rate); echo.set(0.11f, 0.5f, 0.5f); break;
    case 19: chorus.init(rate); chorus.set(15, 1.5f, 0.3f, 0.5f); break;
    case 20: pitch.init(rate); pitch.set(1.5f, 0.8f); break;
    case 22: compressor.init(rate); break;
    case 23: prcrev.init(rate); prcrev.set(1.5f, 0.4f); break;
    case 24: jcrev.init(rate); jcrev.set(1.5f, 0.4f); break;
    case 25: nrev.init(rate); nrev.set(1.5f, 0.4f); break;
    case 26: freeverb.init(rate); freeverb.set(0.6f, 0.4f, 0.5f); break;
    case 27: pluck.init(rate); pluck.note_on(220, 0.8f); break;
    case 28: clarinet.init(rate); clarinet.note_on(220, 0.8f); break;
    case 29: flute.init(rate); flute.note_on(440, 0.8f); break;
    case 30: ladder.init(rate); ladder.set(700, 0.8f, 2); break;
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
            x = 0.4f * source.saw();
            x += 0.1f * noise.tick();
        }
        const int release = t == 12000;
        float left = 0, right = 0;
        switch (block) {
        case 0: left = osc.sine(); break;
        case 1: left = osc.saw(); break;
        case 2: left = osc.square(); break;
        case 3: left = osc.triangle(); break;
        case 4: if (release) adsr.off(); left = adsr.tick(); break;
        case 5: left = x >> onepole; break;
        case 6: left = dcblock.tick(x + 0.2f); break;
        case 7: case 8: case 9: case 10: case 11: case 12: case 13: left = x >> biquad; break;
        case 14: left = svf.tick(x); break;
        case 15: svf.tick(x); left = svf.band; break;
        case 16: svf.tick(x); left = svf.high; break;
        case 17: delay.write(x); left = delay.read(1000.25f); right = delay.tap(7); break;
        case 18: left = x >> echo; break;
        case 19: left = chorus.tick(x); right = chorus.right; break;
        case 20: left = pitch.tick(x); break;
        case 21: { hf::Drive drive { 0.6f }; left = x >> drive; }; break;
        case 22: left = compressor.tick(x); break;
        case 23: left = prcrev.tick(x); right = prcrev.right; break;
        case 24: left = jcrev.tick(x); right = jcrev.right; break;
        case 25: left = nrev.tick(x); right = nrev.right; break;
        case 26: left = freeverb.tick(x); right = freeverb.right; break;
        case 27: if (release) pluck.note_off(); left = pluck.tick(); break;
        case 28: if (release) clarinet.note_off(); left = clarinet.tick(); break;
        case 29: if (release) flute.note_off(); left = flute.tick(); break;
        case 30: left = ladder.tick(x); break;
        }
        output[0][i] = left;
        output[1][i] = right;
    }
}
