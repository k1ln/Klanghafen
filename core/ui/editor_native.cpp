// Editor on the system WebView, through CHOC: WKWebView (macOS), WebView2 (Windows), WebKitGTK
// (Linux, where this runs in the helper process of editor_linux.cpp).
#include "editor.h"

#include "choc/gui/choc_WebView.h"

#include <random>
#include <string>

#if CHOC_LINUX
#include <gtk/gtkx.h>
#endif

namespace hafen::ui {
namespace {

#if CHOC_APPLE
// A released key as the page's KeyboardEvent names it: its code (of the key's place on a US
// keyboard, by macOS's key number) and its letter. Empty for keys that are not for typing.
std::string releasedInPage(unsigned short number, const std::string& typed)
{
    static constexpr struct { unsigned short number; const char* code; char key; } keys[] = {
        { 0, "KeyA", 'a' }, { 1, "KeyS", 's' }, { 2, "KeyD", 'd' }, { 3, "KeyF", 'f' }, { 4, "KeyH", 'h' },
        { 5, "KeyG", 'g' }, { 6, "KeyZ", 'z' }, { 7, "KeyX", 'x' }, { 8, "KeyC", 'c' }, { 9, "KeyV", 'v' },
        { 11, "KeyB", 'b' }, { 12, "KeyQ", 'q' }, { 13, "KeyW", 'w' }, { 14, "KeyE", 'e' }, { 15, "KeyR", 'r' },
        { 16, "KeyY", 'y' }, { 17, "KeyT", 't' }, { 18, "Digit1", '1' }, { 19, "Digit2", '2' }, { 20, "Digit3", '3' },
        { 21, "Digit4", '4' }, { 22, "Digit6", '6' }, { 23, "Digit5", '5' }, { 24, "Equal", '=' },
        { 25, "Digit9", '9' }, { 26, "Digit7", '7' }, { 27, "Minus", '-' }, { 28, "Digit8", '8' },
        { 29, "Digit0", '0' }, { 30, "BracketRight", ']' }, { 31, "KeyO", 'o' }, { 32, "KeyU", 'u' },
        { 33, "BracketLeft", '[' }, { 34, "KeyI", 'i' }, { 35, "KeyP", 'p' }, { 37, "KeyL", 'l' },
        { 38, "KeyJ", 'j' }, { 39, "Quote", '\'' }, { 40, "KeyK", 'k' }, { 41, "Semicolon", ';' },
        { 42, "Backslash", '\\' }, { 43, "Comma", ',' }, { 44, "Slash", '/' }, { 45, "KeyN", 'n' },
        { 46, "KeyM", 'm' }, { 47, "Period", '.' }, { 49, "Space", ' ' }, { 50, "Backquote", '`' },
    };
    for (const auto& k : keys)
        if (k.number == number) {
            // What this keyboard's layout types there, if that is a plain character.
            const char key = typed.size() == 1 && typed[0] >= ' ' && typed[0] < 127 ? typed[0] : k.key;
            const std::string escaped = key == '"' || key == '\\' ? std::string { '\\', key } : std::string { key };
            // The page hears it, and is told to its frames: a sandboxed one can only be sent a message.
            return "(function(key, code) {"
                   "(document.activeElement || document).dispatchEvent("
                   "new KeyboardEvent('keyup', { key, code, bubbles: true, cancelable: true }));"
                   "for (const frame of document.querySelectorAll('iframe'))"
                   " frame.contentWindow?.postMessage({ hafen: 'keyup', key, code }, '*');"
                   "})(\"" + escaped + "\", \"" + k.code + "\");";
        }
    return {};
}
#endif

// A frame inside the page can post to the native side too, past the sandbox it is in (on macOS
// every frame has the message handler). So each call carries a secret only the page itself gets.
std::string secret()
{
    std::random_device random;
    std::string out;
    for (int i = 0; i < 32; ++i)
        out += "0123456789abcdef"[random() & 15];
    return out;
}

// Frames inside the page get no WebRTC. A sandboxed frame with a content policy could otherwise
// still send what it likes over it, past the policy.
void noWebRtcInFrames(choc::ui::WebView& view)
{
    static constexpr const char* script = "if (window !== window.top) { delete window.RTCPeerConnection; "
                                          "delete window.webkitRTCPeerConnection; }";
#if CHOC_APPLE // CHOC's own init scripts are for the top frame only here and on Linux
    using choc::objc::call;
    const id web = static_cast<id>(view.getViewHandle());
    const id controller = call<id>(call<id>(web, "configuration"), "userContentController");
    const id added = call<id>(choc::objc::callClass<id>("WKUserScript", "alloc"),
        "initWithSource:injectionTime:forMainFrameOnly:", choc::objc::getNSString(script),
        static_cast<long>(0) /* at document start */, static_cast<BOOL>(0));
    call<void>(controller, "addUserScript:", added);
    call<void>(added, "release");
#elif CHOC_LINUX
    WebKitUserScript* added = webkit_user_script_new(script, WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
        WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, nullptr, nullptr);
    webkit_user_content_manager_add_script(
        webkit_web_view_get_user_content_manager(WEBKIT_WEB_VIEW(view.getViewHandle())), added);
    webkit_user_script_unref(added);
#else
    view.addInitScript(script);
#endif
}

class Native final : public Editor {
public:
    explicit Native(Callbacks callbacks)
    {
        choc::ui::WebView::Options options;
        options.fetchResource = [file = callbacks.file](const std::string& path)
            -> std::optional<choc::ui::WebView::Options::Resource> {
            if (auto found = file(path))
                return choc::ui::WebView::Options::Resource(found->data, found->type);
            return {};
        };
        // Windows creates the WebView later, when the message loop runs, and drops bindings made
        // before that. So bind once it is ready, and load the page again with the binding in place.
        options.webviewIsReady = [call = callbacks.call, key = secret()](choc::ui::WebView& view) {
            view.bind("hafenCall", [call, key](const choc::value::ValueView& args) {
                if (args.size() == 0 || args[0].toString() != key)
                    return choc::json::parse("{}");
                const auto op = args.size() > 1 ? args[1].toString() : std::string();
                const int index = args.size() > 2 ? args[2].getWithDefault<int>(0) : 0;
                const double value = args.size() > 3 ? args[3].getWithDefault<double>(0.0) : 0.0;
                const auto text = args.size() > 4 ? args[4].toString() : std::string();
                return choc::json::parse(call(op, index, value, text));
            });
            // WebView2 runs these scripts in frames too, so the secret is for the top one only.
            view.addInitScript("if (window === window.top) { const send = window.hafenCall; "
                               "window.hafenCall = (...args) => send('" + key + "', ...args); }");
            noWebRtcInFrames(view);
            view.navigate({});
        };
        view_ = std::make_unique<choc::ui::WebView>(options);
    }

    bool loaded() const { return view_->loadedOK(); }

#if CHOC_APPLE
    ~Native() override
    {
        if (keys_) {
            choc::objc::callClass<void>("NSEvent", "removeMonitor:", keys_);
            choc::objc::call<void>(keys_, "release");
        }
        choc::objc::call<void>(handle(), "removeFromSuperview");
    }

    bool setParent(void* window, int width, int height) override
    {
        const choc::objc::CGRect frame { { 0, 0 }, { static_cast<choc::objc::CGFloat>(width), static_cast<choc::objc::CGFloat>(height) } };
        choc::objc::call<void>(handle(), "setFrame:", frame);
        choc::objc::call<void>(static_cast<id>(window), "addSubview:", handle());
        watchKeys();
        return true;
    }

    void setVisible(bool visible) override
    {
        choc::objc::call<void>(handle(), "setHidden:", static_cast<BOOL>(!visible));
    }

    std::uintptr_t window() override { return reinterpret_cast<std::uintptr_t>(handle()); }

    void resize(int width, int height) override
    {
        const choc::objc::CGRect frame { { 0, 0 }, { static_cast<choc::objc::CGFloat>(width), static_cast<choc::objc::CGFloat>(height) } };
        choc::objc::call<void>(handle(), "setFrame:", frame);
    }

    bool detach() override
    {
        choc::objc::call<void>(handle(), "removeFromSuperview");
        return true;
    }

private:
    id handle() const { return static_cast<id>(view_->getViewHandle()); }

    // A WebView passes the keys it does not use on to the host's window when they go down, but keeps
    // their release. A host that plays notes from the keyboard (FL Studio) then never ends them.
    void watchKeys()
    {
        if (keys_)
            return;
        id (^released)(id) = ^id(id event) {
            keyUp(event);
            return event;
        };
        constexpr unsigned long long keyUps = 1ull << 11; // NSEventMaskKeyUp
        keys_ = choc::objc::callClass<id>("NSEvent", "addLocalMonitorForEventsMatchingMask:handler:", keyUps, released);
        if (keys_)
            choc::objc::call<id>(keys_, "retain");
    }

    void keyUp(id event)
    {
        using choc::objc::call;
        const id window = call<id>(handle(), "window");
        if (!window || call<id>(event, "window") != window)
            return;
        const id focused = call<id>(window, "firstResponder");
        if (!focused || !call<BOOL>(focused, "isKindOfClass:", choc::objc::callClass<id>("NSView", "class"))
            || !call<BOOL>(focused, "isDescendantOf:", handle()))
            return; // the key was not the page's
        call<void>(window, "keyUp:", event);
        const auto script = releasedInPage(call<unsigned short>(event, "keyCode"),
            choc::objc::getString(call<id>(event, "charactersIgnoringModifiers")));
        if (!script.empty())
            view_->evaluateJavascript(script);
    }

    id keys_ = nullptr;
#elif CHOC_WINDOWS
    bool setParent(void* window, int width, int height) override
    {
        const HWND child = handle();
        SetWindowLongPtrW(child, GWL_STYLE, WS_CHILD);
        if (!SetParent(child, static_cast<HWND>(window)))
            return false;
        SetWindowPos(child, nullptr, 0, 0, width, height, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        ShowWindow(child, SW_SHOW);
        return true;
    }

    void setVisible(bool visible) override { ShowWindow(handle(), visible ? SW_SHOW : SW_HIDE); }

    std::uintptr_t window() override { return reinterpret_cast<std::uintptr_t>(handle()); }

    void resize(int width, int height) override
    {
        SetWindowPos(handle(), nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    bool detach() override
    {
        ShowWindow(handle(), SW_HIDE);
        return SetParent(handle(), HWND_MESSAGE) != nullptr;
    }

private:
    HWND handle() const { return static_cast<HWND>(view_->getViewHandle()); }
#else
    ~Native() override
    {
        view_.reset();
        if (plug_)
            gtk_widget_destroy(plug_);
    }

    bool setParent(void* window, int width, int height) override
    {
        plug_ = gtk_plug_new(static_cast<::Window>(reinterpret_cast<std::uintptr_t>(window)));
        gtk_window_set_default_size(GTK_WINDOW(plug_), width, height);
        gtk_container_add(GTK_CONTAINER(plug_), GTK_WIDGET(view_->getViewHandle()));
        gtk_widget_show_all(plug_);
        return true;
    }

    void setVisible(bool visible) override
    {
        if (plug_)
            gtk_widget_set_visible(plug_, visible);
    }

    std::uintptr_t window() override { return plug_ ? gtk_plug_get_id(GTK_PLUG(plug_)) : 0; }

private:
    GtkWidget* plug_ = nullptr;
#endif

    std::unique_ptr<choc::ui::WebView> view_;
};

} // namespace

std::unique_ptr<Editor> Editor::create(Callbacks callbacks)
{
    auto editor = std::make_unique<Native>(std::move(callbacks));
    if (!editor->loaded())
        return nullptr;
    return editor;
}

} // namespace hafen::ui
