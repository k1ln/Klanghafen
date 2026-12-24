// Plucked strings in a reverb, built from the library in lib/d. The contract is in
// core/hafen_dsp.h, the parameters are in plugin.json, the blocks in docs/library.md.
import hafen;
import ldc.attributes : llvmAttr;

enum maxFrames = 1024;

struct String
{
    Pluck pluck;
    int noteId, channel;
    int key; // -1: let go
}

// __gshared: ordinary globals. D's default would be one copy per thread.
__gshared String[6] strings;
__gshared size_t next;
__gshared DcBlock centre; // takes out the constant offset a pluck leaves
__gshared Freeverb reverb;
__gshared float[maxFrames][2] output = 0;
__gshared float amount = 0.3, room = 0.7, level = 0.5;

// -1 in a note off means "any".
bool matches(int wanted, int actual) nothrow @nogc { return wanted == -1 || wanted == actual; }

extern (C) nothrow @nogc:

@(llvmAttr("wasm-export-name", "hafen_reset"))
void hafen_reset()
{
    foreach (ref s; strings)
    {
        s.pluck.clear();
        s.key = -1;
    }
    centre.clear();
    reverb.clear();
}

@(llvmAttr("wasm-export-name", "hafen_prepare"))
void hafen_prepare(float sampleRate)
{
    foreach (ref s; strings)
        s.pluck.initialize(sampleRate);
    centre.initialize();
    reverb.initialize(sampleRate);
    hafen_reset();
}

@(llvmAttr("wasm-export-name", "hafen_output"))
float* hafen_output(int bus, int channel) { return output[channel].ptr; }

@(llvmAttr("wasm-export-name", "hafen_set_param"))
void hafen_set_param(int id, float value)
{
    if (id == 0) amount = value / 100;
    if (id == 1) room = value / 100;
    if (id == 2) level = db(value);
    reverb.set(room, 0.25f, amount);
}

@(llvmAttr("wasm-export-name", "hafen_note_on"))
void hafen_note_on(int noteId, int channel, int key, float velocity)
{
    String* s = &strings[next]; // the strings take turns
    next = (next + 1) % strings.length;
    s.noteId = noteId;
    s.channel = channel;
    s.key = key;
    s.pluck.noteOn(noteHz(key), velocity);
}

@(llvmAttr("wasm-export-name", "hafen_note_off"))
void hafen_note_off(int noteId, int channel, int key, float velocity)
{
    foreach (ref s; strings)
        if (s.key >= 0 && matches(noteId, s.noteId) && matches(channel, s.channel) && matches(key, s.key))
        {
            s.pluck.noteOff();
            s.key = -1;
        }
}

@(llvmAttr("wasm-export-name", "hafen_tail"))
int hafen_tail() { return 6 * 48_000; }

@(llvmAttr("wasm-export-name", "hafen_process"))
void hafen_process(int frames)
{
    foreach (i; 0 .. frames)
    {
        float x = 0;
        foreach (ref s; strings)
            x += s.pluck.tick();
        output[0][i] = level * reverb.tick(centre.tick(x));
        output[1][i] = level * reverb.right;
    }
}
