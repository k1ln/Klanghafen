// Gain in C++. The contract is in core/hafen_dsp.h, the parameters are in plugin.json.
#include <cmath>

#include "hafen_dsp.h"

namespace {

class Gain {
public:
    void prepare() { snap_ = true; }
    void setParam(int id, float value) { if (id == 0) db_ = value; }
    float* input(int channel) { return input_[channel]; }
    float* output(int channel) { return output_[channel]; }

    void process(int frames)
    {
        const float end = std::pow(10.0f, db_ / 20.0f);
        if (snap_) {
            current_ = end;
            snap_ = false;
        }
        const float step = (end - current_) / static_cast<float>(frames);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < frames; ++i)
                output_[c][i] = input_[c][i] * (current_ + step * static_cast<float>(i + 1));
        current_ = end;
    }

private:
    float input_[2][HAFEN_MAX_FRAMES] {}, output_[2][HAFEN_MAX_FRAMES] {};
    float db_ = 0.0f; // parameter 0
    float current_ = 1.0f;
    bool snap_ = true;
};

Gain gain;

} // namespace

void hafen_prepare(float) { hafen_run_constructors(); gain.prepare(); }
float* hafen_input(int, int channel) { return gain.input(channel); }
float* hafen_output(int, int channel) { return gain.output(channel); }
void hafen_set_param(int id, float value) { gain.setParam(id, value); }
void hafen_process(int frames) { gain.process(frames); }
