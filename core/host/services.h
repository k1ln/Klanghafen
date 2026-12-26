// What an app in the plugin window cannot do as a page: keep settings, save a file, open a link.
// For plugins with a pool, which are the ones that are apps.
//
//   "store-get" key            -> {"value": "<base64>" or null}
//   "store-set" key <base64>   -> {"ok": true}    an empty value removes the key
//   "file-save" <base64 name> <base64 bytes> -> {"ok": true, "path": "..."}   into Documents/<vendor>
//   "file-save-as" <base64 name> <base64 bytes> -> {"job": n}   the system's save dialog asks where
//   "file-save-result" n       -> {"done": false}, or {"done": true, "ok": ..., "path" or "cancelled"}
//   "open-url"  https://...    -> {"ok": true}    in the user's browser
//
// With a compiler pack (tools/pack.py) in <vendor folder>/compilers, or where HAFEN_COMPILERS says:
//
//   "compilers"                -> {"languages": [...]}   empty without a pack
//   "compile" <language> <base64 name> <base64 content> ...   -> {"job": n}
//   "compile-result" n         -> {"done": false}, or {"done": true, "ok": ..., "log": "<base64>",
//                                  "wasm": "<base64>"}. The compiler runs as a program of its own.
#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace hafen::services {

// False if `op` is none of these.
bool fromPage(const std::string& op, const std::string& text, std::string& answer);

// The user's folder, and the file this code is in: the plugin, not the program that loaded it.
std::filesystem::path home();
std::filesystem::path ownFile();
// Runs a program to its end, with what it says. True if it succeeded. For any thread.
bool run(const std::vector<std::filesystem::path>& command, std::string& said);

} // namespace hafen::services
