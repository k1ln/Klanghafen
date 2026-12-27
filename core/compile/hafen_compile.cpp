// hafen-compile: turns source code into a plugin module with the compilers of a pack
// (tools/pack.py). Plugins that compile while they run start it as a program of its own, and so can
// a server: the build commands and the sandbox exist once. The commands are those of
// languages/*/language.cmake.
//
//   hafen-compile <pack> <language> <source folder> <out.wasm> [--cache <folder>]
//
// Languages: c, cpp, rust, zig, go, nim, d. The compiler's messages go to stdout and stderr.
// Exit status 0: <out.wasm> is written. 1: the code did not compile. 2: it could not be tried.
//
// The source may come from anywhere, and some languages can run commands or read files while they
// compile. So everything runs in a sandbox that reads the pack and the system, writes its own
// work folder and the cache, and has no network. Where that cannot be had, nothing is compiled.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <string>
#include <system_error>
#include <vector>

#ifndef _WIN32
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#ifdef __linux__
#include <linux/landlock.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#endif
#ifdef _WIN32
#include <windows.h>
#endif

namespace fs = std::filesystem;
using Env = std::map<std::string, std::string>;

namespace {

[[noreturn]] void give_up(const std::string& why)
{
    std::fprintf(stderr, "hafen-compile: %s\n", why.c_str());
    std::exit(2);
}

struct Job {
    fs::path pack, source, out, cache, work;
    Env env;
};

std::string text(const fs::path& p) { return p.u8string(); }

fs::path tool(const Job& job, const char* path)
{
#ifdef _WIN32
    return job.pack / (std::string(path) + ".exe");
#else
    return job.pack / path;
#endif
}

std::string read(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    if (!in)
        give_up("cannot read " + text(file));
    return { std::istreambuf_iterator<char>(in), {} };
}

void write(const fs::path& file, const std::string& bytes)
{
    fs::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    if (!out.write(bytes.data(), static_cast<std::streamsize>(bytes.size())))
        give_up("cannot write " + text(file));
}

// Files of the source folder and below that end in `ending`, in a fixed order.
std::vector<std::string> sources(const fs::path& folder, const char* ending)
{
    std::vector<std::string> found;
    for (const auto& entry : fs::recursive_directory_iterator(folder))
        if (entry.is_regular_file() && entry.path().extension() == ending)
            found.push_back(text(entry.path()));
    std::sort(found.begin(), found.end());
    if (found.empty())
        give_up(std::string("no ") + ending + " file to compile");
    return found;
}

// The one file a language starts from: main.<ending>, else the only one there.
std::string entry(const fs::path& folder, const char* ending)
{
    const fs::path main = folder / (std::string("main") + ending);
    if (fs::is_regular_file(main))
        return text(main);
    const auto all = sources(folder, ending);
    if (all.size() != 1)
        give_up(std::string("name the file to start from main") + ending);
    return all.front();
}

// ---- the sandbox --------------------------------------------------------------------------------

#ifdef __APPLE__
std::string quoted(const fs::path& path)
{
    std::string out = "\"";
    for (const char c : text(path)) {
        if (c == '"' || c == '\\')
            out += '\\';
        out += c;
    }
    return out + '"';
}

// A profile for sandbox-exec. Paths are the real ones: the sandbox does not follow links.
std::string profile(const Job& job)
{
    std::string out = "(version 1)\n(deny default)\n(allow process-fork)\n(allow sysctl*)\n(allow mach-lookup)\n"
                      "(allow ipc-posix*)\n(allow signal (target same-sandbox))\n(allow file-read-metadata)\n";
    out += "(allow process-exec* (subpath " + quoted(job.pack) + ") (subpath " + quoted(job.cache) + "))\n";
    out += "(allow file-map-executable)\n";
    out += "(allow file-read* (literal \"/\") (subpath \"/usr/lib\") (subpath \"/usr/share\") (subpath \"/System\")"
           " (subpath \"/dev\") (subpath \"/private/var/db/timezone\") (literal \"/private/etc/localtime\")"
           " (subpath " + quoted(job.pack) + ") (subpath " + quoted(job.work) + ") (subpath " + quoted(job.cache) + "))\n";
    out += "(allow file-write* (literal \"/dev/null\") (subpath " + quoted(job.work) + ") (subpath "
        + quoted(job.cache) + "))\n";
    return out;
}
#endif

#ifdef __linux__
// Landlock: the kernel lets this process and its children only use the folders named here.
int rules(const Job& job)
{
    const int abi = static_cast<int>(syscall(__NR_landlock_create_ruleset, nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION));
    if (abi < 1)
        return -1;
    landlock_ruleset_attr attr {};
    attr.handled_access_fs = (LANDLOCK_ACCESS_FS_MAKE_SYM << 1) - 1; // everything of ABI 1
    // Without this right (ABI 2) no file may be moved from one folder to another, as Zig's cache does.
    // It is granted only where writing is.
    if (abi >= 2)
        attr.handled_access_fs |= 1ULL << 13; // LANDLOCK_ACCESS_FS_REFER
#ifdef LANDLOCK_ACCESS_NET_CONNECT_TCP
    if (abi >= 4)
        attr.handled_access_net = LANDLOCK_ACCESS_NET_CONNECT_TCP | LANDLOCK_ACCESS_NET_BIND_TCP;
#endif
    const int set = static_cast<int>(syscall(__NR_landlock_create_ruleset, &attr, sizeof attr, 0));
    if (set < 0)
        return -1;
    const std::uint64_t reading = LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR;
    const auto allow = [&](const fs::path& path, std::uint64_t access) {
        const int fd = open(path.c_str(), O_PATH | O_CLOEXEC);
        if (fd < 0)
            return;
        landlock_path_beneath_attr beneath {};
        beneath.allowed_access = access;
        beneath.parent_fd = fd;
        syscall(__NR_landlock_add_rule, set, LANDLOCK_RULE_PATH_BENEATH, &beneath, 0);
        close(fd);
    };
    for (const char* system : { "/usr/lib", "/usr/lib64", "/lib", "/lib64", "/etc/ld.so.cache" })
        allow(system, fs::is_directory(system) ? reading : reading & ~std::uint64_t { LANDLOCK_ACCESS_FS_READ_DIR });
    allow("/proc/self", LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR);
    allow("/dev/null", LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE);
    allow("/dev/urandom", LANDLOCK_ACCESS_FS_READ_FILE);
    allow(job.pack, reading);
    allow(job.work, attr.handled_access_fs);
    allow(job.cache, attr.handled_access_fs);
    return set;
}
#endif

// ---- running a compiler -------------------------------------------------------------------------

#ifndef _WIN32
// Runs one command in the sandbox, with only job.env. False if it fails.
bool run(const Job& job, std::vector<std::string> command, const fs::path& in)
{
    std::fflush(nullptr);
#ifdef __APPLE__
    command.insert(command.begin(), { "/usr/bin/sandbox-exec", "-p", profile(job) });
#endif
#ifdef __linux__
    const int set = rules(job);
    if (set < 0)
        give_up("this system cannot sandbox the compiler (no Landlock), so it is not run");
#endif
    std::vector<std::string> variables;
    for (const auto& [name, value] : job.env)
        variables.push_back(name + "=" + value);
    std::vector<char*> args, environment;
    for (auto& a : command)
        args.push_back(a.data());
    for (auto& v : variables)
        environment.push_back(v.data());
    args.push_back(nullptr);
    environment.push_back(nullptr);

    const pid_t child = fork();
    if (child < 0)
        give_up("cannot start the compiler");
    if (child == 0) {
        if (chdir(in.c_str()))
            _exit(126);
#ifdef __linux__
        if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) || syscall(__NR_landlock_restrict_self, set, 0))
            _exit(126);
#endif
        execve(args[0], args.data(), environment.data());
        _exit(127);
    }
#ifdef __linux__
    close(set);
#endif
    int status = 0;
    if (waitpid(child, &status, 0) != child)
        return false;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
#else
std::wstring wide(const std::string& s)
{
    const int length = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(length), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), length);
    return out;
}

// CommandLineToArgvW's rules, backwards.
std::wstring quoted(const std::wstring& argument)
{
    std::wstring out = L"\"";
    std::size_t slashes = 0;
    for (const wchar_t c : argument) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        out.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        slashes = 0;
        out += c;
    }
    out.append(slashes * 2, L'\\');
    return out + L'"';
}

// Windows has no sandbox here. A compiler that needs no program of its own is kept from starting
// one (Nim, which can otherwise run commands while it compiles).
bool run(const Job& job, std::vector<std::string> command, const fs::path& in, bool may_start_programs)
{
    std::fflush(nullptr);
    std::wstring line, variables;
    for (const auto& a : command)
        line += (line.empty() ? L"" : L" ") + quoted(wide(a));
    for (const auto& [name, value] : job.env)
        variables += wide(name + "=" + value) + L'\0';
    variables += L'\0';

    STARTUPINFOEXW start {};
    start.StartupInfo.cb = sizeof start;
    start.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    start.StartupInfo.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    start.StartupInfo.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    std::vector<char> attributes(size);
    start.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
    DWORD policy = PROCESS_CREATION_CHILD_PROCESS_RESTRICTED;
    if (!InitializeProcThreadAttributeList(start.lpAttributeList, 1, 0, &size)
        || (!may_start_programs && !UpdateProcThreadAttribute(start.lpAttributeList, 0,
                PROC_THREAD_ATTRIBUTE_CHILD_PROCESS_POLICY, &policy, sizeof policy, nullptr, nullptr)))
        give_up("cannot restrict the compiler, so it is not run");
    PROCESS_INFORMATION process {};
    if (!CreateProcessW(wide(command[0]).c_str(), line.data(), nullptr, nullptr, TRUE,
            EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT, variables.data(), in.wstring().c_str(),
            &start.StartupInfo, &process))
        give_up("cannot start " + command[0]);
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD status = 1;
    GetExitCodeProcess(process.hProcess, &status);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    DeleteProcThreadAttributeList(start.lpAttributeList);
    return status == 0;
}
#endif

#ifdef _WIN32
#define RUN(job, command, in) run(job, command, in, true)
#define RUN_ALONE(job, command, in) run(job, command, in, false)
#else
#define RUN(job, command, in) run(job, command, in)
#define RUN_ALONE(job, command, in) run(job, command, in)
#endif

// ---- the languages ------------------------------------------------------------------------------

// C, C++, and what D and Nim make, are compiled file by file and then linked with the C library that
// the pack carries, already built (tools/pack.py). Left to itself `zig cc` builds it from source the
// first time, which takes minutes on a small server.
std::vector<std::string> zig_flags(const Job& job, const char* driver)
{
    return { text(tool(job, "zig/zig")), driver, "-target", "wasm32-wasi", "-O3", "-msimd128",
        "-mexec-model=reactor" };
}

// Compiles each file, all of them, so that every file's errors are told.
bool objects(const Job& job, const char* driver, const std::vector<std::string>& flags,
    const std::vector<std::string>& files, const fs::path& in, std::vector<std::string>& made)
{
    bool ok = true;
    for (const auto& file : files) {
        auto command = zig_flags(job, driver);
        command.insert(command.end(), flags.begin(), flags.end());
        // Named after its file, which is what a linker's message then says. A folder each: two may be called alike.
        const fs::path folder = job.work / ("object-" + std::to_string(made.size()));
        fs::create_directories(folder);
        const fs::path object = folder / (fs::u8path(file).stem().u8string() + ".o");
        made.push_back(text(object.lexically_relative(job.work))); // the linker runs there
        command.insert(command.end(), { "-c", "-o", text(object), file });
        ok = RUN(job, command, in) && ok;
    }
    return ok;
}

// What `zig cc` would pass its linker, with the libraries named: `c` or `cpp`.
bool link(const Job& job, const std::string& kind, const std::vector<std::string>& made,
    const std::vector<std::string>& more = {})
{
    const fs::path libraries = job.pack / "sysroot" / kind;
    std::vector<std::string> command { text(tool(job, "zig/zig")), "wasm-ld", "--error-limit=0", "--export-memory",
        "-s", "--stack-first", "--no-entry", "-z", "stack-size=65536", "--build-id=none", "-o",
        text(job.work / "out.wasm") };
    command.insert(command.end(), more.begin(), more.end());
    const auto add = [&](const char* name) {
        if (!fs::is_regular_file(libraries / name))
            give_up("the compiler pack is incomplete or too old: it has no sysroot/" + kind + "/" + name);
        command.push_back(text(libraries / name));
    };
    for (const char* name : { "crt1-reactor.o", "libc.a", "libzigc.a" })
        add(name);
    if (kind == "cpp")
        for (const char* name : { "libc++.a", "libc++abi.a" })
            add(name);
    command.insert(command.end(), made.begin(), made.end());
    add("libcompiler_rt.a");
    return RUN(job, command, job.work);
}

bool c_or_cpp(const Job& job, bool cpp)
{
    std::vector<std::string> flags { "-I", text(job.pack / "lib"), "-I", text(job.pack / "lib/c") };
    if (cpp)
        flags.insert(flags.end(), { "-std=c++20", "-fno-exceptions", "-fno-rtti", "-I", text(job.pack / "lib/cpp") });
    std::vector<std::string> made;
    return objects(job, cpp ? "c++" : "cc", flags, sources(job.source, cpp ? ".cpp" : ".c"), job.source, made)
        && link(job, cpp ? "cpp" : "c", made);
}

bool zig(const Job& job)
{
    return RUN(job,
        (std::vector<std::string> { text(tool(job, "zig/zig")), "build-exe", "-target", "wasm32-freestanding",
            "-mcpu=generic+simd128",
            "-fno-entry", "-rdynamic", "-O", "ReleaseFast", "-fstrip", "-femit-bin=" + text(job.work / "out.wasm"),
            "--dep", "hafen", "-Mroot=" + entry(job.source, ".zig"),
            "-Mhafen=" + text(job.pack / "lib/zig/hafen.zig") }),
        job.work);
}

bool rust(const Job& job)
{
    const std::vector<std::string> common { text(tool(job, "rust/bin/rustc")), "--edition", "2021", "--target",
        "wasm32-unknown-unknown", "-C", "opt-level=3", "-C", "panic=abort", "-C", "target-feature=+simd128",
        "--color", "never" };
    auto library = common;
    library.insert(library.end(), { "--crate-type", "rlib", "--crate-name", "hafen_dsp", "-A", "warnings", "-o",
        text(job.work / "libhafen_dsp.rlib"), text(job.pack / "lib/rust/src/lib.rs") });
    if (!RUN(job, library, job.work))
        return false;
    const fs::path lib = job.source / "src/lib.rs";
    auto module = common;
    module.insert(module.end(), { "--crate-type", "cdylib", "--crate-name", "plugin", "-C", "lto=fat", "-C",
        "codegen-units=1", "-C", "strip=symbols", "--extern", "hafen_dsp=" + text(job.work / "libhafen_dsp.rlib"),
        "-o", text(job.work / "out.wasm"), fs::is_regular_file(lib) ? text(lib) : entry(job.source, ".rs") });
    return RUN(job, module, job.source);
}

bool d(const Job& job)
{
    const fs::path object = job.work / "plugin.o";
    std::vector<std::string> compile { text(tool(job, "ldc/bin/ldc2")), "-mtriple=wasm32-wasi",
        "-mattr=+simd128", "-betterC", "-O3",
        "-release", "-checkaction=halt", "-c", "-I=" + text(job.pack / "lib/d"), "-of=" + text(object) };
    for (const auto& f : sources(job.source, ".d"))
        compile.push_back(f);
    compile.push_back(text(job.pack / "lib/d/hafen.d"));
    return RUN(job, compile, job.source) && link(job, "c", { text(object) });
}

bool nim(const Job& job)
{
    const fs::path generated = job.work / "nimcache";
    // Nim code can read and write files while it compiles, so this step does not get the cache that
    // outlives the compile: on a server it would let one user change what another one gets.
    Job alone = job;
    alone.cache = job.work / "nim-cache";
    fs::create_directories(alone.cache);
    alone.env["XDG_CACHE_HOME"] = text(alone.cache);
    alone.env["ZIG_GLOBAL_CACHE_DIR"] = text(alone.cache / "zig");
    if (!RUN_ALONE(alone,
            (std::vector<std::string> { text(tool(job, "nim/bin/nim")), "c", "--compileOnly", "--hints:off",
                "--skipUserCfg", "--skipParentCfg", "--skipProjCfg", "--cpu:wasm32", "--os:any", "--cc:clang",
                "--mm:arc", "--threads:off", "--noMain:on", "-d:danger", "-d:useMalloc", "-d:noSignalHandler",
                "--panics:on", "--colors:off", "--path:" + text(job.pack / "lib/nim"),
                "--nimcache:" + text(generated), entry(job.source, ".nim") }),
            job.source))
        return false;
    const auto files = sources(generated, ".c");
    std::string code;
    for (const auto& f : files)
        code += read(f);
    // The functions of core/hafen_dsp.h that the module has. The linker must be told each by name.
    std::vector<std::string> exports;
    for (const char* name : { "prepare", "input", "output", "set_param", "process", "reset", "note_on", "note_off",
             "note_expression", "midi", "midi_out", "transport", "set_offline", "latency", "tail", "display" })
        if (code.find(std::string(", hafen_") + name + ")") != std::string::npos)
            exports.push_back(std::string("--export=hafen_") + name);
    std::vector<std::string> made;
    return objects(job, "cc", { "-I", text(job.pack / "nim/lib") }, files, job.work, made)
        && link(job, "c", made, exports);
}

// ---- a module's sections, for what TinyGo leaves to do and what no module may have ---------------

bool number(const std::string& bytes, std::size_t& at, std::uint32_t& out)
{
    out = 0;
    for (int shift = 0; shift < 35 && at < bytes.size(); shift += 7) {
        const auto byte = static_cast<unsigned char>(bytes[at++]);
        out |= static_cast<std::uint32_t>(byte & 0x7f) << shift;
        if (!(byte & 0x80))
            return true;
    }
    return false;
}

struct Section {
    int id;
    std::size_t from, body, end; // where it starts, its content starts and it ends
};

std::vector<Section> sections(const std::string& wasm)
{
    std::vector<Section> out;
    if (wasm.compare(0, 4, "\0asm", 4) != 0)
        give_up("the compiler did not write a module");
    for (std::size_t at = 8; at < wasm.size();) {
        Section s { static_cast<unsigned char>(wasm[at]), at, 0, 0 };
        std::uint32_t size = 0;
        if (!number(wasm, ++at, size) || size > wasm.size() - at)
            give_up("the module is cut short");
        s.body = at;
        s.end = at += size;
        out.push_back(s);
    }
    return out;
}

// TinyGo's runtime wants _initialize called first. Hosts only call the functions of
// core/hafen_dsp.h, so it becomes the module's start function, which runs when it is loaded.
std::string with_start(const std::string& wasm)
{
    const auto all = sections(wasm);
    std::uint32_t function = 0, count = 0;
    bool found = false;
    std::size_t where = wasm.size();
    for (const auto& s : all) {
        if (s.id == 8)
            give_up("the module has a start function already");
        if (s.id >= 9 && s.id <= 12 && where == wasm.size())
            where = s.from; // the start section comes before these
        if (s.id != 7)
            continue;
        std::size_t at = s.body;
        number(wasm, at, count);
        for (std::uint32_t i = 0; i < count && at < s.end; ++i) {
            std::uint32_t length = 0, index = 0;
            number(wasm, at, length);
            const std::string name = wasm.substr(at, length);
            at += length;
            const int kind = static_cast<unsigned char>(wasm[at++]);
            number(wasm, at, index);
            if (kind == 0 && name == "_initialize")
                function = index, found = true;
        }
    }
    if (!found)
        give_up("the module has no _initialize");
    std::string index;
    do {
        index += static_cast<char>((function & 0x7f) | (function > 0x7f ? 0x80 : 0));
        function >>= 7;
    } while (function);
    const std::string start = std::string(1, 8) + static_cast<char>(index.size()) + index;
    return wasm.substr(0, where) + start + wasm.substr(where);
}

bool go(const Job& job)
{
    // TinyGo builds a package: the plugin's files, libm.go, and the library as "hafen" below it.
    const fs::path package = job.work / "package";
    for (const auto& entry : fs::recursive_directory_iterator(job.source)) {
        const auto name = entry.path().filename().string();
        if (entry.is_regular_file() && (entry.path().extension() == ".go" || name == "go.mod"))
            write(package / fs::relative(entry.path(), job.source), read(entry.path()));
    }
    write(package / "hafen_libm.go", read(job.pack / "lib/go/libm.go"));
    if (!fs::exists(job.source / "hafen"))
        write(package / "hafen/hafen.go", read(job.pack / "lib/go/hafen.go"));
    if (!fs::exists(package / "go.mod"))
        write(package / "go.mod", "module hafenplugin\n\ngo 1.26\n");

    Job inside = job;
    inside.env["GOROOT"] = text(job.pack / "go");
    inside.env["TINYGOROOT"] = text(job.pack / "tinygo");
    inside.env["GOTOOLCHAIN"] = "local"; // never download another Go
    inside.env["GOFLAGS"] = "-mod=mod";
    inside.env["GOPROXY"] = "off";
    inside.env["GOENV"] = "off";
    inside.env["GOTELEMETRY"] = "off";
    inside.env["CGO_ENABLED"] = "0";
    inside.env["GOPATH"] = text(job.cache / "go");
    inside.env["GOCACHE"] = text(job.cache / "go-cache");
    inside.env["WASMOPT"] = text(tool(job, "binaryen/bin/wasm-opt"));
#ifdef _WIN32
    inside.env["PATH"] = text(job.pack / "go/bin") + ";" + inside.env["PATH"];
#else
    inside.env["PATH"] = text(job.pack / "go/bin");
#endif
    const fs::path made = job.work / "go.wasm";
    if (!RUN(inside,
            (std::vector<std::string> { text(tool(job, "tinygo/bin/tinygo")), "build", "-target=wasm-unknown", "-opt=2",
                "-no-debug", "-panic=trap", "-o", text(made), "." }),
            package))
        return false;
    write(job.work / "out.wasm", with_start(read(made)));
    return true;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc != 5 && !(argc == 7 && std::string(argv[5]) == "--cache"))
        give_up("usage: hafen-compile <pack> <language> <source folder> <out.wasm> [--cache <folder>]");
    try {
        std::error_code error;
        Job job;
        job.pack = fs::canonical(fs::u8path(argv[1]), error);
        if (error)
            give_up("there is no compiler pack at " + std::string(argv[1]));
        const std::string language = argv[2];
        job.source = fs::canonical(fs::u8path(argv[3]), error);
        if (error || !fs::is_directory(job.source))
            give_up("there is no source folder " + std::string(argv[3]));
        job.out = fs::absolute(fs::u8path(argv[4]));

        // A work folder of its own, and a cache that stays for the next time.
        std::random_device random;
        const fs::path temp = fs::temp_directory_path() / ("hafen-compile-" + std::to_string(random()));
        if (!fs::create_directory(temp))
            give_up("cannot make a work folder");
        job.work = fs::canonical(temp);
        struct Clean {
            fs::path folder;
            ~Clean()
            {
                std::error_code ignored;
                fs::remove_all(folder, ignored);
            }
        } clean { job.work };
        const fs::path cache = argc == 7 ? fs::u8path(argv[6]) : job.work / "cache";
        fs::create_directories(cache);
        job.cache = fs::canonical(cache);

        // The source is copied, so the sandbox needs no way to the folder it came from.
        fs::copy(job.source, job.work / "source", fs::copy_options::recursive);
        job.source = job.work / "source";

        // Nothing of the caller's environment reaches a compiler: it may hold keys.
        fs::create_directories(job.work / "home");
        job.env = { { "HOME", text(job.work / "home") }, { "TMPDIR", text(job.work) },
            { "ZIG_GLOBAL_CACHE_DIR", text(job.cache / "zig") }, { "ZIG_LOCAL_CACHE_DIR", text(job.work / "zig") },
            { "XDG_CACHE_HOME", text(job.cache) } };
#ifdef _WIN32
        job.env["TEMP"] = job.env["TMP"] = text(job.work);
        job.env["USERPROFILE"] = job.env["LOCALAPPDATA"] = text(job.work / "home");
        for (const char* name : { "SystemRoot", "PATH", "ComSpec", "PATHEXT" })
            if (const char* value = std::getenv(name))
                job.env[name] = value;
#endif

        bool ok = false;
        if (language == "c") ok = c_or_cpp(job, false);
        else if (language == "cpp") ok = c_or_cpp(job, true);
        else if (language == "zig") ok = zig(job);
        else if (language == "rust") ok = rust(job);
        else if (language == "d") ok = d(job);
        else if (language == "nim") ok = nim(job);
        else if (language == "go") ok = go(job);
        else give_up("no such language: " + language);
        if (!ok)
            return 1;

        const std::string wasm = read(job.work / "out.wasm");
        for (const auto& s : sections(wasm)) {
            std::size_t at = s.body;
            std::uint32_t count = 0;
            if (s.id == 2 && number(wasm, at, count) && count) {
                std::fprintf(stderr, "The module asks its host for functions (imports). A plugin's code cannot: "
                                     "it may only use what is compiled into it.\n");
                return 1;
            }
        }
        write(job.out, wasm);
        return 0;
    } catch (const std::exception& e) {
        give_up(e.what());
    }
}
