// The DAW's own menu of a parameter ("Create automation clip", ...), for the page.
#pragma once
#include <string>

#include <clap/clap.h>

namespace hafen {

// {"shown": true} where the DAW shows the menu itself; else {"items": [...]} for the page to show,
// none where the DAW offers no menu. `at` is "x y" in the window.
std::string openHostMenu(const clap_host_t* host, clap_id param, const std::string& at);
// Runs an item of the menu openHostMenu gave: {"ok": true}.
std::string pickHostMenu(const clap_host_t* host, clap_id param, clap_id action);

} // namespace hafen
