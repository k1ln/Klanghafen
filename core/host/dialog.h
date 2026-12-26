// The system's "save as" dialog, for a page that saves a file.
#pragma once
#include <atomic>
#include <filesystem>
#include <memory>
#include <string>

namespace hafen::dialog {

// What the user chose. `path` is written before `done` is set, and is empty if they cancelled.
struct Choice {
    std::atomic<bool> done { false };
    std::filesystem::path path;
};

// Asks where to save, starting in `folder` with `name`, and returns at once. For the main thread.
// Where there is no dialog (a test, or a Linux without zenity or kdialog) the choice is made at
// once: folder / name.
std::shared_ptr<Choice> save(const std::string& title, const std::filesystem::path& folder, const std::string& name);

} // namespace hafen::dialog
