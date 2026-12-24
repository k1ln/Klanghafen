// See core/test/library/c/kit.c: the same blocks, the same way.
import hafen;
import ldc.attributes : llvmAttr;

__gshared float[1024][2] output = 0;
__gshared float rate = 0;
__gshared int block, t;

__gshared Noise noise;
__gshared Osc source, osc;
__gshared Adsr adsr;
__gshared OnePole onepole;
__gshared DcBlock dcblock;
__gshared Biquad biquad;
__gshared Svf svf;
__gshared Delay!4096 delay;
__gshared Echo echo;
__gshared Chorus chorus;
__gshared PitchShift pitch;
__gshared Drive drive = Drive(0.6f);
__gshared Compressor compressor;
__gshared PrcRev prcrev;
__gshared JcRev jcrev;
__gshared NRev nrev;
__gshared Freeverb freeverb;
__gshared Pluck pluck;
__gshared Clarinet clarinet;
__gshared Flute flute;
__gshared Ladder ladder;

extern (C) nothrow @nogc:

void start()
{
    t = 0;
    noise.initialize();
    source.initialize(rate);
    source.freq(110);
    osc.initialize(rate);
    osc.freq(1234);
    switch (block)
    {
    case 4: adsr.initialize(rate); adsr.set(0.01f, 0.05f, 0.5f, 0.1f); adsr.on(); break;
    case 5: onepole.initialize(rate); onepole.set(800); break;
    case 6: dcblock.initialize(); break;
    case 7: .. case 13:
        biquad.initialize(rate);
        biquad.set(cast(Kind) (block - 7), 900, 2, 6);
        break;
    case 14: .. case 16: svf.initialize(rate); svf.set(700, 4); break;
    case 17: delay.initialize(); break;
    case 18: echo.initialize(rate); echo.set(0.11f, 0.5f, 0.5f); break;
    case 19: chorus.initialize(rate); chorus.set(15, 1.5f, 0.3f, 0.5f); break;
    case 20: pitch.initialize(rate); pitch.set(1.5f, 0.8f); break;
    case 22: compressor.initialize(rate); break;
    case 23: prcrev.initialize(rate); prcrev.set(1.5f, 0.4f); break;
    case 24: jcrev.initialize(rate); jcrev.set(1.5f, 0.4f); break;
    case 25: nrev.initialize(rate); nrev.set(1.5f, 0.4f); break;
    case 26: freeverb.initialize(rate); freeverb.set(0.6f, 0.4f, 0.5f); break;
    case 27: pluck.initialize(rate); pluck.noteOn(220, 0.8f); break;
    case 28: clarinet.initialize(rate); clarinet.noteOn(220, 0.8f); break;
    case 29: flute.initialize(rate); flute.noteOn(440, 0.8f); break;
    case 30: ladder.initialize(rate); ladder.set(700, 0.8f, 2); break;
    default: break;
    }
}

@(llvmAttr("wasm-export-name", "hafen_prepare"))
void hafen_prepare(float sampleRate)
{
    rate = sampleRate;
    block = 0;
    start();
}
@(llvmAttr("wasm-export-name", "hafen_output"))
float* hafen_output(int bus, int channel) { return output[channel].ptr; }
@(llvmAttr("wasm-export-name", "hafen_set_param"))
void hafen_set_param(int id, float value)
{
    block = cast(int) value;
    start();
}

@(llvmAttr("wasm-export-name", "hafen_process"))
void hafen_process(int frames)
{
    foreach (i; 0 .. frames)
    {
        float x = 0;
        if (t < 4800)
        {
            x = 0.4f * source.saw();
            x += 0.1f * noise.tick();
        }
        const release = t == 12_000;
        float left = 0, right = 0;
        switch (block)
        {
        case 0: left = osc.sine(); break;
        case 1: left = osc.saw(); break;
        case 2: left = osc.square(); break;
        case 3: left = osc.triangle(); break;
        case 4: if (release) adsr.off(); left = adsr.tick(); break;
        case 5: left = x.through(onepole); break;
        case 6: left = dcblock.tick(x + 0.2f); break;
        case 7: .. case 13: left = x.through(biquad); break;
        case 14: left = svf.tick(x); break;
        case 15: svf.tick(x); left = svf.band; break;
        case 16: svf.tick(x); left = svf.high; break;
        case 17: delay.write(x); left = delay.read(1000.25f); right = delay.tap(7); break;
        case 18: left = x.through(echo); break;
        case 19: left = chorus.tick(x); right = chorus.right; break;
        case 20: left = x.through(pitch); break;
        case 21: left = x.through(drive); break;
        case 22: left = x.through(compressor); break;
        case 23: left = prcrev.tick(x); right = prcrev.right; break;
        case 24: left = jcrev.tick(x); right = jcrev.right; break;
        case 25: left = nrev.tick(x); right = nrev.right; break;
        case 26: left = freeverb.tick(x); right = freeverb.right; break;
        case 27: if (release) pluck.noteOff(); left = pluck.tick(); break;
        case 28: if (release) clarinet.noteOff(); left = clarinet.tick(); break;
        case 29: if (release) flute.noteOff(); left = flute.tick(); break;
        case 30: left = ladder.tick(x); break;
        default: break;
        }
        output[0][i] = left;
        output[1][i] = right;
        ++t;
    }
}
