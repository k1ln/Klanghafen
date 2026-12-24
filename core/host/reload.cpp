#include "reload.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#include <vector>

namespace hafen {

Reloader::Reloader(std::string path, float sampleRate, Layout layout)
    : path_(std::move(path))
    , sampleRate_(sampleRate)
    , layout_(std::move(layout))
{
    seen_ = stamp(); // before loading, so a change during the load is not missed
    if (seen_.size)
        first_ = load();
    thread_ = std::thread([this] { watch(); });
}

Reloader::~Reloader()
{
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    thread_.join(); // before the host can unload the plugin
    delete next_.load();
    delete old_.load();
}

bool Reloader::take(std::unique_ptr<Engine>& engine)
{
    if (old_.load()) // the previous one is not freed yet; try again next block
        return false;
    Engine* next = next_.exchange(nullptr);
    if (!next)
        return false;
    old_.store(engine.release());
    engine.reset(next);
    return true;
}

Reloader::Stamp Reloader::stamp() const
{
    std::error_code error;
    const auto time = std::filesystem::last_write_time(path_, error);
    if (error)
        return {};
    const auto size = std::filesystem::file_size(path_, error);
    if (error)
        return {};
    return { static_cast<long long>(time.time_since_epoch().count()), size };
}

std::unique_ptr<Engine> Reloader::load() const
{
    std::ifstream file(path_, std::ios::binary);
    const std::vector<std::uint8_t> wasm { std::istreambuf_iterator<char>(file), {} };
    auto engine = makeWasmtimeEngine(wasm.data(), wasm.size());
    if (engine && !engine->prepare(sampleRate_, layout_))
        engine.reset();
    return engine;
}

void Reloader::watch()
{
    std::unique_lock<std::mutex> lock(mutex_);
    while (!wake_.wait_for(lock, std::chrono::milliseconds(100), [this] { return stop_; })) {
        delete old_.exchange(nullptr);
        const Stamp now = stamp();
        if (!now.size || (now.time == seen_.time && now.size == seen_.size))
            continue;
        seen_ = now;
        if (auto engine = load()) {
            delete next_.exchange(engine.release()); // one the audio thread never took
            std::fprintf(stderr, "hafen: reloaded %s\n", path_.c_str());
        } else {
            std::fprintf(stderr, "hafen: keeping the previous DSP, cannot load %s\n", path_.c_str());
        }
    }
}

} // namespace hafen
