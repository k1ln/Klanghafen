// The program of an exported standalone app: clap-wrapper's standalone, with a clap_entry that
// hands on to the plugin lying with the program. So one build of it serves every export.
//
//   macOS          Name.app/Contents/PlugIns/plugin.clap
//   Windows/Linux  Name(.exe) and Name.clap in one folder
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>

#include <clap/clap.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

namespace {

namespace fs = std::filesystem;

fs::path program()
{
#if defined(_WIN32)
    wchar_t path[4096] {};
    GetModuleFileNameW(nullptr, path, 4095);
    return path;
#elif defined(__APPLE__)
    char path[4096] {};
    uint32_t size = sizeof path;
    return _NSGetExecutablePath(path, &size) ? fs::path() : fs::path(path);
#else
    std::error_code error;
    return fs::read_symlink("/proc/self/exe", error);
#endif
}

const clap_plugin_entry_t* plugin = nullptr;

bool init(const char*)
{
    const fs::path own = program();
    std::error_code error;
#ifdef __APPLE__
    const fs::path bundle = own.parent_path().parent_path() / "PlugIns" / "plugin.clap";
    fs::path binary;
    for (const auto& file : fs::directory_iterator(bundle / "Contents" / "MacOS", error))
        binary = file.path();
    const fs::path& given = bundle;
#else
    fs::path binary = own;
    binary.replace_extension(".clap");
    const fs::path& given = binary;
#endif
#ifdef _WIN32
    const HMODULE library = LoadLibraryW(binary.c_str());
    void* found = library ? reinterpret_cast<void*>(GetProcAddress(library, "clap_entry")) : nullptr;
#else
    void* library = dlopen(binary.c_str(), RTLD_NOW | RTLD_LOCAL);
    void* found = library ? dlsym(library, "clap_entry") : nullptr;
#endif
    plugin = static_cast<const clap_plugin_entry_t*>(found);
    if (!plugin || !plugin->init(given.u8string().c_str())) {
        std::fprintf(stderr, "The plugin of this app could not be loaded: %s\n", binary.u8string().c_str());
        plugin = nullptr;
    }
    return plugin != nullptr;
}

void deinit()
{
    if (plugin)
        plugin->deinit();
    plugin = nullptr;
}

// The standalone may ask for the factory without having called init.
const void* factory(const char* id)
{
    if (!plugin && !init(nullptr))
        return nullptr;
    return plugin->get_factory(id);
}

} // namespace

extern "C" const clap_plugin_entry_t clap_entry { CLAP_VERSION_INIT, init, deinit, factory };
