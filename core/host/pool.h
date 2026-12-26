// Plugins with "pool" in plugin.json: the host sees that many parameters from 0 to 1, and the audio
// code can be replaced while the plugin runs. The code comes with a description of its parameters,
// which says what the pool's slot i means: parameter id i of the module, with a name and a range.
// The project keeps the code, the description, the values and one text of the app's own.
//
// A description is one line per parameter, the fields separated by tabs:
//   id  min  max  default  stepped(0|1)  name  unit  label|label|..
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <clap/clap.h>

#include "engine.h"

namespace hafen {

struct Plugin;

namespace pool {

struct Slot {
    bool used = false, stepped = false;
    double min = 0, max = 1, def = 0; // as the module sees them
    std::string name, unit;
    std::vector<std::string> labels;
};
using Slots = std::vector<Slot>;

// What the audio thread needs of a slot.
struct Range {
    bool used = false, stepped = false;
    double min = 0, max = 1;
};

// The host's 0..1 and the module's value.
double real(const Range& range, double host);
double host(const Range& range, double real);

// A new module with its parameters, on the way to the audio thread; afterwards the old ones.
struct Swap {
    std::unique_ptr<Engine> engine;
    std::vector<Range> ranges;
};

struct Sample {
    int channels = 0, frames = 0;
    float rate = 0;
    std::vector<float> data; // planar
    std::string name;        // the file it came from, for the page to show
};

struct State {
    ~State() { delete next.load(); delete old.load(); }

    // Main thread.
    Slots slots;
    std::vector<std::uint8_t> wasm; // loaded code; empty: the module built into the plugin
    std::string description, document;
    unsigned version = 0; // counts loads, so the window can tell
    bool active = false;
    // Sound the window loaded, kept in the project like the code.
    Sample sample;
    Sample coming;        // the next one, while it arrives
    std::string incoming; // bytes of the next one, as they arrive

    // Audio thread.
    std::vector<Range> ranges;

    std::atomic<Swap*> next { nullptr }, old { nullptr };
};

// --- main thread
// The built-in module's slots, and their defaults into the parameters.
void init(Plugin& plugin);
// The engine for the loaded code, prepared. nullptr if it cannot be run.
std::unique_ptr<Engine> build(Plugin& plugin, float sampleRate);
void activated(Plugin& plugin);
void deactivated(Plugin& plugin);
void collect(Plugin& plugin); // frees what the audio thread put aside

// What the window asks: "sample-begin", "sample-data", "sample-end", "load", "document", "document-set", "params", "state", and a change of
// the parameter `id` to `value` (in the module's range), which returns false for other ops.
bool fromPage(Plugin& plugin, const std::string& op, int id, double value, const std::string& text,
              std::string& answer);

bool text(const Plugin& plugin, std::size_t slot, double value, char* out, std::uint32_t size);
bool fromText(const Plugin& plugin, std::size_t slot, const char* text, double* value);

// After the parameters in the plugin's state.
bool save(const Plugin& plugin, const clap_ostream_t* stream);
bool load(Plugin& plugin, const clap_istream_t* stream, const std::vector<std::pair<std::uint32_t, float>>& values);

#ifdef HAFEN_APP
// A state from before the plugin used this framework (app.h). `head` was already read.
bool import(Plugin& plugin, const clap_istream_t* stream, const std::string& head);
#endif

// --- audio thread: takes a new module over, if there is one
bool take(Plugin& plugin);

} // namespace pool
} // namespace hafen
