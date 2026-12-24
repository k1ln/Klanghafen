// The files of ui/: built into the plugin, or in development builds read from disk.
#pragma once
#include "editor.h"

namespace hafen::ui {

// "/" is index.html. "/stamp" changes when a file does, so a page knows when to reload.
std::optional<File> file(const std::string& path);

} // namespace hafen::ui
