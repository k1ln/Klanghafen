// The plugin's parameters, shared by the host, the audio thread and the UI. One gain so far.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

#include <clap/clap.h>

namespace hafen {

class Params {
public:
    static constexpr clap_id gainId = 1;
    static constexpr double gainMin = -60.0, gainMax = 12.0, gainDefault = 0.0;

    std::atomic<float> gain { static_cast<float>(gainDefault) };

    void set(double value) { gain.store(static_cast<float>(std::clamp(value, gainMin, gainMax))); }

    // Main thread: something the UI did. `type` is a CLAP_EVENT_PARAM_* type. It is queued for
    // the host, which records it as automation.
    void fromUi(std::uint16_t type, double value)
    {
        if (type == CLAP_EVENT_PARAM_VALUE)
            set(value);
        const auto at = written_.load(std::memory_order_relaxed);
        if (at - read_.load(std::memory_order_acquire) >= queue_.size())
            return; // the host has not taken events for a long time
        queue_[at % queue_.size()] = { type, type == CLAP_EVENT_PARAM_VALUE ? gain.load() : 0.0f };
        written_.store(at + 1, std::memory_order_release);
    }

    // process() or flush(): hands the queued UI changes to the host.
    void toHost(const clap_output_events_t* out)
    {
        auto at = read_.load(std::memory_order_relaxed);
        for (; at != written_.load(std::memory_order_acquire); ++at) {
            const Change change = queue_[at % queue_.size()];
            if (change.type == CLAP_EVENT_PARAM_VALUE) {
                clap_event_param_value_t e {};
                e.header = { sizeof e, 0, CLAP_CORE_EVENT_SPACE_ID, change.type, 0 };
                e.param_id = gainId;
                e.note_id = -1;
                e.port_index = e.channel = e.key = -1;
                e.value = change.value;
                out->try_push(out, &e.header);
            } else {
                clap_event_param_gesture_t e {};
                e.header = { sizeof e, 0, CLAP_CORE_EVENT_SPACE_ID, change.type, 0 };
                e.param_id = gainId;
                out->try_push(out, &e.header);
            }
        }
        read_.store(at, std::memory_order_release);
    }

    // What the UI shows.
    std::string json() const
    {
        char text[64];
        const int value = static_cast<int>(std::lround(gain.load() * 1000.0f)); // no locale in JSON
        std::snprintf(text, sizeof text, "{\"values\":[%s%d.%03d]}", value < 0 ? "-" : "",
                      std::abs(value) / 1000, std::abs(value) % 1000);
        return text;
    }

private:
    struct Change {
        std::uint16_t type;
        float value;
    };
    std::array<Change, 256> queue_ {}; // one writer (main thread), one reader
    std::atomic<unsigned> written_ { 0 }, read_ { 0 };
};

} // namespace hafen
