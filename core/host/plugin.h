// The CLAP plugin around one DSP module. What it looks like comes from plugin.json, through the
// generated plugin_manifest.h.
//   clap_plugin.cpp  lifecycle, parameters, state and the factory
//   process.cpp      events and audio
//   ports.cpp        audio buses, surround layouts, note ports
//   gui.cpp          the window
#pragma once
#include <array>
#include <atomic>
#include <memory>
#include <vector>

#include <clap/clap.h>

#include "engine.h"
#include "gui.h"
#include "page.h"
#include "params.h"
#include "pool.h"
#ifdef HAFEN_DEV_WASM
#include "reload.h"
#endif

namespace hafen {

template <class Buses>
constexpr int channelsOf(const Buses& buses)
{
    int n = 0;
    for (std::size_t i = 0; i < buses.size(); ++i)
        n += buses[i].channels;
    return n;
}
constexpr int inChannels = channelsOf(manifest::inputs), outChannels = channelsOf(manifest::outputs);

struct Plugin {
    clap_plugin_t clap {};
    const clap_host_t* host = nullptr;
    std::unique_ptr<Engine> engine;
#ifdef HAFEN_DEV_WASM
    std::unique_ptr<Reloader> reloader; // development builds: replaces the engine
#endif
    Params params;
    Page page; // notes played in the window, levels shown there
    pool::State loaded; // plugins with a pool: the code that can be replaced
    std::vector<float> starts; // an exported product: its parameters as it was made
    Gui gui;

    std::atomic<bool> offline { false };
    std::atomic<std::uint32_t> latency { 0 }, tail { 0 };

    // Audio thread.
    double sampleRate = 48000;
    std::array<float, Params::count> sent {}; // what the engine has
    bool sentOffline = false;
    bool failed = false;
    bool restartAsked = false;
    bool mainBusOnly = false; // AAX hands us nothing but the main input and output
};

inline Plugin& self(const clap_plugin_t* p) { return *static_cast<Plugin*>(p->plugin_data); }

Layout layout();

// clap_plugin.cpp: the module built into the plugin, and one handed over at run time. Neither is
// prepared yet. nullptr if it cannot be run.
std::unique_ptr<Engine> makeBuiltinEngine();
std::unique_ptr<Engine> makeLoadedEngine(const std::uint8_t* wasm, std::size_t size);

// process.cpp
clap_process_status process(const clap_plugin_t* plugin, const clap_process_t* data);
// Sends the engine every parameter that differs from what it has.
void sendParams(Plugin& plugin);

// ports.cpp
extern const clap_plugin_audio_ports_t audioPorts;
extern const clap_plugin_note_ports_t notePorts;
extern const clap_plugin_surround_t surround;
bool hasSurround();

} // namespace hafen
