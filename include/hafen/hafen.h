// Klanghafen: the core for audio plugins. Plugin code includes only this header;
// no plugin-format types appear here.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <memory>
#include <span>

namespace hafen {

struct Parameter {
    unsigned id;          // stable forever: saved in projects and automation
    const char* name;
    const char* unit;
    float min, max, def;  // plain values, not normalised
};

inline constexpr std::size_t maxParameters = 128;

class Processor {
public:
    virtual ~Processor() = default;

    virtual std::span<const Parameter> parameters() const = 0;
    virtual void prepare(double /*sampleRate*/, int /*maxBlockSize*/) {}
    // Audio thread, in place: no allocation, no locks.
    virtual void process(float* const* channels, int numChannels, int numSamples) = 0;

    // Current plain value of parameters()[index].
    float value(std::size_t index) const { return values_[index].load(std::memory_order_relaxed); }
    void setValue(std::size_t index, float v) { values_[index].store(v, std::memory_order_relaxed); }

private:
    std::array<std::atomic<float>, maxParameters> values_ {};
};

struct PluginInfo {
    const char* name;
    const char* vendor;
    const char* version;
    unsigned uid[4];      // unique per plugin, never change it after release
    std::unique_ptr<Processor> (*create)();
};

// Defined by HAFEN_PLUGIN in the plugin's own source.
const PluginInfo& pluginInfo();

} // namespace hafen

#define HAFEN_PLUGIN(Class, Name, Vendor, Version, U1, U2, U3, U4)                       \
    const hafen::PluginInfo& hafen::pluginInfo()                                          \
    {                                                                                   \
        static const PluginInfo info { Name, Vendor, Version, { U1, U2, U3, U4 },       \
            []() -> std::unique_ptr<Processor> { return std::make_unique<Class>(); } }; \
        return info;                                                                    \
    }
