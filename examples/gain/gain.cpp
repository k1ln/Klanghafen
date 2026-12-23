#include <hafen/hafen.h>

#include <cmath>

class Gain : public hafen::Processor {
public:
    std::span<const hafen::Parameter> parameters() const override
    {
        static constexpr hafen::Parameter params[] { { 1, "Gain", "dB", -60.0f, 12.0f, 0.0f } };
        return params;
    }

    void prepare(double, int) override { current_ = target(); }

    void process(float* const* channels, int numChannels, int numSamples) override
    {
        const float end = target();
        const float step = (end - current_) / static_cast<float>(numSamples);
        for (int c = 0; c < numChannels; ++c)
            for (int i = 0; i < numSamples; ++i)
                channels[c][i] *= current_ + step * static_cast<float>(i + 1);
        current_ = end;
    }

private:
    float target() const { return std::pow(10.0f, value(0) / 20.0f); }
    float current_ = 1.0f;
};

HAFEN_PLUGIN(Gain, "Hafen Gain", "Klanghafen", "0.1.0", 0x6861666E, 0x0C9A41D2, 0x8F3B5E17, 0x00000001)
