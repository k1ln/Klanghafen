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
            view.navigate({});
        };
        view_ = std::make_unique<choc::ui::WebView>(options);
    }

    bool loaded() const { return view_->loadedOK(); }

#if CHOC_APPLE
    ~Native() override { choc::objc::call<void>(handle(), "removeFromSuperview"); }

    bool setParent(void* window, int width, int height) override
    {
        const choc::objc::CGRect frame { { 0, 0 }, { static_cast<choc::objc::CGFloat>(width), static_cast<choc::objc::CGFloat>(height) } };
        choc::objc::call<void>(handle(), "setFrame:", frame);
        choc::objc::call<void>(static_cast<id>(window), "addSubview:", handle());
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
