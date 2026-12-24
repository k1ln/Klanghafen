// A sidechain compressor in C++. The contract is in core/hafen_dsp.h, the parameters are in plugin.json.
#include <algorithm>
#include <cmath>

#include "hafen_dsp.h"

namespace {

class Compressor {
public:
    void prepare(float sampleRate)
    {
        rate_ = sampleRate;
        reset();
    }
    void reset() { envelope_ = 0; }

    void setParam(int id, float value)
    {
        if (id == 0) threshold_ = value;
        if (id == 1) ratio_ = value;
        if (id == 2) attackMs_ = value;
        if (id == 3) releaseMs_ = value;
        if (id == 4) key_ = value >= 0.5f;
    }

    float* input(int bus, int channel) { return input_[bus][channel]; }
    float* output(int channel) { return output_[channel]; }

    void process(int frames)
    {
        const float attack = coefficient(attackMs_), release = coefficient(releaseMs_);
        for (int i = 0; i < frames; ++i) {
            const float level = std::max(std::fabs(input_[key_][0][i]), std::fabs(input_[key_][1][i]));
            envelope_ = level + (level > envelope_ ? attack : release) * (envelope_ - level);
            const float over = std::max(20.0f * std::log10(std::max(envelope_, 1e-6f)) - threshold_, 0.0f);
            const float gain = std::pow(10.0f, -over * (1.0f - 1.0f / ratio_) / 20.0f);
            for (int c = 0; c < 2; ++c)
                output_[c][i] = input_[0][c][i] * gain;
        }
    }

private:
    float coefficient(float ms) const { return std::exp(-1.0f / (ms * 0.001f * rate_)); }

    float input_[2][2][HAFEN_MAX_FRAMES] {}, output_[2][HAFEN_MAX_FRAMES] {}; // input_[bus][channel]
    float rate_ = 48000, envelope_ = 0;
    float threshold_ = -18, ratio_ = 4, attackMs_ = 10, releaseMs_ = 100;
    int key_ = 0; // the bus the level is taken from: 0 the input, 1 the sidechain
};

Compressor compressor;

} // namespace

void hafen_prepare(float sampleRate) { hafen_run_constructors(); compressor.prepare(sampleRate); }
float* hafen_input(int bus, int channel) { return compressor.input(bus, channel); }
float* hafen_output(int, int channel) { return compressor.output(channel); }
void hafen_set_param(int id, float value) { compressor.setParam(id, value); }
void hafen_reset() { compressor.reset(); }
void hafen_process(int frames) { compressor.process(frames); }
