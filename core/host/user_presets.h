// The presets a user saves from the plugin window: one small text file each, in a folder per
// plugin. All formats of a plugin share them. A WebCLAP has no files, so it has none.
//   macOS    ~/Library/Audio/Presets/Klanghafen/<plugin id>/<name>.preset
//   Windows  %APPDATA%\Klanghafen\<plugin id>\
//   Linux    ~/.local/share/klanghafen/<plugin id>/
// HAFEN_PRESET_DIR replaces the folder above <plugin id>, for tests.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace hafen::userpresets {

using Values = std::vector<std::pair<std::uint32_t, float>>; // parameter id and value

// A name that is safe as a file name everywhere, and in JSON.
bool validName(const std::string& name);

bool available();
std::vector<std::string> list(const std::string& pluginId); // sorted
bool save(const std::string& pluginId, const std::string& name, const Values& values);
std::optional<Values> load(const std::string& pluginId, const std::string& name);
bool remove(const std::string& pluginId, const std::string& name);

} // namespace hafen::userpresets
