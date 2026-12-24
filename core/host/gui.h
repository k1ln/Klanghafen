// The CLAP gui extension: an Editor inside the host's window.
#pragma once
#include <memory>

#include <clap/clap.h>

#include "editor.h"

namespace hafen {

struct Gui {
    std::unique_ptr<ui::Editor> editor;
    double scale = 1.0;
};

extern const clap_plugin_gui_t guiExtension;

// Provided by the plugin.
Gui& guiOf(const clap_plugin_t* plugin);
ui::Callbacks uiCallbacks(const clap_plugin_t* plugin);

} // namespace hafen
