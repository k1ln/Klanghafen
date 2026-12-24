#include "files.h"

#ifdef HAFEN_DEV_UI
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#else
#include "ui_files.h" // generated from ui/: uiFiles[]
#endif

namespace hafen::ui {
namespace {

std::string typeOf(const std::string& path)
{
    const auto dot = path.rfind('.');
    const auto end = dot == std::string::npos ? std::string() : path.substr(dot + 1);
    if (end == "html") return "text/html";
    if (end == "js") return "text/javascript";
    if (end == "css") return "text/css";
    if (end == "json") return "application/json";
    if (end == "svg") return "image/svg+xml";
    if (end == "png") return "image/png";
    if (end == "woff2") return "font/woff2";
    return "application/octet-stream";
}

} // namespace

std::optional<File> file(const std::string& path)
{
    const std::string name = path == "/" ? "index.html" : path.substr(1);
#ifdef HAFEN_DEV_UI
    namespace fs = std::filesystem;
    std::error_code error;
    if (name == "stamp") {
        long long latest = 0;
        for (const auto& entry : fs::recursive_directory_iterator(HAFEN_DEV_UI, error))
            latest = std::max(latest, static_cast<long long>(entry.last_write_time(error).time_since_epoch().count()));
        return File { std::to_string(latest), "text/plain" };
    }
    if (name.find("..") != std::string::npos || fs::path(name).has_root_path())
        return {};
    std::ifstream in(fs::path(HAFEN_DEV_UI) / name, std::ios::binary);
    if (!in)
        return {};
    return File { { std::istreambuf_iterator<char>(in), {} }, typeOf(name) };
#else
    if (name == "stamp")
        return File { "0", "text/plain" };
    for (const auto& embedded : uiFiles)
        if (name == embedded.path)
            return File { std::string(reinterpret_cast<const char*>(embedded.data), embedded.size), typeOf(name) };
    return {};
#endif
}

} // namespace hafen::ui
