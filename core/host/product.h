// A locked copy of a plugin with a pool, as a product of its own: another name and id, and the
// code, knob values and app text it starts with. The copy reads all of that from files inside its
// bundle, so nothing in the program is changed.
//
//   Contents/Resources/product.txt     id, name and vendor, one line each
//   Contents/Resources/product.state   the state a new instance starts with, as a project keeps it
//
// A plugin that is a single file carries both at its end. The program of such a plugin is every
// format at once (cmake/Exports.cmake), so every format can be made from whichever one is open:
// VST3, CLAP, LV2, on macOS the Audio Unit, and a standalone app around core/standalone/loader.cpp.
#pragma once
#include <string>
#include <vector>

namespace hafen::product {

struct Identity {
    std::string id, name, vendor;
};

// This plugin's, or nullptr if it is not a copy.
const Identity* identity();
// What a new instance of the copy starts with; empty if it is not one.
std::string state();

// Starts making every format of the copy; `state` is what they start with, `knobs` and `values`
// the names and places (0..1) of the host's parameters, for LV2, which describes them in a file.
// With `ask` the user says where the folder with them goes (dialog.h). `notary` is a notarytool
// keychain profile (macOS): Apple then checks the copies, which takes minutes. `formats` names the
// ones to make, of "vst3,au,clap,lv2,app" with commas between; empty is all of them.
// {"job": n}, and then result(n): {"done": false} or {"done": true, "ok": ..., "message": "..."}.
std::string start(const std::string& name, const std::string& vendor, std::string state,
    std::vector<std::string> knobs, std::vector<double> values, const std::string& notary, bool ask,
    const std::string& formats);
std::string result(int job);

} // namespace hafen::product
