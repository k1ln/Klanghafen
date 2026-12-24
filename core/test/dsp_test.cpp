// dsp_test <module.wasm> [--gain] [--bench]
// Runs one DSP as native code and in Wasmtime, and checks that both sound the same.
//   --gain   also check the output is the input at -6 dB, then at 0 dB
//   --bench  also print CPU time per engine (run alone, nothing else busy)
//   --trap   the module is core/test/trap.c: check that its faults are caught
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "engine.h"

namespace {

constexpr int frames = 4096 + 17; // longer than HAFEN_MAX_FRAMES, and uneven

const hafen::Layout stereo { { 2 }, { 2 } };

struct Signal {
    std::vector<float> left = std::vector<float>(frames), right = std::vector<float>(frames);
    Signal()
    {
        unsigned seed = 1;
        for (int i = 0; i < frames; ++i) {
            seed = seed * 1103515245u + 12345u;
            left[i] = static_cast<float>(seed >> 16 & 0xffff) / 65536.0f - 0.5f;
            right[i] = std::sin(0.01f * static_cast<float>(i));
        }
    }
};

// Runs the first `length` frames of `in` through the engine, in pieces it can take.
bool process(hafen::Engine& engine, const Signal& in, Signal& out, int length)
{
    const float* const from[] { in.left.data(), in.right.data() };
    float* const to[] { out.left.data(), out.right.data() };
    for (int at = 0; at < length; at += HAFEN_MAX_FRAMES)
        if (!engine.process(from, to, at, std::min(HAFEN_MAX_FRAMES, length - at)))
            return false;
    return true;
}

// Sets the parameter, lets smoothing settle, returns the output of one more run.
bool render(hafen::Engine& engine, float db, const Signal& in, Signal& out)
{
    if (!engine.setParam(0, db))
        return false;
    for (int i = 0; i < 40; ++i)
        if (!process(engine, in, out, frames))
            return false;
    return true;
}

float difference(const Signal& a, const Signal& b, float scaleB = 1.0f)
{
    float worst = 0;
    for (int i = 0; i < frames; ++i) {
        worst = std::max(worst, std::fabs(a.left[i] - scaleB * b.left[i]));
        worst = std::max(worst, std::fabs(a.right[i] - scaleB * b.right[i]));
    }
    return worst;
}

double nanosPerFrame(hafen::Engine& engine, int block)
{
    const Signal in;
    Signal out;
    double best = 1e30;
    for (int round = 0; round < 7; ++round) {
        const int blocks = 2'000'000 / block;
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < blocks; ++i)
            process(engine, in, out, block);
        const std::chrono::duration<double, std::nano> took = std::chrono::steady_clock::now() - start;
        best = std::min(best, took.count() / (static_cast<double>(blocks) * block));
    }
    return best;
}

std::unique_ptr<hafen::Engine> loadWasm(const char* path)
{
    std::ifstream file(path, std::ios::binary);
    const std::vector<std::uint8_t> wasm { std::istreambuf_iterator<char>(file), {} };
    return hafen::makeWasmtimeEngine(wasm.data(), wasm.size());
}

// Each fault must make process() return false, in a fresh engine every time.
int checkTraps(const char* wasmPath)
{
    const char* faults[] { "trap", "out of bounds", "stack overflow" };
    int failures = 0;
    for (int mode = 1; mode <= 3; ++mode) {
        auto engine = loadWasm(wasmPath);
        const Signal in;
        Signal out;
        const bool caught = engine && engine->prepare(48000.0f, stereo) && engine->setParam(0, static_cast<float>(mode))
            && !process(*engine, in, out, 64);
        failures += !caught;
        std::printf("%s %s caught\n", caught ? "ok  " : "FAIL", faults[mode - 1]);
    }
    return failures ? 1 : 0;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <module.wasm> [--gain] [--bench]\n", argv[0]);
        return 2;
    }
    if (argc > 2 && std::string(argv[2]) == "--trap")
        return checkTraps(argv[1]);
    bool gain = false, bench = false;
    for (int i = 2; i < argc; ++i) {
        gain |= std::string(argv[i]) == "--gain";
        bench |= std::string(argv[i]) == "--bench";
    }

    struct Entry { const char* name; std::unique_ptr<hafen::Engine> engine; };
    Entry entries[] { { "native", hafen::makeNativeEngine() },
                      { "wasmtime", loadWasm(argv[1]) } };

    const Signal in;
    Signal reference[2];
    int failures = 0;
    for (auto& [name, engine] : entries) {
        if (!engine || !engine->prepare(48000.0f, stereo)) {
            std::printf("FAIL %s: does not start\n", name);
            return 1;
        }
        const float dbs[2] { -6.0f, 0.0f };
        for (int k = 0; k < 2; ++k) {
            Signal out;
            if (!render(*engine, dbs[k], in, out)) {
                std::printf("FAIL %s: trapped\n", name);
                return 1;
            }
            if (engine == entries[0].engine)
                reference[k] = out;
            float error = difference(out, reference[k]);
            if (gain)
                error = std::max(error, difference(out, in, std::pow(10.0f, dbs[k] / 20.0f)));
            const bool ok = error < 1e-3f;
            failures += !ok;
            std::printf("%s %-8s %+.0f dB  max error %.2g\n", ok ? "ok  " : "FAIL", name, dbs[k], error);
        }
    }

    if (bench)
        for (const int block : { 64, 512 }) {
            double native = 0;
            for (auto& [name, engine] : entries) {
                engine->setParam(0, -6.0f);
                const double ns = nanosPerFrame(*engine, block);
                if (native == 0)
                    native = ns;
                std::printf("bench block=%-3d %-8s %7.2f ns/frame  %5.2fx native  %.3f%% of one core at 48 kHz\n",
                            block, name, ns, ns / native, ns * 48000.0 * 100.0 / 1e9);
            }
        }
    return failures ? 1 : 0;
}
