// Presets. Factory presets come from plugin.json and are offered the CLAP way (preset discovery
// and preset load), which clap-wrapper turns into the preset menu of VST3 and Audio Unit hosts.
// The plugin window shows them too, next to the user's own (user_presets.h).
#pragma once
#include <string>

#include <clap/clap.h>

#include "params.h"

namespace hafen::presets {

bool any(); // does plugin.json have presets?

// For clap_entry.get_factory: the preset discovery factory, or nullptr.
const void* factory(const char* factoryId);

extern const clap_plugin_preset_load_t loadExtension;

// What the page asks for: "presets", "preset-load", "preset-save" or "preset-delete". `user` says
// which list `name` is in. `json` is {"factory":[..],"user":[..],"canSave":bool,"ok":bool}.
struct Answer {
    std::string json;
    bool loaded = false; // a preset was put into `params`
    int factory = -1;    // its number, if it was a factory preset
};
Answer page(Params& params, const std::string& op, bool user, const std::string& name);

// The same for the CLAP plugin, which also tells the host. Returns the JSON.
std::string fromPage(const clap_plugin_t* plugin, const std::string& op, bool user, const std::string& name);

} // namespace hafen::presets
