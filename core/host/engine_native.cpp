// The DSP compiled straight to machine code. Used as the reference in tests, which only need
// the required functions.
#include "engine.h"

#include <utility>

namespace hafen {
namespace {

class Native final : public Engine {
    bool prepare(float sampleRate, const Layout& layout) override
    {
        hafen_prepare(sampleRate);
        in_.clear();
        out_.clear();
        for (std::size_t bus = 0; bus < layout.inputs.size(); ++bus)
            for (int c = 0; c < layout.inputs[bus]; ++c)
                in_.push_back(hafen_input(static_cast<int>(bus), c));
        for (std::size_t bus = 0; bus < layout.outputs.size(); ++bus)
            for (int c = 0; c < layout.outputs[bus]; ++c)
                out_.push_back(hafen_output(static_cast<int>(bus), c));
        inputs_ = static_cast<int>(in_.size());
        outputs_ = static_cast<int>(out_.size());
        return true;
    }
    bool setParam(int id, float value) override { hafen_set_param(id, value); return true; }
    float* input(int channel) override { return in_[static_cast<std::size_t>(channel)]; }
    float* output(int channel) override { return out_[static_cast<std::size_t>(channel)]; }
    bool run(int frames) override { hafen_process(frames); return true; }

    std::vector<float*> in_, out_;
};

} // namespace

std::unique_ptr<Engine> makeNativeEngine() { return std::make_unique<Native>(); }

} // namespace hafen
