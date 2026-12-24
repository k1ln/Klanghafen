#include "engine.h"

#include <cstring>

namespace hafen {

bool Engine::process(const float* const* in, float* const* out, int offset, int frames)
{
    if (frames <= 0 || frames > HAFEN_MAX_FRAMES)
        return frames == 0;
    const auto bytes = sizeof(float) * static_cast<std::size_t>(frames);
    for (int c = 0; c < inputs_; ++c) {
        float* buffer = input(c);
        if (!buffer)
            return false;
        if (in[c])
            std::memcpy(buffer, in[c] + offset, bytes);
        else
            std::memset(buffer, 0, bytes);
    }
    if (!run(frames))
        return false;
    for (int c = 0; c < outputs_; ++c) {
        const float* buffer = output(c);
        if (!buffer)
            return false;
        if (out[c])
            std::memcpy(out[c] + offset, buffer, bytes);
    }
    return true;
}

namespace {

class Silent final : public Engine {
public:
    bool prepare(float, const Layout& layout) override
    {
        inputs_ = outputs_ = 0;
        for (const int channels : layout.inputs)
            inputs_ += channels;
        for (const int channels : layout.outputs)
            outputs_ += channels;
        return true;
    }
    bool setParam(int, float) override { return true; }

private:
    float* input(int) override { return scratch_; }
    float* output(int) override { return zeros_; }
    bool run(int) override { return true; }

    float scratch_[HAFEN_MAX_FRAMES] {}, zeros_[HAFEN_MAX_FRAMES] {};
};

} // namespace

std::unique_ptr<Engine> makeSilentEngine() { return std::make_unique<Silent>(); }

} // namespace hafen
