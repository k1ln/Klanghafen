#include "services.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <system_error>
#include <vector>

#include "base64.h"
#include "plugin_manifest.h" // generated
#include "user_presets.h"

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#else
#include <csignal>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
extern char** environ;
#endif

namespace hafen::services {
namespace {

namespace fs = std::filesystem;

fs::path home()
{
#ifdef _WIN32
    if (const wchar_t* dir = _wgetenv(L"USERPROFILE"))
        return dir;
#else
    if (const char* dir = std::getenv("HOME"))
        return fs::u8path(dir);
#endif
    return {};
}

// The folder for all of a vendor's plugins. HAFEN_DATA_DIR: for tests.
fs::path vendorFolder()
{
    if (const char* dir = std::getenv("HAFEN_DATA_DIR"))
        return fs::u8path(dir);
    fs::path base;
#ifdef _WIN32
    if (const wchar_t* data = _wgetenv(L"APPDATA"))
        base = data;
#elif defined(__APPLE__)
    if (!home().empty())
        base = home() / "Library/Application Support";
#else
    if (const char* data = std::getenv("XDG_CONFIG_HOME"); data && *data)
        base = fs::u8path(data);
    else if (!home().empty())
        base = home() / ".config";
#endif
    return base.empty() ? base : base / fs::u8path(manifest::vendor);
}

// Where a store key lives: a file of this plugin, or with "@file" and "@folder/file" one that all
// of the vendor's plugins share. Empty for a name that is no plain file name.
fs::path storeFile(const std::string& key)
{
    fs::path base = vendorFolder();
    if (base.empty() || key.empty())
        return {};
    if (key[0] != '@') {
        if (!userpresets::validName(key))
            return {};
        if (!std::getenv("HAFEN_DATA_DIR"))
            base /= fs::u8path(manifest::name);
        return base / fs::u8path(key);
    }
    const auto slash = key.find('/');
    const std::string first = key.substr(1, slash == std::string::npos ? slash : slash - 1);
    const std::string second = slash == std::string::npos ? "" : key.substr(slash + 1);
    if (!userpresets::validName(first) || (slash != std::string::npos && !userpresets::validName(second)))
        return {};
    return second.empty() ? base / fs::u8path(first) : base / fs::u8path(first) / fs::u8path(second);
}

bool write(const fs::path& file, const std::string& bytes)
{
    std::error_code error;
    fs::create_directories(file.parent_path(), error);
    fs::path part = file;
    part += ".part";
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        if (!out.write(bytes.data(), static_cast<std::streamsize>(bytes.size())))
            return false;
    }
    fs::rename(part, file, error);
    return !error;
}

std::string quote(const std::string& text)
{
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\')
            out += '\\';
        if (static_cast<unsigned char>(c) >= 0x20)
            out += c;
    }
    return out + '"';
}

// Only web addresses without anything a shell could read as more than that.
bool open(const std::string& url)
{
    if (url.rfind("https://", 0) != 0 || url.size() > 2000 || url.find_first_of(" \"'\\`<>\n\r\t") != std::string::npos)
        return false;
#ifdef _WIN32
    const int length = MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(length), 0);
    MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, wide.data(), length);
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
#else
#ifdef __APPLE__
    const char* program = "/usr/bin/open";
#else
    const char* program = "xdg-open";
#endif
    char* const args[] { const_cast<char*>(program), const_cast<char*>(url.c_str()), nullptr };
    pid_t child = 0;
    if (posix_spawnp(&child, program, nullptr, nullptr, args, environ) != 0)
        return false;
    int status = 0;
    waitpid(child, &status, 0); // both return once the browser has the address
    return true;
#endif
}

std::string ok(bool yes) { return yes ? "{\"ok\":true}" : "{\"ok\":false}"; }

// ---- compiling: hafen-compile of the pack, one program for each request -------------------------

constexpr const char* languages[] { "c", "cpp", "rust", "zig", "go", "nim", "d" };
constexpr auto longest = std::chrono::minutes(5);

fs::path pack()
{
    if (const char* dir = std::getenv("HAFEN_COMPILERS"))
        return fs::u8path(dir);
    const fs::path base = vendorFolder();
    return base.empty() ? base : base / "compilers";
}

fs::path compileProgram()
{
#ifdef _WIN32
    const fs::path program = pack() / "hafen-compile.exe";
#else
    const fs::path program = pack() / "hafen-compile";
#endif
    std::error_code error;
    return fs::is_regular_file(program, error) ? program : fs::path();
}

struct Job {
    int id;
    fs::path folder;
    std::chrono::steady_clock::time_point since;
#ifdef _WIN32
    HANDLE process;
#else
    pid_t process;
#endif
};
std::vector<Job> jobs; // the main thread only, as every call from a page

#ifdef _WIN32
bool start(Job& job, const std::vector<fs::path>& command, const fs::path& log)
{
    std::wstring line;
    for (const auto& a : command)
        line += (line.empty() ? L"\"" : L" \"") + a.wstring() + L"\""; // no quotes or \ at an end in these
    SECURITY_ATTRIBUTES inherit { sizeof inherit, nullptr, TRUE };
    const HANDLE out = CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, 0, nullptr);
    if (out == INVALID_HANDLE_VALUE)
        return false;
    STARTUPINFOW info {};
    info.cb = sizeof info;
    info.dwFlags = STARTF_USESTDHANDLES;
    info.hStdOutput = info.hStdError = out;
    PROCESS_INFORMATION process {};
    const bool started = CreateProcessW(command[0].c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
        nullptr, nullptr, &info, &process);
    CloseHandle(out);
    if (!started)
        return false;
    CloseHandle(process.hThread);
    job.process = process.hProcess;
    return true;
}

// True once it has ended; `status` is its exit code then.
bool ended(Job& job, int& status)
{
    if (WaitForSingleObject(job.process, 0) != WAIT_OBJECT_0)
        return false;
    DWORD code = 2;
    GetExitCodeProcess(job.process, &code);
    status = static_cast<int>(code);
    CloseHandle(job.process);
    return true;
}

void stop(Job& job)
{
    TerminateProcess(job.process, 2);
    CloseHandle(job.process);
}
#else
bool start(Job& job, const std::vector<fs::path>& command, const fs::path& log)
{
    std::vector<std::string> words;
    for (const auto& a : command)
        words.push_back(a.string());
    std::vector<char*> args;
    for (auto& word : words)
        args.push_back(word.data());
    args.push_back(nullptr);

    posix_spawn_file_actions_t files;
    posix_spawn_file_actions_init(&files);
    posix_spawn_file_actions_addopen(&files, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&files, 1, log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    posix_spawn_file_actions_adddup2(&files, 1, 2);
    posix_spawnattr_t how;
    posix_spawnattr_init(&how);
    short flags = POSIX_SPAWN_SETPGROUP; // a group of its own: the compilers it starts end with it
#ifdef POSIX_SPAWN_CLOEXEC_DEFAULT
    flags |= POSIX_SPAWN_CLOEXEC_DEFAULT; // none of the host's open files
#endif
    posix_spawnattr_setflags(&how, flags);
    posix_spawnattr_setpgroup(&how, 0);
    const bool started = posix_spawn(&job.process, words[0].c_str(), &files, &how, args.data(), environ) == 0;
    posix_spawn_file_actions_destroy(&files);
    posix_spawnattr_destroy(&how);
    return started;
}

bool ended(Job& job, int& status)
{
    int how = 0;
    const pid_t done = waitpid(job.process, &how, WNOHANG);
    if (done == 0)
        return false;
    // A host that waits for any child can have taken the status: then the module tells.
    status = done == job.process && WIFEXITED(how) ? WEXITSTATUS(how) : -1;
    return true;
}

void stop(Job& job)
{
    kill(-job.process, SIGKILL);
    waitpid(job.process, nullptr, 0);
}
#endif

void discard(const Job& job)
{
    std::error_code error;
    fs::remove_all(job.folder, error);
}

std::string contents(const fs::path& file, std::size_t most)
{
    std::ifstream in(file, std::ios::binary);
    std::string out { std::istreambuf_iterator<char>(in), {} };
    if (out.size() > most)
        out.resize(most);
    return out;
}

std::string refused(const std::string& why) { return "{\"ok\":false,\"error\":" + quote(why) + "}"; }

// "<language> <base64 name> <base64 content> ..."
std::string compile(const std::string& text)
{
    static std::mt19937_64 random { std::random_device {}() };
    static int number = 0;

    std::vector<std::string> words;
    for (std::size_t at = 0; at <= text.size();) {
        const std::size_t end = std::min(text.find(' ', at), text.size());
        words.push_back(text.substr(at, end - at));
        at = end + 1;
    }
    bool known = false;
    for (const char* language : languages)
        known = known || (!words.empty() && words[0] == language);
    const fs::path program = compileProgram();
    if (program.empty())
        return refused("There is no compiler pack in " + pack().u8string());
    if (!known || words.size() < 3 || words.size() % 2 == 0)
        return refused("Nothing to compile.");

    // Jobs that nobody asked about again.
    for (std::size_t i = jobs.size(); i-- > 0;)
        if (std::chrono::steady_clock::now() - jobs[i].since > longest) {
            stop(jobs[i]);
            discard(jobs[i]);
            jobs.erase(jobs.begin() + static_cast<std::ptrdiff_t>(i));
        }
    if (jobs.size() >= 4)
        return refused("Too many compilers are running already.");

    Job job { ++number, fs::temp_directory_path() / ("hafen-job-" + std::to_string(random())),
        std::chrono::steady_clock::now(), {} };
    std::error_code error;
    if (!fs::create_directory(job.folder, error) || !fs::create_directory(job.folder / "source", error))
        return refused("Cannot make a work folder.");
    for (std::size_t i = 1; i + 1 < words.size(); i += 2) {
        const auto name = fromBase64(words[i]), bytes = fromBase64(words[i + 1]);
        if (!name || !bytes || !userpresets::validName(*name)
            || !write(job.folder / "source" / fs::u8path(*name), *bytes)) {
            discard(job);
            return refused("That is no plain file name.");
        }
    }
    const fs::path cache = vendorFolder() / "compile-cache";
    if (!start(job, { program, pack(), words[0], job.folder / "source", job.folder / "out.wasm", "--cache", cache },
            job.folder / "log.txt")) {
        discard(job);
        return refused("The compiler could not be started.");
    }
    jobs.push_back(job);
    return "{\"job\":" + std::to_string(job.id) + "}";
}

std::string result(const std::string& text)
{
    for (auto job = jobs.begin(); job != jobs.end(); ++job) {
        if (std::to_string(job->id) != text)
            continue;
        int status = 2;
        std::string log;
        if (!ended(*job, status)) {
            if (std::chrono::steady_clock::now() - job->since <= longest)
                return "{\"done\":false}";
            stop(*job);
            log = "The compiler took too long and was stopped.\n";
        }
        log += contents(job->folder / "log.txt", 200000);
        std::error_code error;
        const std::string wasm = status == 0 || status == -1 ? contents(job->folder / "out.wasm", 64u << 20) : "";
        std::string answer = "{\"done\":true,\"ok\":" + std::string(wasm.empty() ? "false" : "true") + ",\"log\":\""
            + toBase64(log) + "\",\"wasm\":\"" + toBase64(wasm) + "\"}";
        discard(*job);
        jobs.erase(job);
        return answer;
    }
    return "{\"done\":true,\"ok\":false,\"log\":\"\",\"wasm\":\"\"}";
}

} // namespace

bool fromPage(const std::string& op, const std::string& text, std::string& answer)
{
    const auto space = text.find(' ');
    const std::string first = text.substr(0, space), rest = space == std::string::npos ? "" : text.substr(space + 1);
    if (op == "store-get" || op == "store-set") { // the key is base64: it may hold spaces
        const auto key = fromBase64(first);
        const fs::path file = key ? storeFile(*key) : fs::path();
        if (op == "store-get") {
            answer = "{\"value\":null}";
            if (!file.empty())
                if (std::ifstream in { file, std::ios::binary })
                    answer = "{\"value\":\"" + toBase64({ std::istreambuf_iterator<char>(in), {} }) + "\"}";
            return true;
        }
        const auto value = fromBase64(rest);
        std::error_code error;
        bool done = !file.empty() && value;
        if (done && value->empty())
            fs::remove(file, error);
        else if (done)
            done = write(file, *value);
        answer = ok(done);
    } else if (op == "file-save") {
        const auto name = fromBase64(first), bytes = fromBase64(rest);
        const char* test = std::getenv("HAFEN_DATA_DIR"); // tests leave the user's folders alone
        const fs::path folder = test ? fs::u8path(test) / "Documents"
            : home().empty()         ? fs::path()
                                     : home() / "Documents" / fs::u8path(manifest::vendor);
        fs::path file;
        bool done = name && bytes && !folder.empty() && userpresets::validName(*name);
        if (done) { // never over an earlier file
            const fs::path wanted = fs::u8path(*name);
            std::error_code error;
            file = folder / wanted;
            for (int n = 2; fs::exists(file, error) && n < 1000; ++n)
                file = folder / fs::u8path(wanted.stem().u8string() + " " + std::to_string(n) + wanted.extension().u8string());
            done = write(file, *bytes);
        }
        answer = done ? "{\"ok\":true,\"path\":" + quote(file.u8string()) + "}" : ok(false);
    } else if (op == "open-url") {
        answer = ok(open(text));
    } else if (op == "compilers") {
        answer = "{\"languages\":[";
        if (!compileProgram().empty())
            for (const char* language : languages)
                answer += (answer.back() == '[' ? "" : ",") + quote(language);
        answer += "]}";
    } else if (op == "compile") {
        answer = compile(text);
    } else if (op == "compile-result") {
        answer = result(text);
    } else {
        return false;
    }
    return true;
}

} // namespace hafen::services
