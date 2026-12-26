// The window of the LV2 plugin: the same page as in the other formats. An LV2 window is apart
// from its plugin and only sees the control ports, so it keeps its own copy of the parameters and
// writes changes to the ports.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include <lv2/core/lv2.h>
#include <lv2/options/options.h>
#include <lv2/ui/ui.h>
#include <lv2/urid/urid.h>
#include <lv2/atom/atom.h>
#include <lv2/midi/midi.h>

#include "editor.h"
#include "files.h"
#include "params.h"
#include "plugin.h"
#include "presets.h"
#include "product.h"
#include "entry.h"

namespace {

namespace lv2 = hafen::manifest::lv2;
using hafen::Params;

// Something to tell the host: a new port value, that the user holds a control, or a note.
struct Message {
    enum Kind { value_, touch_, note_ } kind;
    std::uint32_t port; // note: the key
    float value;        // note: the velocity, 0..1
};

struct Window {
    LV2UI_Write_Function write = nullptr;
    LV2UI_Controller controller = nullptr;
    const LV2UI_Touch* touch = nullptr;
    LV2_URID midiEvent = 0, eventTransfer = 0; // 0: the host has no URID map, so no notes
    std::array<bool, 128> held {};
    Params params; // what the ports hold
    // A plugin with a pool: what its page asks for is in the plugin's state (the app's text, the
    // knobs' names), so the window keeps an instance of its own to answer. It never runs.
    const clap_plugin_t* shadow = nullptr;
    clap_host_t host {};
    hafen::ui::Callbacks answers;
    std::mutex asking;
    ~Window()
    {
        editor.reset();
        if (shadow)
            shadow->destroy(shadow);
    }
    std::mutex mutex;
    std::vector<Message> waiting;
    std::unique_ptr<hafen::ui::Editor> editor; // last: it goes first
};

void tell(Window& w, const Message& m)
{
    if (m.kind == Message::value_) {
        w.write(w.controller, m.port, sizeof m.value, 0, &m.value);
    } else if (m.kind == Message::note_) {
        struct {
            LV2_Atom atom;
            std::uint8_t midi[3];
        } event { { 3, w.midiEvent },
                  { static_cast<std::uint8_t>(m.value > 0 ? 0x90 : 0x80), static_cast<std::uint8_t>(m.port),
                    static_cast<std::uint8_t>(m.value * 127.0f) } };
        w.write(w.controller, 0 /* the events port */, sizeof(LV2_Atom) + 3, w.eventTransfer, &event);
    } else if (w.touch) {
        w.touch->touch(w.touch->handle, m.port, m.value != 0);
    }
}

void post(Window& w, const Message& message)
{
#if defined(__linux__)
    // The page's calls arrive on a thread of their own there. idle() passes them on.
    const std::lock_guard<std::mutex> lock(w.mutex);
    w.waiting.push_back(message);
#else
    tell(w, message);
#endif
}

void send(Window& w, bool touch, std::size_t param, float value)
{
    post(w, { touch ? Message::touch_ : Message::value_,
              static_cast<std::uint32_t>(lv2::params) + static_cast<std::uint32_t>(param), value });
}

void note(Window& w, int key, double velocity)
{
    if (!w.midiEvent || key < 0 || key > 127 || !std::isfinite(velocity))
        return;
    w.held[static_cast<std::size_t>(key)] = velocity > 0;
    post(w, { Message::note_, static_cast<std::uint32_t>(key), static_cast<float>(std::clamp(velocity, 0.0, 1.0)) });
}

std::string call(Window& w, const std::string& op, int id, double value, const std::string& text)
{
    if (w.shadow && !(op == "note" && (hafen::manifest::instrument || hafen::manifest::midiIn))) {
        const std::lock_guard<std::mutex> lock(w.asking);
        std::string answer = w.answers.call(op, id, value, text); // id: a knob's number
        if (id >= 0 && id < static_cast<int>(Params::count)) {
            const auto at = static_cast<std::size_t>(id);
            if (op == "begin" || op == "end")
                send(w, true, at, op == "begin" ? 1.0f : 0.0f);
            if (op == "set") {
                w.params.set(at, hafen::self(w.shadow).params.get(at));
                send(w, false, at, w.params.get(at));
            }
        }
        return answer;
    }
    if (op == "params")
        return hafen::manifest::paramsJson;
    if (op.rfind("preset", 0) == 0) {
        const auto answer = hafen::presets::page(w.params, op, id != 0, text);
        for (std::size_t i = 0; answer.loaded && i < Params::count; ++i)
            send(w, false, i, w.params.get(i));
        return answer.json;
    }
    if (op == "note" && (hafen::manifest::instrument || hafen::manifest::midiIn)) {
        note(w, id, value);
        return w.params.json();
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
    (void) options;
#endif
    const int width = static_cast<int>(hafen::manifest::windowWidth * scale);
    const int height = static_cast<int>(hafen::manifest::windowHeight * scale);

    w->write = write;
    w->controller = controller;
    if (map) {
        w->midiEvent = map->map(map->handle, LV2_MIDI__MidiEvent);
        w->eventTransfer = map->map(map->handle, LV2_ATOM__eventTransfer);
    }
    if constexpr (hafen::manifest::pool > 0) {
        w->host = { CLAP_VERSION, nullptr, "Klanghafen LV2 window", "Klanghafen", "", "1",
            [](const clap_host_t*, const char*) -> const void* { return nullptr; }, [](const clap_host_t*) {},
            [](const clap_host_t*) {}, [](const clap_host_t*) {} };
        const auto* factory = static_cast<const clap_plugin_factory_t*>(hafenEntryFactory(CLAP_PLUGIN_FACTORY_ID));
        w->shadow = factory->create_plugin(factory, &w->host, factory->get_plugin_descriptor(factory, 0)->id);
        if (!w->shadow || !w->shadow->init(w->shadow))
            return nullptr;
        w->answers = hafen::uiCallbacks(w->shadow);
    }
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

void cleanup(LV2UI_Handle handle)
{
    Window& w = *static_cast<Window*>(handle);
    for (std::size_t key = 0; key < w.held.size(); ++key) // nothing may hang
        if (w.held[key])
            tell(w, { Message::note_, static_cast<std::uint32_t>(key), 0 });
    delete &w;
}

void portEvent(LV2UI_Handle handle, std::uint32_t port, std::uint32_t size, std::uint32_t format, const void* buffer)
{
    Window& w = *static_cast<Window*>(handle);
    const int i = static_cast<int>(port) - lv2::params;
    if (format == 0 && size == sizeof(float) && i >= 0 && i < static_cast<int>(Params::count)) {
        w.params.set(static_cast<std::size_t>(i), *static_cast<const float*>(buffer));
        if (w.shadow)
            hafen::self(w.shadow).params.set(static_cast<std::size_t>(i), *static_cast<const float*>(buffer));
    }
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
    const auto* product = hafen::product::identity(); // an exported copy goes by its own id
    static const std::string uri
        = std::string("urn:klanghafen:") + (product ? product->id : std::string(hafen::manifest::id)) + "#ui";
    static const LV2UI_Descriptor descriptor { uri.c_str(), instantiate, cleanup, portEvent, extensionData };
    return index == 0 ? &descriptor : nullptr;
}
