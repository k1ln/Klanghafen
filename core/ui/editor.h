// The plugin window: the system's own WebView, showing the files in ui/.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace hafen::ui {

struct File {
    std::string data;
    std::string type; // MIME type
};

struct Callbacks {
    // window.hafenCall(op, index, value, text) in the page. Returns a JSON object.
    std::function<std::string(const std::string& op, int index, double value, const std::string& text)> call;
    // A file of the UI. The path starts with '/'.
    std::function<std::optional<File>(const std::string& path)> file;
};

// All calls are made on the host's main thread.
class Editor {
public:
    // nullptr if there is no WebView.
    static std::unique_ptr<Editor> create(Callbacks callbacks);
    virtual ~Editor() = default;

    // The host's window: NSView* on macOS, HWND on Windows, an X11 window id on Linux.
    virtual bool setParent(void* window, int width, int height) = 0;
    virtual void setVisible(bool visible) = 0;
    // Takes the view out of the host's window but keeps the page running; setParent shows it
    // again. False where that cannot be done.
    virtual bool detach() { return false; }
    // A new size from the host, after setParent.
    virtual void resize(int /*width*/, int /*height*/) {}

    // After setParent: the editor's own view, the same kind of handle. 0 if there is none.
    virtual std::uintptr_t window() = 0;
};

} // namespace hafen::ui
