// The window of a WebCLAP: no WebView of our own, the host shows the page. CLAP's draft webview
// extension hands it the files of ui/ and carries the messages of ui/hafen.js.
//   page -> plugin   "<call> <op> <parameter id> <value> <text>"
//   plugin -> page   "<call> <JSON result>"
#include "webview.h"

#include <cstdio>
#include <cstring>
#include <string>

#include "files.h"
#include "gui.h"
#include "plugin.h"

namespace hafen {
namespace {

constexpr int width = manifest::windowWidth, height = manifest::windowHeight;

// --- clap.webview
int32_t getUri(const clap_plugin_t*, char* uri, uint32_t capacity)
{
    constexpr char start[] = "/index.html";
    if (capacity)
        std::snprintf(uri, capacity, "%s", start);
    return sizeof start;
}

bool getResource(const clap_plugin_t*, const char* path, char* mime, uint32_t capacity, const clap_ostream_t* out)
{
    if (!path || path[0] != '/')
        return false;
    const auto file = ui::file(path);
    if (!file || file->type.size() >= capacity)
        return false;
    std::memcpy(mime, file->type.c_str(), file->type.size() + 1);
    for (std::size_t done = 0; done < file->data.size();) {
        const auto written = out->write(out, file->data.data() + done, file->data.size() - done);
        if (written <= 0)
            return false;
        done += static_cast<std::size_t>(written);
    }
    return true;
}

bool receive(const clap_plugin_t* p, const void* buffer, uint32_t size)
{
    if (!buffer || size > 512)
        return false;
    const std::string message(static_cast<const char*>(buffer), size);
    unsigned call = 0;
    char op[16] {};
    int id = 0, end = 0;
    double value = 0;
    if (std::sscanf(message.c_str(), "%u %15s %d %lf%n", &call, op, &id, &value, &end) != 4)
        return false;
    const auto after = static_cast<std::size_t>(end) + 1; // one space, then the text
    const std::string text = after < message.size() ? message.substr(after) : std::string();
    const std::string reply = std::to_string(call) + " " + uiCallbacks(p).call(op, id, value, text);

    const Plugin& s = self(p);
    const auto* host = static_cast<const clap_host_webview_t*>(s.host->get_extension(s.host, CLAP_EXT_WEBVIEW));
    return host && host->send(s.host, reply.data(), static_cast<uint32_t>(reply.size()));
}

// --- clap.gui, only for the size: the host makes and shows the page
bool isApiSupported(const clap_plugin_t*, const char* api, bool floating)
{
    return !floating && !std::strcmp(api, CLAP_WINDOW_API_WEBVIEW);
}
bool preferredApi(const clap_plugin_t*, const char** api, bool* floating)
{
    *api = CLAP_WINDOW_API_WEBVIEW;
    *floating = false;
    return true;
}
bool create(const clap_plugin_t* p, const char* api, bool floating) { return isApiSupported(p, api, floating); }
void destroy(const clap_plugin_t* p) { self(p).page.releaseAll(); }
bool setScale(const clap_plugin_t*, double) { return false; } // sizes are logical
bool size(const clap_plugin_t*, uint32_t* w, uint32_t* h)
{
    *w = width;
    *h = height;
    return true;
}
bool canResize(const clap_plugin_t*) { return false; }
bool resizeHints(const clap_plugin_t*, clap_gui_resize_hints_t*) { return false; }
bool adjustSize(const clap_plugin_t* p, uint32_t* w, uint32_t* h) { return size(p, w, h); }
bool setSize(const clap_plugin_t*, uint32_t w, uint32_t h) { return w == width && h == height; }
bool setParent(const clap_plugin_t*, const clap_window_t*) { return true; }
bool setTransient(const clap_plugin_t*, const clap_window_t*) { return false; }
void suggestTitle(const clap_plugin_t*, const char*) {}
bool show(const clap_plugin_t*) { return true; }
bool hide(const clap_plugin_t*) { return true; }

} // namespace

const clap_plugin_webview_t webviewExtension { getUri, getResource, receive };

const clap_plugin_gui_t guiExtension { isApiSupported, preferredApi, create, destroy, setScale, size,
    canResize, resizeHints, adjustSize, setSize, setParent, setTransient, suggestTitle, show, hide };

} // namespace hafen
