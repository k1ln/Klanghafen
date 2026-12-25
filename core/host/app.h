// What a plugin can add to the framework in C++: the files of "native" in plugin.json. It defines
// both functions. Both are called on the main thread.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "engine.h"

namespace hafen::app {

// An engine for code with another interface than hafen_dsp.h, or nullptr if this is not it.
std::unique_ptr<Engine> makeEngine(const std::uint8_t* wasm, std::size_t size);

// What a state says, in the terms of a plugin with a pool (core/host/pool.h).
struct Imported {
    std::vector<std::uint8_t> wasm;                     // empty: no code
    std::string description;                            // its parameters
    std::string document;                               // the app's text
    std::vector<std::pair<int, double>> values;         // slot and its value, as the code takes it
};

// A state this framework did not write, such as what the plugin saved before it used it.
bool importState(const std::string& state, Imported& out);

} // namespace hafen::app
