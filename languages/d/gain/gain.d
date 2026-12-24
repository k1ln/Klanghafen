// Gain in D (betterC). The contract is in core/hafen_dsp.h, the parameters are in plugin.json.
import core.stdc.math : powf;
import ldc.attributes : llvmAttr;

enum maxFrames = 1024;

// __gshared: ordinary globals. D's default would be one copy per thread.
__gshared float[maxFrames][2] input = 0, output = 0;
__gshared float db = 0; // parameter 0
__gshared float current = 1;
__gshared bool snap = true;

extern (C) nothrow @nogc:

@(llvmAttr("wasm-export-name", "hafen_prepare"))
void hafen_prepare(float sampleRate)
{
    snap = true;
}

@(llvmAttr("wasm-export-name", "hafen_input"))
float* hafen_input(int bus, int channel) { return input[channel].ptr; }

@(llvmAttr("wasm-export-name", "hafen_output"))
float* hafen_output(int bus, int channel) { return output[channel].ptr; }

@(llvmAttr("wasm-export-name", "hafen_set_param"))
void hafen_set_param(int id, float value)
{
    if (id == 0)
        db = value;
}

@(llvmAttr("wasm-export-name", "hafen_process"))
void hafen_process(int frames)
{
    const end = powf(10, db / 20);
    if (snap)
    {
        current = end;
        snap = false;
    }
    const step = (end - current) / frames;
    foreach (c; 0 .. 2)
        foreach (i; 0 .. frames)
            output[c][i] = input[c][i] * (current + step * (i + 1));
    current = end;
}
