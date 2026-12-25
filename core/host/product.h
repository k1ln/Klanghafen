// A locked copy of a plugin with a pool, as a product of its own: another name and id, and the
// code, knob values and app text it starts with. The copy reads all of that from files inside its
// bundle, so nothing in the program is changed.
//
//   Contents/Resources/product.txt     id, name and vendor, one line each
//   Contents/Resources/product.state   the state a new instance starts with, as a project keeps it
#pragma once
#include <string>

namespace hafen::product {

struct Identity {
    std::string id, name, vendor;
};

// This plugin's, or nullptr if it is not a copy.
const Identity* identity();
// What a new instance of the copy starts with; empty if it is not one.
std::string state();

// Starts copying the installed formats of this plugin; `state` is what the copies start with.
// {"job": n}, and then result(n): {"done": false} or {"done": true, "ok": ..., "message": "..."}.
std::string start(const std::string& name, const std::string& vendor, std::string state);
std::string result(int job);

} // namespace hafen::product
