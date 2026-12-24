// The DSP compiled straight to machine code. Used as the reference in tests.
#include "engine.h"

namespace hafen {
namespace {

class Native final : public Engine {
    bool prepare(float sampleRate) override { hafen_prepare(sampleRate); return true; }
    bool setParam(int index, float value) override { hafen_set_param(index, value); return true; }
    float* buffer(int channel) override { return hafen_buffer(channel); }
    bool run(int frames) override { hafen_process(frames); return true; }
};

} // namespace

std::unique_ptr<Engine> makeNativeEngine() { return std::make_unique<Native>(); }

} // namespace hafen
