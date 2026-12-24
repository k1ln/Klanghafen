// Drive, filter, echo and reverb in a row, built from the library in lib/cpp. The contract is in
// core/hafen_dsp.h, the parameters are in plugin.json, the blocks in docs/library.md.
#include <array>

#include "hafen_dsp.h"
#include "hafen_lib.hpp"

namespace {

struct Channel {
    hf::Drive drive { 0.2f };
    hf::Svf filter;
    hf::Echo echo;
    hf::Freeverb reverb;
};

std::array<Channel, 2> channels;
float input[2][HAFEN_MAX_FRAMES], output[2][HAFEN_MAX_FRAMES];

} // namespace

void hafen_reset()
{
    for (auto& channel : channels) {
        channel.filter.clear();
        channel.echo.clear();
        channel.reverb.clear();
    }
}

void hafen_prepare(float sampleRate)
{
    hafen_run_constructors();
    for (auto& channel : channels) {
        channel.filter.init(sampleRate);
        channel.echo.init(sampleRate);
        channel.reverb.init(sampleRate);
    }
}

float* hafen_input(int, int channel) { return input[channel]; }
float* hafen_output(int, int channel) { return output[channel]; }

void hafen_set_param(int id, float value)
{
    for (std::size_t c = 0; c < 2; ++c) {
        if (id == 0) channels[c].drive.amount = value / 100;
        if (id == 1) channels[c].filter.set(value);
        if (id == 2) channels[c].echo.set(c ? 0.375f : 0.25f, 0.35f, value / 100); // seconds
        if (id == 3) channels[c].reverb.set(0.7f, 0.25f, value / 100);
    }
}

int hafen_tail() { return 6 * 48000; }

void hafen_process(int frames)
{
    for (std::size_t c = 0; c < 2; ++c) {
        auto& fx = channels[c];
        for (int i = 0; i < frames; ++i) {
            // x >> block: the sample goes into the block, and what comes out goes on.
            const float x = input[c][i] >> fx.drive >> fx.filter >> fx.echo >> fx.reverb;
            output[c][i] = c ? fx.reverb.right : x; // the right side of the second reverb: wider
        }
    }
}
