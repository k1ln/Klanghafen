// Hot reload, for development builds: watches a .wasm file and builds a new engine on its own
// thread whenever the file changes. The audio thread picks it up with take().
#pragma once
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include "engine.h"

namespace hafen {

class Reloader {
public:
    Reloader(std::string path, float sampleRate, Layout layout);
    ~Reloader();

    // The engine for the file as it was at construction, or nullptr if there was none.
    std::unique_ptr<Engine> first() { return std::move(first_); }

    // Audio thread: if a new engine is ready, puts it into `engine` and returns true. The caller
    // then sends it the parameter values. Never blocks, allocates or frees.
    bool take(std::unique_ptr<Engine>& engine);

private:
    struct Stamp {
        long long time = 0;
        unsigned long long size = 0;
    };
    Stamp stamp() const;
    std::unique_ptr<Engine> load() const;
    void watch();

    const std::string path_;
    const float sampleRate_;
    const Layout layout_;
    Stamp seen_;
    std::unique_ptr<Engine> first_;
    std::atomic<Engine*> next_ { nullptr }; // built, not yet taken
    std::atomic<Engine*> old_ { nullptr };  // replaced, to be freed off the audio thread
    std::mutex mutex_;
    std::condition_variable wake_;
    bool stop_ = false;
    std::thread thread_;
};

} // namespace hafen
