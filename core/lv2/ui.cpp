// The window of the LV2 plugin: the same page as in the other formats. An LV2 window is apart
// from its plugin and only sees the control ports, so it keeps its own copy of the parameters and
// writes changes to the ports.
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include <lv2/core/lv2.h>
#include <lv2/options/options.h>
#include <lv2/ui/ui.h>
#include <lv2/urid/urid.h>
#include <lv2/atom/atom.h>

#include "editor.h"
#include "files.h"
#include "params.h"
#include "presets.h"

namespace {

namespace lv2 = hafen::manifest::lv2;
using hafen::Params;

// Something to tell the host: a new port value, or that the user holds a control.
struct Message {
    bool touch;
    std::uint32_t port;
    float value;
};

struct Window {
    LV2UI_Write_Function write = nullptr;
    LV2UI_Controller controller = nullptr;
    const LV2UI_Touch* touch = nullptr;
    Params params; // what the ports hold
    std::mutex mutex;
    std::vector<Message> waiting;
    std::unique_ptr<hafen::ui::Editor> editor; // last: it goes first
};

void tell(Window& w, const Message& m)
{
    if (!m.touch)
        w.write(w.controller, m.port, sizeof m.value, 0, &m.value);
    else if (w.touch)
        w.touch->touch(w.touch->handle, m.port, m.value != 0);
}

void send(Window& w, bool touch, std::size_t param, float value)
{
    const Message message { touch, static_cast<std::uint32_t>(lv2::params) + static_cast<std::uint32_t>(param), value };
#if defined(__linux__)
    // The page's calls arrive on a thread of their own there. idle() passes them on.
    const std::lock_guard<std::mutex> lock(w.mutex);
    w.waiting.push_back(message);
#else
    tell(w, message);
#endif
}

std::string call(Window& w, const std::string& op, int id, double value, const std::string& text)
{
    if (op == "params")
        return hafen::manifest::paramsJson;
    if (op.rfind("preset", 0) == 0) {
        const auto answer = hafen::presets::page(w.params, op, id != 0, text);
        for (std::size_t i = 0; answer.loaded && i < Params::count; ++i)
            send(w, false, i, w.params.get(i));
        return answer.json;
    }
    const int i = Params::indexOf(id);
    if (i >= 0) {
        const auto at = static_cast<std::size_t>(i);
        if (op == "begin" || op == "end")
            send(w, true, at, op == "begin" ? 1.0f : 0.0f);
        if (op == "set") {
            w.params.set(at, value);
            send(w, false, at, w.params.get(at));
        }
    }
    return w.params.json();
}

LV2UI_Handle instantiate(const LV2UI_Descriptor*, const char*, const char*, LV2UI_Write_Function write,
                         LV2UI_Controller controller, LV2UI_Widget* widget, const LV2_Feature* const* features)
{
    void* parent = nullptr;
    const LV2UI_Resize* resize = nullptr;
    const LV2_Options_Option* options = nullptr;
    const LV2_URID_Map* map = nullptr;
    auto w = std::make_unique<Window>();
    for (int i = 0; features && features[i]; ++i) {
        const auto is = [&](const char* uri) { return !std::strcmp(features[i]->URI, uri); };
        if (is(LV2_UI__parent)) parent = features[i]->data;
        if (is(LV2_UI__resize)) resize = static_cast<const LV2UI_Resize*>(features[i]->data);
        if (is(LV2_UI__touch)) w->touch = static_cast<const LV2UI_Touch*>(features[i]->data);
        if (is(LV2_OPTIONS__options)) options = static_cast<const LV2_Options_Option*>(features[i]->data);
        if (is(LV2_URID__map)) map = static_cast<const LV2_URID_Map*>(features[i]->data);
    }
#if !defined(__APPLE__) // there a host may place the view itself
    if (!parent)
        return nullptr;
#endif

    // macOS sizes are in points and the system scales; elsewhere they are pixels.
    float scale = 1;
#if !defined(__APPLE__)
    for (auto* o = options; map && o && o->key; ++o)
        if (o->key == map->map(map->handle, LV2_UI__scaleFactor) && o->type == map->map(map->handle, LV2_ATOM__Float))
            scale = *static_cast<const float*>(o->value);
#else
    (void) options, (void) map;
#endif
    const int width = static_cast<int>(hafen::manifest::windowWidth * scale);
    const int height = static_cast<int>(hafen::manifest::windowHeight * scale);

    w->write = write;
    w->controller = controller;
    hafen::ui::Callbacks callbacks;
    callbacks.file = hafen::ui::file;
    callbacks.call = [p = w.get()](const std::string& op, int id, double value, const std::string& text) {
        return call(*p, op, id, value, text);
    };
    w->editor = hafen::ui::Editor::create(std::move(callbacks));
    if (!w->editor || !w->editor->setParent(parent, width, height))
        return nullptr;
    *widget = reinterpret_cast<LV2UI_Widget>(w->editor->window());
    if (resize)
        resize->ui_resize(resize->handle, width, height);
    return w.release();
}

void cleanup(LV2UI_Handle handle) { delete static_cast<Window*>(handle); }

void portEvent(LV2UI_Handle handle, std::uint32_t port, std::uint32_t size, std::uint32_t format, const void* buffer)
{
    Window& w = *static_cast<Window*>(handle);
    const int i = static_cast<int>(port) - lv2::params;
    if (format == 0 && size == sizeof(float) && i >= 0 && i < static_cast<int>(Params::count))
        w.params.set(static_cast<std::size_t>(i), *static_cast<const float*>(buffer));
}

int idle(LV2UI_Handle handle)
{
    Window& w = *static_cast<Window*>(handle);
    std::vector<Message> waiting;
    {
        const std::lock_guard<std::mutex> lock(w.mutex);
        waiting.swap(w.waiting);
    }
    for (const auto& message : waiting)
        tell(w, message);
    return 0;
}

const void* extensionData(const char* uri)
{
    static const LV2UI_Idle_Interface idling { idle };
    return std::strcmp(uri, LV2_UI__idleInterface) ? nullptr : &idling;
}

} // namespace

LV2_SYMBOL_EXPORT const LV2UI_Descriptor* lv2ui_descriptor(std::uint32_t index)
{
    static const std::string uri = std::string("urn:klanghafen:") + hafen::manifest::id + "#ui";
    static const LV2UI_Descriptor descriptor { uri.c_str(), instantiate, cleanup, portEvent, extensionData };
    return index == 0 ? &descriptor : nullptr;
}
