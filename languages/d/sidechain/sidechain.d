// A sidechain compressor in D (betterC). The contract is in core/hafen_dsp.h, the parameters are
// in plugin.json.
import core.stdc.math : expf, fabsf, fmaxf, log10f, powf;
import ldc.attributes : llvmAttr;

enum maxFrames = 1024;
alias Stereo = float[maxFrames][2];

// __gshared: ordinary globals. D's default would be one copy per thread.
__gshared Stereo[2] input = 0; // by bus: the input, the sidechain
__gshared Stereo output = 0;
__gshared float rate = 48_000, envelope = 0;
__gshared float threshold = -18, ratio = 4, attackMs = 10, releaseMs = 100;
__gshared int key = 0; // the bus the level is taken from

extern (C) nothrow @nogc:

@(llvmAttr("wasm-export-name", "hafen_prepare"))
void hafen_prepare(float sampleRate)
{
    rate = sampleRate;
    envelope = 0;
}

@(llvmAttr("wasm-export-name", "hafen_input"))
float* hafen_input(int bus, int channel) { return input[bus][channel].ptr; }

@(llvmAttr("wasm-export-name", "hafen_output"))
float* hafen_output(int bus, int channel) { return output[channel].ptr; }

@(llvmAttr("wasm-export-name", "hafen_set_param"))
void hafen_set_param(int id, float value)
{
    switch (id)
    {
        case 0: threshold = value; break;
        case 1: ratio = value; break;
        case 2: attackMs = value; break;
        case 3: releaseMs = value; break;
        case 4: key = value >= 0.5f; break;
        default: break;
    }
}

@(llvmAttr("wasm-export-name", "hafen_reset"))
void hafen_reset() { envelope = 0; }

float coefficient(float ms) { return expf(-1 / (ms * 0.001f * rate)); }

@(llvmAttr("wasm-export-name", "hafen_process"))
void hafen_process(int frames)
{
    const attack = coefficient(attackMs), release = coefficient(releaseMs);
    foreach (i; 0 .. frames)
    {
        const level = fmaxf(fabsf(input[key][0][i]), fabsf(input[key][1][i]));
        envelope = level + (level > envelope ? attack : release) * (envelope - level);
        const over = fmaxf(20 * log10f(fmaxf(envelope, 1e-6f)) - threshold, 0);
        const gain = powf(10, -over * (1 - 1 / ratio) / 20);
        foreach (c; 0 .. 2)
            output[c][i] = input[0][c][i] * gain;
    }
}
