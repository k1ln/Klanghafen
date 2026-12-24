// The same audio test for every language's sidechain compressor and synth (languages/*/).
//   template_test <module.wasm> <sidechain|synth>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "engine.h"

namespace {

constexpr float rate = 48000;
int failures = 0;

void check(bool ok, const char* what)
{
    failures += !ok;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}

bool near(double a, double b, double tolerance) { return std::fabs(a - b) <= tolerance; }

std::unique_ptr<hafen::Engine> load(const char* path)
{
    std::ifstream file(path, std::ios::binary);
    const std::vector<std::uint8_t> wasm { std::istreambuf_iterator<char>(file), {} };
    return hafen::makeWasmtimeEngine(wasm.data(), wasm.size());
}

using Audio = std::vector<std::vector<float>>;

// Runs `frames` in blocks of 512. Each input channel is held at one level.
Audio play(hafen::Engine& engine, int frames, const std::vector<float>& levels, int outputs)
{
    Audio in, out(static_cast<std::size_t>(outputs), std::vector<float>(static_cast<std::size_t>(frames), 123.0f));
    for (const float level : levels)
        in.emplace_back(512, level);
    std::vector<const float*> from;
    for (const auto& channel : in)
        from.push_back(channel.data());

    bool ok = true;
    std::vector<float*> to(out.size());
    for (int at = 0; at < frames; at += 512) {
        for (std::size_t c = 0; c < out.size(); ++c)
            to[c] = out[c].data() + at;
        ok = engine.process(from.data(), to.data(), 0, std::min(512, frames - at)) && ok;
    }
    if (!ok)
        check(false, "processes without trapping");
    return out;
}

float peak(const std::vector<float>& samples, std::size_t from = 0)
{
    float worst = 0;
    for (std::size_t i = from; i < samples.size(); ++i)
        worst = std::max(worst, std::fabs(samples[i]));
    return worst;
}

int risingCrossings(const std::vector<float>& samples)
{
    int n = 0;
    for (std::size_t i = 1; i < samples.size(); ++i)
        n += samples[i - 1] < 0 && samples[i] >= 0;
    return n;
}

// Parameters: 0 threshold, 1 ratio, 2 attack, 3 release, 4 key (0 input, 1 sidechain).
void sidechain(hafen::Engine& engine)
{
    check(engine.prepare(rate, { { 2, 2 }, { 2 } }), "starts");
    const float set[] { -18, 4, 10, 100, 1 };
    for (int id = 0; id < 5; ++id)
        engine.setParam(id, set[id]);

    // 0 dB on the sidechain is 18 dB over the threshold: at 4:1, 13.5 dB of reduction.
    const double reduced = std::pow(10.0, -13.5 / 20);
    Audio out = play(engine, 48000, { 0.25f, -0.25f, 1, 1 }, 2);
    check(near(out[0].back(), 0.25 * reduced, 1e-3) && near(out[1].back(), -0.25 * reduced, 1e-3),
          "the sidechain turns both channels down");
    out = play(engine, 48000, { 0.25f, -0.25f, 0, 0 }, 2);
    check(near(out[0].back(), 0.25, 1e-3) && near(out[1].back(), -0.25, 1e-3), "a silent sidechain leaves them alone");

    engine.setParam(4, 0);
    out = play(engine, 48000, { 1, 1, 0, 0 }, 2);
    check(near(out[0].back(), reduced, 1e-3), "keyed on the input, it compresses that");
}

// Parameters: 0 attack, 1 release, 2 level.
void synth(hafen::Engine& engine)
{
    check(engine.prepare(rate, { {}, { 2 } }), "starts");
    const float set[] { 5, 100, -12 };
    for (int id = 0; id < 3; ++id)
        engine.setParam(id, set[id]);

    check(peak(play(engine, 512, {}, 2)[0]) == 0, "silent without a note");
    engine.noteOn(1, 0, 69, 1.0f);
    Audio out = play(engine, 48000, {}, 2);
    check(near(risingCrossings(out[0]), 440, 2), "A4 sounds at 440 Hz");
    check(near(peak(out[0], 4800), std::pow(10.0, -12 / 20.0), 0.01) && out[0] == out[1], "at its level, on both sides");

    engine.noteExpression(1, 0, 69, HAFEN_EXPRESSION_TUNING, 12);
    check(near(risingCrossings(play(engine, 48000, {}, 2)[0]), 880, 2), "note expression bends it an octave up");
    engine.noteExpression(1, 0, 69, HAFEN_EXPRESSION_TUNING, 0);
    engine.midi(0xe0, 127, 127);
    check(near(risingCrossings(play(engine, 48000, {}, 2)[0]), 493.9, 2), "pitch bend bends it two semitones up");
    engine.midi(0xe0, 0, 64);

    check(engine.tail() >= 4800 && engine.tail() < 6000, "the tail is the release time");
    engine.noteOff(1, 0, 69, 0);
    out = play(engine, 24000, {}, 2);
    check(peak(out[0]) > 0 && peak(out[0], 12000) == 0, "it fades out after the note off");

    engine.noteOn(-1, 0, 60, 0.5f);
    engine.noteOn(-1, 0, 67, 0.5f);
    check(peak(play(engine, 4800, {}, 2)[0]) > 0.1f, "plays a chord");
    engine.noteOff(-1, -1, -1, 0);
    check(peak(play(engine, 24000, {}, 2)[0], 12000) == 0, "one note off for all silences it");

    engine.noteOn(2, 0, 69, 1.0f);
    play(engine, 4800, {}, 2);
    engine.reset();
    check(peak(play(engine, 512, {}, 2)[0]) == 0, "reset silences it at once");
}

} // namespace

int main(int argc, char** argv)
{
    const std::string kind = argc == 3 ? argv[2] : "";
    auto engine = argc == 3 ? load(argv[1]) : nullptr;
    if (!engine || (kind != "sidechain" && kind != "synth")) {
        std::fprintf(stderr, "usage: %s <module.wasm> <sidechain|synth>\n", argv[0]);
        return 2;
    }
    kind == "synth" ? synth(*engine) : sidechain(*engine);
    return failures ? 1 : 0;
}
