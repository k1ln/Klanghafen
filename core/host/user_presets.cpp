#include "user_presets.h"

#include <cstring>

#ifndef __wasm__
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <locale>
#include <system_error>
#endif

namespace hafen::userpresets {

bool validName(const std::string& name)
{
    if (name.empty() || name.size() > 100 || name.front() == '.' || name.front() == ' '
        || name.back() == '.' || name.back() == ' ')
        return false;
    for (const char c : name)
        if (static_cast<unsigned char>(c) < 32 || std::strchr("/\\:*?\"<>|", c))
            return false;
    return true;
}

#ifdef __wasm__

bool available() { return false; }
std::vector<std::string> list(const std::string&) { return {}; }
bool save(const std::string&, const std::string&, const Values&) { return false; }
std::optional<Values> load(const std::string&, const std::string&) { return {}; }
bool remove(const std::string&, const std::string&) { return false; }

#else

namespace {

namespace fs = std::filesystem;

constexpr const char* ending = ".preset";
constexpr const char* firstLine = "hafen preset 1";

// Empty if the system does not say where.
fs::path root()
{
#ifdef _WIN32
    // The wide environment: a user's name need not fit the ANSI code page.
    if (const wchar_t* dir = _wgetenv(L"HAFEN_PRESET_DIR"))
        return dir;
    if (const wchar_t* data = _wgetenv(L"APPDATA"))
        return fs::path(data) / "Klanghafen";
#else
    if (const char* dir = std::getenv("HAFEN_PRESET_DIR"))
        return fs::u8path(dir);
    const char* home = std::getenv("HOME");
#ifdef __APPLE__
    if (home)
        return fs::u8path(home) / "Library/Audio/Presets/Klanghafen";
#else
    if (const char* data = std::getenv("XDG_DATA_HOME"); data && *data)
        return fs::u8path(data) / "klanghafen";
    if (home)
        return fs::u8path(home) / ".local/share/klanghafen";
#endif
#endif
    return {};
}

fs::path fileOf(const std::string& pluginId, const std::string& name)
{
    const fs::path at = root();
    return at.empty() || !validName(name) ? fs::path() : at / fs::u8path(pluginId) / fs::u8path(name + ending);
}

} // namespace

bool available() { return !root().empty(); }

std::vector<std::string> list(const std::string& pluginId)
{
    std::vector<std::string> names;
    std::error_code error;
    if (available())
        for (fs::directory_iterator it(root() / fs::u8path(pluginId), error), end; it != end; it.increment(error)) {
            if (it->path().extension() != ending)
                continue;
            const std::string name = it->path().stem().u8string();
            if (validName(name))
                names.push_back(name);
        }
    std::sort(names.begin(), names.end());
    return names;
}

bool save(const std::string& pluginId, const std::string& name, const Values& values)
{
    const fs::path file = fileOf(pluginId, name);
    if (file.empty())
        return false;
    std::error_code error;
    fs::create_directories(file.parent_path(), error);
    fs::path part = file;
    part += ".part";
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        out.imbue(std::locale::classic()); // the DAW may have set another: 0,5
        out.precision(9);
        out << firstLine << '\n';
        for (const auto& [id, value] : values)
            out << id << ' ' << value << '\n';
        if (!out.flush())
            return false;
    }
    fs::rename(part, file, error); // never a half-written preset
    return !error;
}

std::optional<Values> load(const std::string& pluginId, const std::string& name)
{
    const fs::path file = fileOf(pluginId, name);
    if (file.empty())
        return {};
    std::ifstream in(file, std::ios::binary);
    std::string line;
    if (!std::getline(in, line) || line.rfind(firstLine, 0) != 0)
        return {};
    in.imbue(std::locale::classic());
    Values values;
    std::uint32_t id = 0;
    float value = 0;
    while (values.size() < 4096 && in >> id >> value)
        values.emplace_back(id, value);
    return values;
}

bool remove(const std::string& pluginId, const std::string& name)
{
    const fs::path file = fileOf(pluginId, name);
    std::error_code error;
    return !file.empty() && fs::remove(file, error);
}

#endif

} // namespace hafen::userpresets
