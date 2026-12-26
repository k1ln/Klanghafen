// Loads a built LV2 plugin the way a host does, plays audio and events into it and checks what
// comes out.   lv2_test <bundle folder> <file name> <gain|compressor|synth|probe>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

#include <lv2/atom/atom.h>
#include <lv2/atom/forge.h>
#include <lv2/atom/util.h>
#include <lv2/core/lv2.h>
#include <lv2/midi/midi.h>
#include <lv2/time/time.h>

#include "choc/platform/choc_DynamicLibrary.h"
#include "lv2_host.h"

namespace {

bool near(double a, double b, double tolerance) { return std::fabs(a - b) <= tolerance; }

struct Message {
    std::uint32_t frame;
    std::vector<std::uint8_t> midi; // empty: a song position, at this many beats and tempo
    double bar = 0, tempo = 0, speed = 0;
};

using Audio = std::map<std::string, std::vector<float>>; // by port symbol

struct Plugin {
    Urids urids;
    std::map<std::string, Port> ports;
    const LV2_Descriptor* descriptor;
    LV2_Handle handle = nullptr;
    std::map<std::string, float> controls; // ports by symbol; change a value, then run
    std::vector<std::uint64_t> eventsIn = std::vector<std::uint64_t>(2048), eventsOut = std::vector<std::uint64_t>(2048);
    std::vector<std::pair<std::uint32_t, std::vector<std::uint8_t>>> midiOut;

    Plugin(const LV2_Descriptor* d, const std::string& ttl)
        : ports(readPorts(ttl))
        , descriptor(d)
    {
        const LV2_Feature map { LV2_URID__map, &urids.map };
        const LV2_Feature* features[] { &map, nullptr };
        handle = d->instantiate(d, 48000, "", features);
        for (const auto& [symbol, port] : ports)
            if (symbol == "latency" || symbol == "freewheel" || (symbol[0] == 'p' && symbol.size() > 1))
                controls[symbol] = port.start;
        for (auto& [symbol, value] : controls)
            d->connect_port(handle, ports[symbol].index, &value);
        d->connect_port(handle, ports["events"].index, eventsIn.data());
        if (ports.count("events_out"))
            d->connect_port(handle, ports["events_out"].index, eventsOut.data());
        if (handle)
            d->activate(handle);
    }
    ~Plugin()
    {
        if (handle) {
            descriptor->deactivate(handle);
            descriptor->cleanup(handle);
        }
    }

    LV2_URID urid(const char* uri) { return urids.map.map(urids.map.handle, uri); }

    // `in` holds a value for each audio input that is connected. With `inPlace`, the main output
    // is written over the main input.
    Audio run(std::uint32_t frames, const std::map<std::string, float>& in, const std::vector<Message>& events = {},
              bool inPlace = false)
    {
        Audio inputs, outputs;
        for (const auto& [symbol, port] : ports) {
            if (symbol.rfind("in", 0) == 0) {
                const auto given = in.find(symbol);
                if (given != in.end())
                    inputs[symbol].assign(frames, given->second);
                descriptor->connect_port(handle, port.index, given != in.end() ? inputs[symbol].data() : nullptr);
            }
        }
        for (const auto& [symbol, port] : ports) {
            if (symbol.rfind("out", 0) != 0)
                continue;
            const auto same = "in" + symbol.substr(3);
            float* buffer;
            if (inPlace && inputs.count(same)) {
                buffer = inputs[same].data();
            } else {
                outputs[symbol].assign(frames, 99.0f);
                buffer = outputs[symbol].data();
            }
            descriptor->connect_port(handle, port.index, buffer);
        }

        LV2_Atom_Forge forge;
        lv2_atom_forge_init(&forge, &urids.map);
        lv2_atom_forge_set_buffer(&forge, reinterpret_cast<std::uint8_t*>(eventsIn.data()), eventsIn.size() * 8);
        LV2_Atom_Forge_Frame sequence;
        lv2_atom_forge_sequence_head(&forge, &sequence, 0);
        for (const auto& m : events) {
            lv2_atom_forge_frame_time(&forge, m.frame);
            if (!m.midi.empty()) {
                lv2_atom_forge_atom(&forge, static_cast<std::uint32_t>(m.midi.size()), urid(LV2_MIDI__MidiEvent));
                lv2_atom_forge_write(&forge, m.midi.data(), static_cast<std::uint32_t>(m.midi.size()));
                continue;
            }
            LV2_Atom_Forge_Frame object;
            lv2_atom_forge_object(&forge, &object, 0, urid(LV2_TIME__Position));
            const auto number = [&](const char* key, double value) {
                lv2_atom_forge_key(&forge, urid(key));
                lv2_atom_forge_float(&forge, static_cast<float>(value));
            };
            number(LV2_TIME__bar, m.bar);
            number(LV2_TIME__barBeat, 0);
            number(LV2_TIME__beatsPerBar, 4);
            number(LV2_TIME__beatUnit, 4);
            number(LV2_TIME__beatsPerMinute, m.tempo);
            number(LV2_TIME__speed, m.speed);
            lv2_atom_forge_pop(&forge, &object);
        }
        lv2_atom_forge_pop(&forge, &sequence);

        auto* out = reinterpret_cast<LV2_Atom_Sequence*>(eventsOut.data());
        out->atom = { static_cast<std::uint32_t>(eventsOut.size() * 8 - sizeof(LV2_Atom)), urid(LV2_ATOM__Chunk) };
        descriptor->run(handle, frames);
        midiOut.clear();
        if (ports.count("events_out"))
            LV2_ATOM_SEQUENCE_FOREACH (out, event) {
                const auto* bytes = reinterpret_cast<const std::uint8_t*>(&event->body + 1);
                midiOut.push_back({ static_cast<std::uint32_t>(event->time.frames), { bytes, bytes + event->body.size } });
            }
        if (inPlace)
            for (const auto& [symbol, samples] : inputs)
                if (!outputs.count("out" + symbol.substr(2)) && ports.count("out" + symbol.substr(2)))
                    outputs["out" + symbol.substr(2)] = samples;
        return outputs;
    }
};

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

void gain(Plugin& p)
{
    const std::map<std::string, float> in { { "in0_0", 0.5f }, { "in0_1", 0.5f } };
    check(p.run(256, in)["out0_0"][255] == 0.5f, "passes audio at 0 dB");
    p.controls["p0"] = -20;
    check(near(p.run(256, in)["out0_1"][255], 0.05, 1e-4), "-20 dB from its control port");
    check(near(p.run(256, in, {}, true)["out0_0"][255], 0.05, 1e-4), "also when input and output are one buffer");
}

void compressor(Plugin& p)
{
    const std::map<std::string, float> loud { { "in0_0", 0.25f }, { "in0_1", 0.25f }, { "in1_0", 1.0f }, { "in1_1", 1.0f } };
    const std::map<std::string, float> quiet { { "in0_0", 0.25f }, { "in0_1", 0.25f }, { "in1_0", 0.0f }, { "in1_1", 0.0f } };
    const std::map<std::string, float> unconnected { { "in0_0", 0.25f }, { "in0_1", 0.25f } };
    p.controls["p6"] = 1; // key on the sidechain
    check(near(p.run(48000, loud)["out0_0"].back(), 0.25 * std::pow(10.0, -13.5 / 20), 5e-4),
          "the sidechain turns the input down");
    check(near(p.run(48000, quiet)["out0_1"].back(), 0.25, 1e-3), "a silent sidechain leaves it alone");
    check(near(p.run(4800, unconnected)["out0_0"].back(), 0.25, 1e-3), "so does an unconnected one");
    check(p.controls["latency"] == 0, "no latency without lookahead");
    p.controls["p5"] = 1;
    p.run(512, quiet);
    check(p.controls["latency"] == 240, "with it, the latency port says 5 ms");
}

void synth(Plugin& p)
{
    p.controls["p0"] = 0;
    auto out = p.run(4800, {}, { { 100, { 0x90, 69, 127 } } });
    bool silent = true;
    for (int i = 0; i <= 100; ++i)
        silent = silent && out["out0_0"][static_cast<std::size_t>(i)] == 0;
    check(silent && out["out0_0"][101] != 0, "a note starts on its sample");
    check(near(risingCrossings(p.run(48000, {})["out0_0"]), 440, 2), "A4 sounds at 440 Hz");
    out = p.run(24000, {}, { { 0, { 0x80, 69, 0 } } });
    check(peak(out["out0_0"]) > 0 && peak(out["out0_0"], 12000) == 0, "it fades out after the note off");
}

void probe(Plugin& p)
{
    std::map<std::string, float> in;
    for (int c = 0; c < 6; ++c)
        in["in0_" + std::to_string(c)] = 0.1f * static_cast<float>(c + 1);
    auto out = p.run(64, in);
    bool through = true;
    for (int c = 0; c < 6; ++c)
        through = through && out["out0_" + std::to_string(c)][63] == in["in0_" + std::to_string(c)];
    check(through, "all six channels arrive in order");

    p.run(1024, in, { { 37, { 0x90, 60, 127 } }, { 700, { 0x80, 60, 0 } } });
    check(p.midiOut.size() == 2 && p.midiOut[0].first == 37 && p.midiOut[0].second == std::vector<std::uint8_t> { 0x90, 67, 127 }
              && p.midiOut[1].first == 700 && p.midiOut[1].second[0] == 0x80,
          "MIDI comes back out, on its sample");

    p.controls["p0"] = 1; // report what the DSP was told
    out = p.run(4800, in, { { 0, {}, 2, 90, 1 } });
    check(out["out0_0"][0] == 90 && out["out0_1"][0] == 8 && out["out0_3"][0] == 1, "sees tempo and position");
    out = p.run(64, in);
    check(near(out["out0_1"][0], 8 + 4800 / 48000.0 * 90 / 60, 1e-4), "which moves on while the song plays");
    out = p.run(64, in, { { 0, {}, 2, 90, 0 } });
    check(out["out0_3"][0] == 0, "and stops");
    check(out["out0_2"][0] == 0, "not offline");
    p.controls["freewheel"] = 1;
    check(p.run(64, in)["out0_2"][0] == 1, "is told about offline rendering");
}

} // namespace

// An exported copy of a gain whose knob was left at half: its description has to say so, and the
// sound follows it.
void half(Plugin& p)
{
    const std::map<std::string, float> in { { "in0_0", 0.5f }, { "in0_1", 0.5f } };
    check(near(p.run(256, in)["out0_0"][255], 0.25, 1e-4), "starts with the knob where it was left");
}

int main(int argc, char** argv)
{
    if (argc != 4)
        return std::printf("usage: lv2_test <bundle folder> <file name> <scenario>\n"), 2;
    const std::string bundle = argv[1], file = argv[2], scenario = argv[3];
    const std::string listing = readFile(bundle + "/manifest.ttl");
    std::smatch binary;
    check(std::regex_search(listing, binary, std::regex("lv2:binary <([^>]+)>")), "the bundle names its binary");
    choc::file::DynamicLibrary library(bundle + "/" + binary[1].str());
    const auto entry = reinterpret_cast<LV2_Descriptor_Function>(library.findFunction("lv2_descriptor"));
    const LV2_Descriptor* descriptor = entry ? entry(0) : nullptr;
    check(descriptor && listing.find(std::string("<") + descriptor->URI + ">") != std::string::npos,
          "the binary has the plugin the bundle lists");
    if (!descriptor)
        return 1;

    Plugin p(descriptor, bundle + "/" + file + ".ttl");
    check(p.handle != nullptr, "starts");
    if (p.handle) {
        if (scenario == "gain") gain(p);
        if (scenario == "half") half(p);
        if (scenario == "compressor") compressor(p);
        if (scenario == "synth") synth(p);
        if (scenario == "probe") probe(p);
    }
    return failures;
}
