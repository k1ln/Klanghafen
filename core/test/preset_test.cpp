// User presets as files (core/host/user_presets.h). CTest points HAFEN_PRESET_DIR into build/.
#include <clocale>
#include <cstdio>
#include <string>

#include "user_presets.h"

namespace presets = hafen::userpresets;

int main()
{
    int failures = 0;
    const auto check = [&failures](bool ok, const char* what) {
        failures += !ok;
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    };
    // A DAW may run in a language that writes 0,5. Where there is none, this changes nothing.
    std::setlocale(LC_ALL, "de_DE.UTF-8");

    const std::string plugin = "org.klanghafen.test.presets", name = "W\xc3\xa4rm 2"; // Wärm 2
    presets::remove(plugin, name);
    presets::remove(plugin, "Another");

    check(presets::available(), "there is a folder for presets");
    check(presets::list(plugin).empty(), "none at first");
    const presets::Values values { { 0, -12.5f }, { 7, 0.001f }, { 3, 20000.0f } };
    check(presets::save(plugin, name, values), "saves one, with a name that is not ASCII");
    check(presets::save(plugin, "Another", { { 0, 1.0f } }), "and another");
    const auto names = presets::list(plugin);
    check(names.size() == 2 && names[0] == "Another" && names[1] == name, "lists them by name");
    check(presets::load(plugin, name) == values, "loads what was saved");
    check(presets::save(plugin, name, { { 0, 2.0f } }) && presets::load(plugin, name)->size() == 1, "overwrites");

    for (const char* bad : { "", "../escape", "a/b", "a\\b", ".hidden", "quote\"d", "end.", " space" })
        check(!presets::validName(bad) && !presets::save(plugin, bad, values),
              (std::string("refuses the name '") + bad + "'").c_str());

    check(presets::remove(plugin, name) && presets::remove(plugin, "Another"), "deletes them");
    check(presets::list(plugin).empty() && !presets::load(plugin, name), "and they are gone");
    return failures;
}
