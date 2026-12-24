// The parameters of plugin.json, shared by the host, the audio thread and the UI.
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

#include "plugin_manifest.h" // generated

namespace hafen {

class Params {
public:
    static constexpr std::size_t count = manifest::params.size();

    Params()
    {
        for (std::size_t i = 0; i < count; ++i)
            set(i, manifest::params[i].def);
    }

    // The position in the list of the parameter with this id, or -1.
    static int indexOf(long long id)
    {
        for (std::size_t i = 0; i < count; ++i)
            if (manifest::params[i].id == id)
                return static_cast<int>(i);
        return -1;
    }

    float get(std::size_t i) const { return values_[i].load(); }

    void set(std::size_t i, double value)
    {
        const auto& p = manifest::params[i];
        if (!std::isfinite(value))
            return;
        value = std::clamp(value, p.min, p.max);
        values_[i].store(static_cast<float>(p.stepped ? std::round(value) : value));
    }

    // Main thread: something the UI did. `type` is a CLAP_EVENT_PARAM_* type. It is queued for
    // the host, which records it as automation.
    void fromUi(std::uint16_t type, std::size_t i, double value)
    {
        if (type == CLAP_EVENT_PARAM_VALUE)
            set(i, value);
        const auto at = written_.load(std::memory_order_relaxed);
        if (at - read_.load(std::memory_order_acquire) >= queue_.size())
            return; // the host has not taken events for a long time
        queue_[at % queue_.size()] = { type, manifest::params[i].id, get(i) };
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
                e.param_id = change.id;
                e.note_id = -1;
                e.port_index = e.channel = e.key = -1;
                e.value = change.value;
                out->try_push(out, &e.header);
            } else {
                clap_event_param_gesture_t e {};
                e.header = { sizeof e, 0, CLAP_CORE_EVENT_SPACE_ID, change.type, 0 };
                e.param_id = change.id;
                out->try_push(out, &e.header);
            }
        }
        read_.store(at, std::memory_order_release);
    }

    // What the UI shows, in the order of plugin.json.
    std::string json() const
    {
        std::string text = "{\"values\":[";
        for (std::size_t i = 0; i < count; ++i) {
            const long long value = std::llround(static_cast<double>(get(i)) * 10000.0); // no locale in JSON
            char number[48];
            std::snprintf(number, sizeof number, "%s%s%lld.%04lld", i ? "," : "", value < 0 ? "-" : "",
                          std::llabs(value) / 10000, std::llabs(value) % 10000);
            text += number;
        }
        return text + "]}";
    }

private:
    struct Change {
        std::uint16_t type;
        clap_id id;
        float value;
    };
    std::array<std::atomic<float>, count> values_ {};
    std::array<Change, 256> queue_ {}; // one writer (main thread), one reader
    std::atomic<unsigned> written_ { 0 }, read_ { 0 };
};

} // namespace hafen
