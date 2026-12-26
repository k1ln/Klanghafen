#include "dialog.h"

#ifndef __wasm__

#include <cstdlib>
#include <future>
#include <system_error>
#include <vector>

#include "services.h"

#if defined(__APPLE__)
#include "choc/platform/choc_ObjectiveCHelpers.h"
#elif defined(_WIN32)
#include <windows.h>
#include <shobjidl.h>
#endif

namespace hafen::dialog {
namespace {

namespace fs = std::filesystem;

void decide(const std::shared_ptr<Choice>& choice, fs::path path)
{
    choice->path = std::move(path);
    choice->done = true;
}

#ifdef _WIN32
// On a thread of its own: the dialog runs a message loop, which must not run inside the WebView's.
fs::path ask(HWND owner, const std::wstring& title, const fs::path& folder, const std::wstring& name)
{
    fs::path chosen;
    const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
    IFileSaveDialog* panel = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&panel)))) {
        panel->SetTitle(title.c_str());
        panel->SetFileName(name.c_str());
        IShellItem* start = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(folder.c_str(), nullptr, IID_PPV_ARGS(&start)))) {
            panel->SetFolder(start);
            start->Release();
        }
        IShellItem* item = nullptr;
        if (SUCCEEDED(panel->Show(owner)) && SUCCEEDED(panel->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                chosen = path;
                CoTaskMemFree(path);
            }
            item->Release();
        }
        panel->Release();
    }
    if (com)
        CoUninitialize();
    return chosen;
}
#elif !defined(__APPLE__)
fs::path ask(const std::string& title, const fs::path& folder, const std::string& name)
{
    const fs::path wanted = folder / fs::u8path(name);
    std::error_code error;
    for (const char* place : { "/usr/bin/", "/usr/local/bin/", "/bin/" }) {
        std::vector<fs::path> command;
        if (fs::exists(std::string(place) + "zenity", error))
            command = { std::string(place) + "zenity", "--file-selection", "--save", "--title=" + title,
                "--filename=" + wanted.u8string() };
        else if (fs::exists(std::string(place) + "kdialog", error))
            command = { std::string(place) + "kdialog", "--title", title, "--getsavefilename", wanted };
        else
            continue;
        std::string said;
        if (!services::run(command, said))
            return {}; // cancelled
        // The path is the last line: toolkits put their warnings before it.
        while (!said.empty() && (said.back() == '\n' || said.back() == '\r'))
            said.pop_back();
        const auto line = said.rfind('\n');
        return fs::u8path(line == std::string::npos ? said : said.substr(line + 1));
    }
    return wanted;
}
#endif

#ifndef __APPLE__
std::vector<std::future<void>> open; // the main thread only; unloading waits for the dialogs
#endif

} // namespace

std::shared_ptr<Choice> save(const std::string& title, const fs::path& folder, const std::string& name)
{
    auto choice = std::make_shared<Choice>();
    std::error_code error;
    fs::create_directories(folder, error);
    if (std::getenv("HAFEN_DATA_DIR")) { // nobody is there to answer
        decide(choice, folder / fs::u8path(name));
        return choice;
    }
#if defined(__APPLE__)
    namespace objc = choc::objc;
    CHOC_AUTORELEASE_BEGIN
    id panel = objc::callClass<id>("NSSavePanel", "savePanel");
    objc::call<void>(panel, "retain");
    objc::call<void>(panel, "setMessage:", objc::getNSString(title));
    objc::call<void>(panel, "setNameFieldStringValue:", objc::getNSString(name));
    objc::call<void>(panel, "setCanCreateDirectories:", static_cast<BOOL>(1));
    objc::call<void>(panel, "setDirectoryURL:",
        objc::callClass<id>("NSURL", "fileURLWithPath:", objc::getNSString(folder.u8string())));
    objc::call<void>(panel, "setLevel:", static_cast<long>(8)); // above a floating plugin window
    Choice* raw = choice.get();
    std::shared_ptr<Choice>* kept = new std::shared_ptr<Choice>(choice);
    objc::call<void>(panel, "beginWithCompletionHandler:", ^(long result) {
        fs::path chosen;
        if (result == 1) // NSModalResponseOK
            chosen = fs::u8path(objc::getString(objc::call<id>(objc::call<id>(panel, "URL"), "path")));
        raw->path = std::move(chosen);
        raw->done = true;
        objc::call<void>(panel, "release");
        delete kept;
    });
    CHOC_AUTORELEASE_END
#elif defined(_WIN32)
    const HWND owner = GetForegroundWindow();
    open.push_back(std::async(std::launch::async, [choice, owner, title, folder, name] {
        decide(choice, ask(owner, fs::u8path(title).wstring(), folder, fs::u8path(name).wstring()));
    }));
#else
    open.push_back(std::async(std::launch::async, [choice, title, folder, name] {
        decide(choice, ask(title, folder, name));
    }));
#endif
    return choice;
}

} // namespace hafen::dialog

#endif
