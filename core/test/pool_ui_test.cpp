// Opens the pool plugin's own window, whose page hands the plugin new code (core/test/pool/ui),
// and checks what arrived: the knobs, a value, the sound and the text kept in the project.
//   pool_ui_test <HafenPool.clap or its binary>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "choc/gui/choc_MessageLoop.h" // first: on Linux it brings in GTK, which the window header needs
#include "choc/gui/choc_DesktopWindow.h"
#if CHOC_LINUX
#include <gtk/gtkx.h>
#endif
#include "choc/platform/choc_DynamicLibrary.h"

#include <clap/clap.h>

namespace {

int failures = 0;

void check(bool ok, const char* what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    std::fflush(stdout);
    failures += !ok;
}

const void* noExtension(const clap_host_t*, const char*) { return nullptr; }
void ignore(const clap_host_t*) {}
const clap_host_t host { CLAP_VERSION, nullptr, "pool_ui_test", "", "", "1", noExtension, ignore, ignore, ignore };

clap_window_t windowOf(choc::ui::DesktopWindow& window)
{
    clap_window_t out {};
#if CHOC_APPLE
    out.api = CLAP_WINDOW_API_COCOA;
    out.cocoa = choc::objc::call<id>(static_cast<id>(window.getWindowHandle()), "contentView");
#elif CHOC_WINDOWS
    out.api = CLAP_WINDOW_API_WIN32;
    out.win32 = window.getWindowHandle();
#else
    auto* widget = GTK_WIDGET(window.getWindowHandle());
    gtk_widget_show_all(widget);
    out.api = CLAP_WINDOW_API_X11;
    out.x11 = gdk_x11_window_get_xid(gtk_widget_get_window(widget));
#endif
    return out;
}

std::string saved(const clap_plugin_t* plugin)
{
    std::string data;
    const clap_ostream_t stream { &data, [](const clap_ostream_t* s, const void* from, std::uint64_t size) {
        static_cast<std::string*>(s->ctx)->append(static_cast<const char*>(from), size);
        return static_cast<std::int64_t>(size);
    } };
    static_cast<const clap_plugin_state_t*>(plugin->get_extension(plugin, CLAP_EXT_STATE))->save(plugin, &stream);
    return data;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc != 2)
        return 2;
    choc::messageloop::initialise();
    choc::file::DynamicLibrary library(argv[1]);
    const auto* entry = static_cast<const clap_plugin_entry_t*>(library.findFunction("clap_entry"));
    if (!entry || !entry->init(argv[1]))
        return 1;
    const auto* factory = static_cast<const clap_plugin_factory_t*>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
    const auto* plugin = factory->create_plugin(factory, &host, factory->get_plugin_descriptor(factory, 0)->id);
    check(plugin && plugin->init(plugin) && plugin->activate(plugin, 48000, 1, 512)
              && plugin->start_processing(plugin),
          "starts");
    const auto* params = static_cast<const clap_plugin_params_t*>(plugin->get_extension(plugin, CLAP_EXT_PARAMS));
    const auto* gui = static_cast<const clap_plugin_gui_t*>(plugin->get_extension(plugin, CLAP_EXT_GUI));

    choc::ui::DesktopWindow window({ 100, 100, 480, 300 });
    window.setWindowTitle("hafen pool test");
    window.setVisible(true);
    const clap_window_t parent = windowOf(window);
    check(gui && gui->create(plugin, parent.api, false) && gui->set_parent(plugin, &parent), "opens its window");
    gui->show(plugin);

    // Until the page has loaded the code and set the value, or 60 seconds.
    const auto value = [&](clap_id id) {
        double v = -1;
        params->get_value(plugin, id, &v);
        return v;
    };
    int ticks = 0;
    bool done = false;
    choc::messageloop::Timer timer(50, [&] {
        done = std::fabs(value(1) - 0.75) < 1e-4 && saved(plugin).find("made by the page\n\"\xc3\xbc\"") != std::string::npos;
        if (done || ++ticks > 1200)
            choc::messageloop::stop();
        return true;
    });
    choc::messageloop::run();
    check(done, "the page loaded its code, set a value and kept its text");
    check(saved(plugin).find("from a frame") == std::string::npos, "a sandboxed frame could not call the plugin");

    clap_param_info_t info {};
    params->get_info(plugin, 0, &info);
    check(!std::strcmp(info.name, "Drive"), "the knobs are the new code's");

    std::vector<float> left(64, 0.25f), right(64, 0.25f), outLeft(64), outRight(64);
    float *in[] { left.data(), right.data() }, *out[] { outLeft.data(), outRight.data() };
    clap_audio_buffer_t inBuffer { in, nullptr, 2, 0, 0 }, outBuffer { out, nullptr, 2, 0, 0 };
    const clap_input_events_t noEvents { nullptr, [](const clap_input_events_t*) -> std::uint32_t { return 0; },
        [](const clap_input_events_t*, std::uint32_t) -> const clap_event_header_t* { return nullptr; } };
    const clap_output_events_t drop { nullptr,
        [](const clap_output_events_t*, const clap_event_header_t*) { return true; } };
    const clap_process_t process { 0, 64, nullptr, &inBuffer, &outBuffer, 1, 1, &noEvents, &drop };
    plugin->process(plugin, &process);
    // drive 2 (its default) and offset 0.5, set by the page
    check(std::fabs(outLeft[63] - (0.25f * 2 + 0.5f)) < 1e-4, "and it plays");

    gui->destroy(plugin);
    plugin->stop_processing(plugin);
    plugin->deactivate(plugin);
    plugin->destroy(plugin);
    entry->deinit();
    return failures ? 1 : 0;
}
