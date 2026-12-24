// Runs one DSP module (see core/hafen_dsp.h). In the plugin: Wasmtime. In tests also native.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>

#include "hafen_dsp.h"

namespace hafen {

class Engine {
public:
    virtual ~Engine() = default;
    // Not for the audio thread. The caller sends all parameters afterwards.
    virtual bool prepare(float sampleRate) = 0;
    virtual bool setParam(int index, float value) = 0;
    // In place, any length. False if the DSP trapped; the engine then stays unusable.
    bool process(float* left, float* right, int frames);

protected:
    virtual float* buffer(int channel) = 0; // nullptr if the module gave a bad address
    virtual bool run(int frames) = 0;
};

std::unique_ptr<Engine> makeNativeEngine();                          // engine_native.cpp
std::unique_ptr<Engine> makeWasmtimeEngine(const std::uint8_t* wasm, std::size_t size); // engine_wasmtime.cpp

} // namespace hafen
