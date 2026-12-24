// What a plugin window does besides parameters: it plays notes (hafen.note) and shows the level
// (hafen.onLevel). The window writes on the main thread, the audio thread reads; the other way round
// for the level.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace hafen {

class Page {
public:
    // Main thread. velocity 0..1; 0 lets the key go.
    void note(int key, double velocity)
    {
        if (key < 0 || key > 127 || !std::isfinite(velocity))
            return;
        const int v = velocity > 0 ? std::max(1, static_cast<int>(std::lround(std::min(velocity, 1.0) * 127))) : 0;
        const auto at = written_.load(std::memory_order_relaxed);
        if (at - read_.load(std::memory_order_acquire) >= queue_.size())
            return; // audio is not running
        queue_[at % queue_.size()] = static_cast<std::uint16_t>(key << 8 | v);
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
        const std::uint16_t next = queue_[at % queue_.size()];
        read_.store(at + 1, std::memory_order_release);
        key = next >> 8;
        velocity = static_cast<float>(next & 0xff) / 127.0f;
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

private:
    std::array<std::uint16_t, 256> queue_ {};
    std::atomic<unsigned> written_ { 0 }, read_ { 0 };
    std::array<bool, 128> held_ {}; // main thread only
    std::array<std::atomic<float>, 2> peak_ {};
};

} // namespace hafen
