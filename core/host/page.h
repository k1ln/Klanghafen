// What a plugin window does besides parameters: it plays notes (hafen.note) and shows the level
// (hafen.onLevel) and what the module has for it (hafen.onDisplay). The window writes on the main
// thread, the audio thread reads; the other way round for level and display.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "hafen_dsp.h"

namespace hafen {

class Page {
public:
    // Main thread. velocity 0..1; 0 lets the key go. asGiven: the number reaches the code unchanged,
    // for apps whose pages and code agree on more than loudness (plugins with a pool).
    void note(int key, double velocity, bool asGiven = false)
    {
        if (key < 0 || key > 127 || !std::isfinite(velocity))
            return;
        float v = velocity > 0 ? static_cast<float>(std::min(velocity, 1.0e9)) : 0.0f;
        if (!asGiven && v > 0) // the steps of MIDI
            v = static_cast<float>(std::max(1, static_cast<int>(std::lround(std::min(v, 1.0f) * 127)))) / 127.0f;
        std::uint32_t bits;
        std::memcpy(&bits, &v, sizeof bits);
        const auto at = written_.load(std::memory_order_relaxed);
        if (at - read_.load(std::memory_order_acquire) >= queue_.size())
            return; // audio is not running
        queue_[at % queue_.size()] = static_cast<std::uint64_t>(key) << 32 | bits;
        held_[static_cast<std::size_t>(key)] = v > 0;
        written_.store(at + 1, std::memory_order_release);
    }

    // Main thread, when the window closes: nothing may hang.
    void releaseAll()
    {
        for (int key = 0; key < 128; ++key)
            if (held_[static_cast<std::size_t>(key)])
                note(key, 0);
    }

    // Audio thread: the next note the window played.
    bool take(int& key, float& velocity)
    {
        const auto at = read_.load(std::memory_order_relaxed);
        if (at == written_.load(std::memory_order_acquire))
            return false;
        const std::uint64_t next = queue_[at % queue_.size()];
        read_.store(at + 1, std::memory_order_release);
        key = static_cast<int>(next >> 32);
        const auto bits = static_cast<std::uint32_t>(next);
        std::memcpy(&velocity, &bits, sizeof velocity);
        return true;
    }

    // Audio thread: the output's samples, one channel at a time (0 left, 1 right).
    void measure(int channel, const float* samples, std::uint32_t frames)
    {
        float peak = peak_[channel].load(std::memory_order_relaxed);
        for (std::uint32_t i = 0; i < frames; ++i)
            peak = std::max(peak, std::fabs(samples[i])); // a NaN is left out
        peak_[channel].store(peak, std::memory_order_relaxed);
    }

    // Main thread: the highest levels since the last call, as JSON "[left,right]".
    std::string level()
    {
        long long v[2];
        for (int c = 0; c < 2; ++c)
            v[c] = std::llround(std::min(peak_[c].exchange(0, std::memory_order_relaxed), 100.0f) * 10000.0f);
        char text[64]; // no locale in JSON
        std::snprintf(text, sizeof text, "[%lld.%04lld,%lld.%04lld]", v[0] / 10000, v[0] % 10000, v[1] / 10000, v[1] % 10000);
        return text;
    }

    // Audio thread: the module's values for its window.
    void show(const float* values)
    {
        for (int i = 0; i < HAFEN_DISPLAY_SLOTS; ++i)
            display_[static_cast<std::size_t>(i)].store(values[i], std::memory_order_relaxed);
        hasDisplay_.store(true, std::memory_order_release);
    }

    // Main thread: them as JSON "[..]", empty if the module has none.
    std::string display() const
    {
        if (!hasDisplay_.load(std::memory_order_acquire))
            return {};
        std::string out = "[";
        for (const auto& slot : display_) {
            const float v = slot.load(std::memory_order_relaxed);
            const long long n = std::isfinite(v) ? std::llround(std::clamp(v, -1.0e9f, 1.0e9f) * 10000.0) : 0;
            char text[32]; // no locale in JSON
            std::snprintf(text, sizeof text, "%s%lld.%04lld,", n < 0 ? "-" : "", std::llabs(n) / 10000, std::llabs(n) % 10000);
            out += text;
        }
        out.back() = ']';
        return out;
    }

private:
    std::array<std::atomic<float>, HAFEN_DISPLAY_SLOTS> display_ {};
    std::atomic<bool> hasDisplay_ { false };
    std::array<std::uint64_t, 256> queue_ {};
    std::atomic<unsigned> written_ { 0 }, read_ { 0 };
    std::array<bool, 128> held_ {}; // main thread only
    std::array<std::atomic<float>, 2> peak_ {};
};

} // namespace hafen
