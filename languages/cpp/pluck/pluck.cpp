// Plucked strings in a reverb, built from the library in lib/cpp. The contract is in
// core/hafen_dsp.h, the parameters are in plugin.json, the blocks in docs/library.md.
#include <array>

#include "hafen_dsp.h"
#include "hafen_lib.hpp"

namespace {

struct String {
    hf::Pluck pluck;
    int noteId = 0, channel = 0, key = -1;
};

std::array<String, 6> strings;
std::size_t next;
hf::DcBlock centre; // takes out the constant offset a pluck leaves
hf::Freeverb reverb;
float output[2][HAFEN_MAX_FRAMES];
float amount = 0.3f, room = 0.7f, level = 0.5f;

// -1 in a note off means "any".
bool matches(int wanted, int actual) { return wanted == -1 || wanted == actual; }

} // namespace

void hafen_reset()
{
    for (auto& string : strings) {
        string.pluck.clear();
        string.key = -1;
    }
    centre.clear();
    reverb.clear();
}

void hafen_prepare(float sampleRate)
{
    hafen_run_constructors();
    for (auto& string : strings)
        string.pluck.init(sampleRate);
    centre.init();
    reverb.init(sampleRate);
    hafen_reset();
}

float* hafen_output(int, int channel) { return output[channel]; }

void hafen_set_param(int id, float value)
{
    if (id == 0) amount = value / 100;
    if (id == 1) room = value / 100;
    if (id == 2) level = hf_db(value);
    reverb.set(room, 0.25f, amount);
}

void hafen_note_on(int noteId, int channel, int key, float velocity)
{
    String& string = strings[next]; // the strings take turns
    next = (next + 1) % strings.size();
    string.noteId = noteId;
    string.channel = channel;
    string.key = key;
    string.pluck.note_on(hf_note_hz(static_cast<float>(key)), velocity);
}

void hafen_note_off(int noteId, int channel, int key, float)
{
    for (auto& s : strings)
        if (s.key >= 0 && matches(noteId, s.noteId) && matches(channel, s.channel) && matches(key, s.key)) {
            s.pluck.note_off();
            s.key = -1;
        }
}

int hafen_tail() { return 6 * 48000; }

void hafen_process(int frames)
{
    for (int i = 0; i < frames; ++i) {
        float x = 0;
        for (auto& string : strings)
            x += string.pluck.tick();
        output[0][i] = level * reverb.tick(centre.tick(x));
        output[1][i] = level * reverb.right;
    }
}
