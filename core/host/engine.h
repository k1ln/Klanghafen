// Runs one DSP module (see core/hafen_dsp.h). In the plugin: Wasmtime; in a WebCLAP: compiled
// in. In tests also native.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "hafen_dsp.h"

namespace hafen {

// Channels per bus, from plugin.json.
struct Layout {
    std::vector<int> inputs, outputs;
};

struct Transport {
    double tempo = 120, beats = 0, seconds = 0;
    bool playing = false;
    int numerator = 4, denominator = 4;
};

// Only prepare() may run off the audio thread. Every method answers false if the DSP trapped;
// the engine then stays unusable.
class Engine {
public:
    virtual ~Engine() = default;

    // Looks up the buffers. The caller sends all parameters afterwards.
    virtual bool prepare(float sampleRate, const Layout& layout) = 0;
    virtual bool setParam(int id, float value) = 0;

    // One pointer per channel, counted through all buses. A null input is silent, a null output
    // is not wanted. Processes frames offset .. offset + frames, at most HAFEN_MAX_FRAMES.
    bool process(const float* const* in, float* const* out, int offset, int frames);

    // The optional functions of the contract. A module without one ignores the call.
    virtual bool reset() { return true; }
    virtual bool noteOn(int, int, int, float) { return true; }         // note id, channel, key, velocity
    virtual bool noteOff(int, int, int, float) { return true; }
    virtual bool noteExpression(int, int, int, int, float) { return true; } // .., expression, value
    virtual bool midi(int, int, int) { return true; }                  // status, data1, data2
    virtual std::int64_t midiOut(int) { return -1; }
    virtual bool transport(const Transport&) { return true; }
    virtual bool setOffline(bool) { return true; }
    virtual int latency() { return 0; }
    virtual int tail() { return 0; }
    // HAFEN_DISPLAY_SLOTS floats for the window. False without them.
    virtual bool display(float*) { return false; }
    // Sound the window hands to the code, on the main thread before the engine plays. Capacity in
    // frames per channel; 0: the code takes none. `planar`: all of one channel, then the next.
    virtual int sampleCapacity() { return 0; }
    virtual bool loadSample(const float* /*planar*/, int /*channels*/, int /*frames*/, float /*rate*/) { return false; }

protected:
    // Flat channel numbers. nullptr if the module gave a bad address.
    virtual float* input(int channel) = 0;
    virtual float* output(int channel) = 0;
    virtual bool run(int frames) = 0;

    int inputs_ = 0, outputs_ = 0; // channels, set by prepare()
};

std::unique_ptr<Engine> makeSilentEngine();                          // engine.cpp: plays nothing
std::unique_ptr<Engine> makeNativeEngine();                          // engine_native.cpp
std::unique_ptr<Engine> makeWasmtimeEngine(const std::uint8_t* wasm, std::size_t size); // engine_wasmtime.cpp
std::unique_ptr<Engine> makeCompiledEngine();                        // engine_wasm2c.cpp

} // namespace hafen
