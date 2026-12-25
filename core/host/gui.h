// The CLAP gui extension: an Editor inside the host's window.
#pragma once
#include <memory>

#include <clap/clap.h>

#include "editor.h"

namespace hafen {

struct Gui {
    std::unique_ptr<ui::Editor> editor;
    double scale = 1.0;
    bool keep = false;    // the page asked to go on running without a window
    bool closed = false;  // the editor is one that was kept
    std::uint32_t width = 0, height = 0; // chosen by the user, if the plugin is resizable
};

extern const clap_plugin_gui_t guiExtension;

// Provided by the plugin.
Gui& guiOf(const clap_plugin_t* plugin);
ui::Callbacks uiCallbacks(const clap_plugin_t* plugin);

} // namespace hafen
