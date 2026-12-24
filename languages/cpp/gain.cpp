// Gain in C++. The contract is in core/hafen_dsp.h.
#include <cmath>

#include "hafen_dsp.h"

namespace {

class Gain {
public:
    void prepare() { snap_ = true; }
    void setParam(int index, float value) { if (index == 0) db_ = value; }
    float* buffer(int channel) { return buffers_[channel]; }

    void process(int frames)
    {
        const float end = std::pow(10.0f, db_ / 20.0f);
        if (snap_) {
            current_ = end;
            snap_ = false;
        }
        const float step = (end - current_) / static_cast<float>(frames);
        for (auto& channel : buffers_)
            for (int i = 0; i < frames; ++i)
                channel[i] *= current_ + step * static_cast<float>(i + 1);
        current_ = end;
    }

private:
    float buffers_[2][HAFEN_MAX_FRAMES] {};
    float db_ = 0.0f; // parameter 0
    float current_ = 1.0f;
    bool snap_ = true;
};

Gain gain;

} // namespace

void hafen_prepare(float) { hafen_run_constructors(); gain.prepare(); }
float* hafen_buffer(int channel) { return gain.buffer(channel); }
void hafen_set_param(int index, float value) { gain.setParam(index, value); }
void hafen_process(int frames) { gain.process(frames); }
