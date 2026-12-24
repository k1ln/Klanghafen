// Drive, filter, echo and reverb in a row, built from the library in lib/d. The contract is in
// core/hafen_dsp.h, the parameters are in plugin.json, the blocks in docs/library.md.
import hafen;
import ldc.attributes : llvmAttr;

enum maxFrames = 1024;

struct Channel // one per channel
{
    Drive drive;
    Svf filter;
    Echo echo;
    Freeverb reverb;
}

// __gshared: ordinary globals. D's default would be one copy per thread.
__gshared Channel[2] channels;
__gshared float[maxFrames][2] input = 0, output = 0;

extern (C) nothrow @nogc:

@(llvmAttr("wasm-export-name", "hafen_reset"))
void hafen_reset()
{
    foreach (ref c; channels)
    {
        c.filter.clear();
        c.echo.clear();
        c.reverb.clear();
    }
}

@(llvmAttr("wasm-export-name", "hafen_prepare"))
void hafen_prepare(float sampleRate)
{
    foreach (ref c; channels)
    {
        c.filter.initialize(sampleRate);
        c.echo.initialize(sampleRate);
        c.reverb.initialize(sampleRate);
    }
}

@(llvmAttr("wasm-export-name", "hafen_input"))
float* hafen_input(int bus, int channel) { return input[channel].ptr; }

@(llvmAttr("wasm-export-name", "hafen_output"))
float* hafen_output(int bus, int channel) { return output[channel].ptr; }

@(llvmAttr("wasm-export-name", "hafen_set_param"))
void hafen_set_param(int id, float value)
{
    foreach (i, ref c; channels)
    {
        if (id == 0) c.drive.amount = value / 100;
        if (id == 1) c.filter.set(value);
        if (id == 2) c.echo.set(i == 0 ? 0.25f : 0.375f, 0.35f, value / 100); // seconds
        if (id == 3) c.reverb.set(0.7f, 0.25f, value / 100);
    }
}

@(llvmAttr("wasm-export-name", "hafen_tail"))
int hafen_tail() { return 6 * 48_000; }

@(llvmAttr("wasm-export-name", "hafen_process"))
void hafen_process(int frames)
{
    foreach (side, ref c; channels)
        foreach (i; 0 .. frames)
        {
            const x = input[side][i].through(c.drive).through(c.filter).through(c.echo).through(c.reverb);
            // The right side of the second reverb: wider.
            output[side][i] = side == 0 ? x : c.reverb.right;
        }
}
