// Replaces a module under a running Reloader and checks what the audio thread gets.
//   reload_test <gain.wasm> <trap.wasm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <thread>
#include <vector>

#include "reload.h"

namespace fs = std::filesystem;

namespace {

const char* const live = "reload_live.wasm";
const hafen::Layout stereo { { 2 }, { 2 } };
int failures = 0;

void check(bool ok, const char* what)
{
    failures += !ok;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}

// As the hafen command does it: write beside the file, then rename over it.
void publish(const fs::path& module)
{
    const fs::path part = std::string(live) + ".part";
    fs::remove(part);
    fs::copy_file(module, part);
    fs::last_write_time(part, fs::file_time_type::clock::now()); // a copy keeps the old time
    fs::rename(part, live);
}

// Plays the audio thread: asks for a new engine until one arrives or the time is up.
bool await(hafen::Reloader& reloader, std::unique_ptr<hafen::Engine>& engine, int milliseconds)
{
    for (int waited = 0; waited < milliseconds; waited += 10) {
        if (reloader.take(engine))
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

// The last output sample for a constant input of 0.5, or NaN if processing failed.
float level(hafen::Engine* engine, float param)
{
    const std::vector<float> in(64, 0.5f);
    std::vector<float> left(64), right(64);
    const float* const from[] { in.data(), in.data() };
    float* const to[] { left.data(), right.data() };
    if (!engine || !engine->setParam(0, param) || !engine->process(from, to, 0, 64))
        return std::nanf("");
    return left.back();
}

bool isGain(hafen::Engine* engine) // -6 dB on 0.5; the settle time of a smoothed gain does not matter
{
    float out = 0;
    for (int block = 0; block < 100; ++block)
        out = level(engine, -6.0f);
    return std::fabs(out - 0.5f * std::pow(10.0f, -6.0f / 20.0f)) < 1e-3f;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc != 3) {
        std::fprintf(stderr, "usage: reload_test <gain.wasm> <trap.wasm>\n");
        return 2;
    }
    fs::remove(live);
    hafen::Reloader reloader(live, 48000.0f, stereo);
    std::unique_ptr<hafen::Engine> engine = reloader.first();
    check(!engine, "nothing to load yet");

    publish(argv[1]);
    check(await(reloader, engine, 5000) && isGain(engine.get()), "a new file is picked up");

    std::ofstream(std::string(live) + ".part") << "not wasm";
    fs::rename(std::string(live) + ".part", live);
    check(!await(reloader, engine, 1000) && isGain(engine.get()), "a broken file keeps the old DSP");

    publish(argv[2]); // core/test/trap.c: passes audio through, and crashes when the parameter is 1
    check(await(reloader, engine, 5000) && level(engine.get(), 0.0f) == 0.5f, "a changed DSP replaces the old one");
    check(std::isnan(level(engine.get(), 1.0f)), "a crashing DSP is contained");

    publish(argv[1]);
    check(await(reloader, engine, 5000) && isGain(engine.get()), "the next good build recovers");

    check(hafen::Reloader(live, 48000.0f, stereo).first() != nullptr, "an existing file is loaded at once");
    fs::remove(live);
    return failures ? 1 : 0;
}
