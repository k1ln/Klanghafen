// Opens the real WebView inside a window and checks that page and plugin talk, both ways.
#include <atomic>
#include <cmath>
#include <cstdio>

#include "choc/gui/choc_MessageLoop.h" // first: on Linux it brings in GTK, which the window header needs
#include "choc/gui/choc_DesktopWindow.h"
#if CHOC_LINUX
#include <gtk/gtkx.h>
#endif

#include "editor.h"
#include "files.h"

namespace {

const char* const testPage = R"(<!DOCTYPE html><meta charset="utf-8"><script src="hafen.js"></script><script>
  hafen.onChange((id, value) => {
    if (id === 7 && value === -20) { hafen.begin(7); hafen.set(7, -21.5); hafen.end(7); hafen.savePreset('Wärm  2'); }
  });
</script>)";

// One parameter, with an id that is not its position in the list.
const char* const testInfo
    = R"({"name":"Test","params":[{"id":7,"name":"Gain","min":-60,"max":12,"default":0,"unit":"dB"}]})";

void* parentOf(choc::ui::DesktopWindow& window)
{
#if CHOC_APPLE
    return choc::objc::call<id>(static_cast<id>(window.getWindowHandle()), "contentView");
#elif CHOC_WINDOWS
    return window.getWindowHandle();
#else
    auto* widget = GTK_WIDGET(window.getWindowHandle());
    gtk_widget_show_all(widget);
    return reinterpret_cast<void*>(gdk_x11_window_get_xid(gtk_widget_get_window(widget)));
#endif
}

// Opens a page and runs the message loop until `done` or 60 seconds.
bool run(const char* what, hafen::ui::Callbacks callbacks, const std::atomic<bool>& done)
{
    choc::ui::DesktopWindow window({ 100, 100, 420, 240 });
    window.setWindowTitle("hafen ui test");
    window.setVisible(true);
    auto editor = hafen::ui::Editor::create(std::move(callbacks));
    bool ok = editor && editor->setParent(parentOf(window), 420, 240);
    if (ok) {
        int ticks = 0;
        choc::messageloop::Timer timer(50, [&] {
            if (done || ++ticks > 1200)
                choc::messageloop::stop();
            return true;
        });
        choc::messageloop::run();
        ok = done;
    }
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    std::fflush(stdout);
    return ok;
}

#if CHOC_APPLE
// A host that plays notes from the keyboard, like FL Studio: it handles keys in its own window.
int hostReleases = 0;

// A key is released while the page has the keyboard: the host's window, the page and a sandboxed
// frame in the page all have to hear of it.
bool keyReleases()
{
    using choc::objc::call;
    using choc::objc::callClass;
    static const char* const page = R"(<!DOCTYPE html><meta charset="utf-8"><script src="hafen.js"></script>
<iframe sandbox="allow-scripts" srcdoc="<script>addEventListener('message', e => parent.postMessage(e.data, '*'));
parent.postMessage('ready', '*')</script>"></iframe><script>
  let inPage = false, inFrame = false;
  const tell = () => { if (inPage && inFrame) hafen.savePreset('released'); };
  addEventListener('keyup', e => { if (e.key === 'a' && e.code === 'KeyA') { inPage = true; tell(); } });
  addEventListener('message', e => {
    if (e.data === 'ready') hafen.savePreset('ready');
    else if (e.data.hafen === 'keyup' && e.data.code === 'KeyA') { inFrame = true; tell(); }
  });
</script>)";

    bool ready = false, heard = false, sent = false, ok = false;
    hafen::ui::Callbacks callbacks;
    callbacks.file = [](const std::string& path) -> std::optional<hafen::ui::File> {
        if (path == "/" || path == "/index.html")
            return hafen::ui::File { page, "text/html" };
        return hafen::ui::file(path);
    };
    callbacks.call = [&](const std::string& op, int, double, const std::string& text) {
        if (op == "params")
            return std::string(testInfo);
        if (op == "preset-save") {
            ready = ready || text == "ready";
            heard = heard || text == "released";
        }
        return std::string("{\"values\":[0]}");
    };

    choc::ui::DesktopWindow window({ 100, 100, 420, 240 });
    window.setVisible(true);
    const id host = static_cast<id>(window.getWindowHandle());
    const Class counting = objc_allocateClassPair(object_getClass(host), "HafenTestHostWindow", 0);
    class_addMethod(counting, sel_registerName("keyUp:"),
        reinterpret_cast<IMP>(+[](id, SEL, id) { ++hostReleases; }), "v@:@");
    objc_registerClassPair(counting);
    object_setClass(host, counting);

    auto editor = hafen::ui::Editor::create(std::move(callbacks));
    if (editor && editor->setParent(parentOf(window), 420, 240)) {
        int ticks = 0;
        choc::messageloop::Timer timer(50, [&] {
            if (ready && !sent) {
                sent = true;
                call<BOOL>(host, "makeFirstResponder:", reinterpret_cast<id>(editor->window()));
                const id event = callClass<id>("NSEvent",
                    "keyEventWithType:location:modifierFlags:timestamp:windowNumber:context:characters:"
                    "charactersIgnoringModifiers:isARepeat:keyCode:",
                    static_cast<unsigned long>(11), choc::objc::CGPoint { 0, 0 }, static_cast<unsigned long>(0), 0.0,
                    call<long>(host, "windowNumber"), static_cast<id>(nullptr), choc::objc::getNSString("a"),
                    choc::objc::getNSString("a"), static_cast<BOOL>(false), static_cast<unsigned short>(0));
                call<void>(callClass<id>("NSApplication", "sharedApplication"), "postEvent:atStart:", event,
                    static_cast<BOOL>(false));
            }
            ok = heard && hostReleases > 0;
            if (ok || ++ticks > 400)
                choc::messageloop::stop();
            return true;
        });
        choc::messageloop::run();
    }
    std::printf("%s a released key reaches the host, the page and its frames (host %d, page and frame %d)\n",
        ok ? "ok  " : "FAIL", hostReleases, static_cast<int>(heard));
    std::fflush(stdout);
    return ok;
}
#endif

} // namespace

int main()
{
    choc::messageloop::initialise();

    // A test page with the real hafen.js: it gets -20 and answers -21.5 as one gesture.
    std::atomic<bool> done { false };
    std::atomic<int> steps { 0 };
    hafen::ui::Callbacks test;
    test.file = [](const std::string& path) -> std::optional<hafen::ui::File> {
        if (path == "/" || path == "/index.html")
            return hafen::ui::File { testPage, "text/html" };
        return hafen::ui::file(path);
    };
    std::atomic<bool> named { false }; // text arrives as it was sent
    test.call = [&](const std::string& op, int id, double value, const std::string& text) {
        if (op == "params")
            return std::string(testInfo);
        if (op == "preset-save")
            named = text == "W\xc3\xa4rm  2";
        if (id == 7 && op == "begin" && steps == 0) steps = 1;
        if (id == 7 && op == "set" && value == -21.5 && steps == 1) steps = 2;
        if (id == 7 && op == "end" && steps == 2) steps = 3;
        if (steps == 3 && named) done = true;
        return std::string("{\"values\":[-20.0]}");
    };
    int failures = !run("page and plugin talk both ways", std::move(test), done);

    // The plugin's own page: it loads and asks for the values again and again.
    std::atomic<bool> polled { false };
    std::atomic<int> polls { 0 };
    hafen::ui::Callbacks real;
    real.file = hafen::ui::file;
    real.call = [&](const std::string& op, int, double, const std::string&) {
        if (op == "params")
            return std::string(testInfo);
        if (op.rfind("preset", 0) == 0)
            return std::string(R"({"factory":["One"],"user":[],"canSave":true,"ok":true})");
        if (op == "state" && ++polls >= 5)
            polled = true;
        return std::string("{\"values\":[-6.0]}");
    };
    failures += !run("ui/index.html loads and connects", std::move(real), polled);
#if CHOC_APPLE
    failures += !keyReleases();
#endif
    return failures;
}
