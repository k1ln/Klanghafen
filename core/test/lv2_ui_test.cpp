// Opens the LV2 window of the test plugin inside a real window and checks that the page hears
// the host's port values and writes its own back.   lv2_ui_test <plugin binary> <window binary>
#include <atomic>
#include <cstring>

#include "choc/gui/choc_MessageLoop.h" // first: on Linux it brings in GTK, which the window header needs
#include "choc/gui/choc_DesktopWindow.h"
#include "choc/platform/choc_DynamicLibrary.h"
#if CHOC_LINUX
#include <gtk/gtkx.h>
#endif

#include <lv2/atom/atom.h>
#include <lv2/midi/midi.h>
#include <lv2/ui/ui.h>

#include "lv2_host.h"

namespace {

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

struct Host {
    std::uint32_t trim = 0;
    std::atomic<int> steps { 0 }; // grab, -6, release
    std::uint32_t midiEvent = 0;
    std::atomic<int> notes { 0 }; // on, then off
    int width = 0, height = 0;
};

} // namespace

int main(int argc, char** argv)
{
    if (argc != 3)
        return std::printf("usage: lv2_ui_test <plugin binary> <window binary>\n"), 2;
    choc::messageloop::initialise();

    const std::string plugin = argv[1];
    const auto ports = readPorts(plugin.substr(0, plugin.find_last_of('.')) + ".ttl");
    Host host;
    host.trim = ports.at("p1").index;

    choc::file::DynamicLibrary library(argv[2]);
    const auto entry = reinterpret_cast<LV2UI_DescriptorFunction>(library.findFunction("lv2ui_descriptor"));
    const LV2UI_Descriptor* descriptor = entry ? entry(0) : nullptr;
    check(descriptor != nullptr, "the window's library has a window");
    if (!descriptor)
        return 1;

    choc::ui::DesktopWindow window({ 100, 100, 420, 260 });
    window.setWindowTitle("hafen lv2 ui test");
    window.setVisible(true);

    Urids urids;
    host.midiEvent = urids.map.map(urids.map.handle, LV2_MIDI__MidiEvent);
    LV2UI_Resize resize { &host, [](LV2UI_Feature_Handle h, int w, int height) {
        static_cast<Host*>(h)->width = w;
        static_cast<Host*>(h)->height = height;
        return 0;
    } };
    LV2UI_Touch touch { &host, [](LV2UI_Feature_Handle h, std::uint32_t port, bool grabbed) {
        auto& s = *static_cast<Host*>(h);
        if (port == s.trim && ((grabbed && s.steps == 0) || (!grabbed && s.steps == 2)))
            ++s.steps;
    } };
    const LV2_Feature parent { LV2_UI__parent, parentOf(window) }, resizing { LV2_UI__resize, &resize },
        touching { LV2_UI__touch, &touch }, mapping { LV2_URID__map, &urids.map };
    const LV2_Feature* features[] { &parent, &resizing, &touching, &mapping, nullptr };
    const auto write = [](LV2UI_Controller controller, std::uint32_t port, std::uint32_t size, std::uint32_t format,
                          const void* value) {
        auto& s = *static_cast<Host*>(controller);
        if (port == s.trim && size == sizeof(float) && format == 0 && *static_cast<const float*>(value) == -6.0f
            && s.steps == 1)
            ++s.steps;
        const auto* atom = static_cast<const LV2_Atom*>(value); // a note, to the events port
        if (port == 0 && format != 0 && size == sizeof(LV2_Atom) + 3 && atom->type == s.midiEvent) {
            const auto* midi = reinterpret_cast<const std::uint8_t*>(atom + 1);
            if (midi[1] == 60 && midi[0] == (s.notes == 0 ? 0x90 : 0x80) && midi[2] == (s.notes == 0 ? 127 : 0))
                ++s.notes;
        }
    };

    LV2UI_Widget widget = nullptr;
    const auto handle = descriptor->instantiate(descriptor, "", "", write, &host, &widget, features);
    check(handle != nullptr, "opens inside the host's window");
    if (!handle)
        return 1;
    check(widget != nullptr, "hands its own window back");
    check(host.width >= 100 && host.height >= 100, "asks for its size");

    const float minusThree = -3;
    descriptor->port_event(handle, host.trim, sizeof minusThree, 0, &minusThree);
    const auto* idle = static_cast<const LV2UI_Idle_Interface*>(descriptor->extension_data(LV2_UI__idleInterface));
    int ticks = 0;
    choc::messageloop::Timer timer(50, [&] {
        idle->idle(handle);
        if ((host.steps == 3 && host.notes == 2) || ++ticks > 1200)
            choc::messageloop::stop();
        return true;
    });
    choc::messageloop::run();
    check(host.steps == 3, "the page hears a port value and writes one back, as one gesture");
    check(host.notes == 2, "a note played in the page reaches the events port");
    descriptor->cleanup(handle);
    return failures;
}
