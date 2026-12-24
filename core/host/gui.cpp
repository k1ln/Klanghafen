#include "gui.h"

#include <cstring>

#include "plugin.h"

namespace hafen {
namespace {

constexpr int width = manifest::windowWidth, height = manifest::windowHeight;

#if defined(_WIN32)
const char* const windowApi = CLAP_WINDOW_API_WIN32;
#elif defined(__APPLE__)
const char* const windowApi = CLAP_WINDOW_API_COCOA;
#else
const char* const windowApi = CLAP_WINDOW_API_X11;
#endif

bool isApiSupported(const clap_plugin_t*, const char* api, bool floating)
{
    return !floating && !std::strcmp(api, windowApi);
}
bool preferredApi(const clap_plugin_t*, const char** api, bool* floating)
{
    *api = windowApi;
    *floating = false;
    return true;
}
bool create(const clap_plugin_t* p, const char* api, bool floating)
{
    if (!isApiSupported(p, api, floating))
        return false;
    guiOf(p).editor = ui::Editor::create(uiCallbacks(p));
    return guiOf(p).editor != nullptr;
}
void destroy(const clap_plugin_t* p)
{
    self(p).page.releaseAll();
    guiOf(p).editor.reset();
}

// macOS sizes are in points and the system scales; elsewhere they are pixels.
bool setScale(const clap_plugin_t* p, double scale)
{
#if defined(__APPLE__)
    (void) p, (void) scale;
    return false;
#else
    guiOf(p).scale = scale;
    return true;
#endif
}
bool size(const clap_plugin_t* p, uint32_t* w, uint32_t* h)
{
    *w = static_cast<uint32_t>(width * guiOf(p).scale);
    *h = static_cast<uint32_t>(height * guiOf(p).scale);
    return true;
}

// A fixed size for now.
bool canResize(const clap_plugin_t*) { return false; }
bool resizeHints(const clap_plugin_t*, clap_gui_resize_hints_t*) { return false; }
bool adjustSize(const clap_plugin_t* p, uint32_t* w, uint32_t* h) { return size(p, w, h); }
bool setSize(const clap_plugin_t* p, uint32_t w, uint32_t h)
{
    uint32_t ownW = 0, ownH = 0;
    size(p, &ownW, &ownH);
    return w == ownW && h == ownH;
}

bool setParent(const clap_plugin_t* p, const clap_window_t* window)
{
    Gui& gui = guiOf(p);
    if (!gui.editor || std::strcmp(window->api, windowApi))
        return false;
    uint32_t w = 0, h = 0;
    size(p, &w, &h);
#if defined(_WIN32)
    void* parent = window->win32;
#elif defined(__APPLE__)
    void* parent = window->cocoa;
#else
    void* parent = reinterpret_cast<void*>(window->x11);
#endif
    return gui.editor->setParent(parent, static_cast<int>(w), static_cast<int>(h));
}
bool setTransient(const clap_plugin_t*, const clap_window_t*) { return false; }
void suggestTitle(const clap_plugin_t*, const char*) {}
bool show(const clap_plugin_t* p)
{
    if (guiOf(p).editor)
        guiOf(p).editor->setVisible(true);
    return true;
}
bool hide(const clap_plugin_t* p)
{
    if (guiOf(p).editor)
        guiOf(p).editor->setVisible(false);
    return true;
}

} // namespace

const clap_plugin_gui_t guiExtension { isApiSupported, preferredApi, create, destroy, setScale, size,
    canResize, resizeHints, adjustSize, setSize, setParent, setTransient, suggestTitle, show, hide };

} // namespace hafen
