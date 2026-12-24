// A synth in D (betterC): 8 sine voices, per-note tuning and pitch bend. The contract is in
// core/hafen_dsp.h, the parameters are in plugin.json.
import core.stdc.math : floorf, fminf, powf, sinf;
import ldc.attributes : llvmAttr;

enum maxFrames = 1024;
enum tuningExpression = 2; // HAFEN_EXPRESSION_TUNING

struct Voice
{
    bool active, released;
    int noteId, channel, key;
    float velocity = 0, tuning = 0, phase = 0, envelope = 0, fall = 0; // D's floats start as NaN
    uint age;

    // -1 in a note off or an expression means "any".
    bool isNote(int id, int ch, int k) const nothrow @nogc
    {
        return active && matches(id, noteId) && matches(ch, channel) && matches(k, key);
    }
}

bool matches(int wanted, int actual) nothrow @nogc { return wanted == -1 || wanted == actual; }

// __gshared: ordinary globals. D's default would be one copy per thread.
__gshared Voice[8] voices;
__gshared float[maxFrames][2] output = 0;
__gshared float[16] bend = 0; // semitones, per MIDI channel
__gshared float rate = 48_000, attackMs = 5, releaseMs = 100, level = 0.25;
__gshared uint notes;

extern (C) nothrow @nogc:

@(llvmAttr("wasm-export-name", "hafen_reset"))
void hafen_reset()
{
    voices[] = Voice.init;
    bend[] = 0;
}

@(llvmAttr("wasm-export-name", "hafen_prepare"))
void hafen_prepare(float sampleRate)
{
    rate = sampleRate;
    hafen_reset();
}

@(llvmAttr("wasm-export-name", "hafen_output"))
float* hafen_output(int bus, int channel) { return output[channel].ptr; }

@(llvmAttr("wasm-export-name", "hafen_set_param"))
void hafen_set_param(int id, float value)
{
    if (id == 0) attackMs = value;
    if (id == 1) releaseMs = value;
    if (id == 2) level = powf(10, value / 20);
}

@(llvmAttr("wasm-export-name", "hafen_note_on"))
void hafen_note_on(int noteId, int channel, int key, float velocity)
{
    Voice* voice = &voices[0];
    foreach (ref v; voices) // a free voice, or else the oldest
    {
        if (!v.active) { voice = &v; break; }
        if (v.age < voice.age) voice = &v;
    }
    *voice = Voice.init;
    voice.active = true;
    voice.noteId = noteId;
    voice.channel = channel;
    voice.key = key;
    voice.velocity = velocity;
    voice.age = ++notes;
}

@(llvmAttr("wasm-export-name", "hafen_note_off"))
void hafen_note_off(int noteId, int channel, int key, float velocity)
{
    foreach (ref v; voices)
        if (v.isNote(noteId, channel, key) && !v.released)
        {
            v.released = true;
            v.fall = v.envelope / (releaseMs * 0.001f * rate);
        }
}

@(llvmAttr("wasm-export-name", "hafen_note_expression"))
void hafen_note_expression(int noteId, int channel, int key, int expression, float value)
{
    foreach (ref v; voices)
        if (expression == tuningExpression && v.isNote(noteId, channel, key))
            v.tuning = value;
}

@(llvmAttr("wasm-export-name", "hafen_midi"))
void hafen_midi(int status, int data1, int data2)
{
    if ((status & 0xf0) == 0xe0) // pitch bend, by 2 semitones
        bend[status & 0x0f] = 2.0f * ((data2 << 7 | data1) - 8192) / 8192;
}

@(llvmAttr("wasm-export-name", "hafen_tail"))
int hafen_tail() { return cast(int) (releaseMs * 0.001f * rate) + 1; }

@(llvmAttr("wasm-export-name", "hafen_process"))
void hafen_process(int frames)
{
    const rise = 1 / (attackMs * 0.001f * rate);
    output[0][0 .. frames] = 0;
    foreach (ref v; voices)
    {
        if (!v.active)
            continue;
        const semitones = (v.key - 69) + v.tuning + bend[v.channel & 0x0f];
        const step = 440 * powf(2, semitones / 12) / rate;
        foreach (i; 0 .. frames)
        {
            if (v.released)
            {
                v.envelope -= v.fall;
                if (v.envelope <= 0)
                {
                    v.active = false;
                    break;
                }
            }
            else
                v.envelope = fminf(v.envelope + rise, 1);
            output[0][i] += sinf(6.2831853f * v.phase) * v.envelope * v.velocity * level;
            v.phase += step;
            v.phase -= floorf(v.phase);
        }
    }
    output[1][0 .. frames] = output[0][0 .. frames];
}
