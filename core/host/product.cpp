#include "product.h"

#ifndef __wasm__

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <stdexcept>
#include <system_error>
#include <vector>

#include "plugin_manifest.h" // generated
#include "services.h"

namespace hafen::product {
namespace {

namespace fs = std::filesystem;

// The bundle this plugin is, or the file itself where a plugin is a single one.
fs::path ownBundle()
{
    const fs::path own = services::ownFile();
    std::error_code error;
    for (fs::path at = own.parent_path(); at != at.parent_path(); at = at.parent_path()) {
        const auto ending = at.extension();
        if ((ending == ".vst3" || ending == ".component" || ending == ".clap") && fs::is_directory(at, error))
            return at;
    }
    return own;
}

std::string read(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    return { std::istreambuf_iterator<char>(in), {} };
}

bool write(const fs::path& file, const std::string& bytes)
{
    std::error_code error;
    fs::create_directories(file.parent_path(), error);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    return out.good();
}

std::string quote(const std::string& text)
{
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\')
            out += '\\';
        if (c == '\n')
            out += "\\n";
        else if (static_cast<unsigned char>(c) >= 0x20)
            out += c;
    }
    return out + '"';
}

// A name that can be a file's on every system, of at most 48 bytes.
std::string fileName(const std::string& name)
{
    std::string out;
    for (const char c : name)
        if (static_cast<unsigned char>(c) >= 0x20)
            out += std::string("/\\:*?\"<>|").find(c) == std::string::npos ? c : '_';
    if (out.size() > 48) {
        std::size_t end = 48;
        while (end > 0 && (static_cast<unsigned char>(out[end]) & 0xc0) == 0x80) // not inside a letter
            --end;
        out.resize(end);
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.'))
        out.pop_back();
    while (!out.empty() && (out.front() == ' ' || out.front() == '.'))
        out.erase(out.begin());
    return out;
}

std::uint32_t hash(const std::string& text)
{
    std::uint32_t h = 2166136261u;
    for (const char c : text)
        h = (h ^ static_cast<unsigned char>(c)) * 16777619u;
    return h;
}

std::string slug(const std::string& text)
{
    std::string out;
    for (const char c : text)
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
            out += c;
        else if (c >= 'A' && c <= 'Z')
            out += static_cast<char>(c - 'A' + 'a');
    return out.empty() ? std::to_string(hash(text)) : out;
}

// An Audio Unit's four letters. A capital first: Apple keeps the all-lowercase ones.
std::string auCode(const std::string& id)
{
    static const char all[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
    std::uint32_t h = hash(id);
    std::string code { all[h % 26] };
    for (h /= 26; code.size() < 4; h /= 62)
        code += all[h % 62];
    return code;
}

// Everything but the compilers, which a product does not need, and the old signature.
void copyTree(const fs::path& from, const fs::path& to)
{
    if (fs::is_symlink(from))
        return fs::copy_symlink(from, to);
    if (!fs::is_directory(from)) {
        fs::copy_file(from, to);
        return;
    }
    fs::create_directories(to);
    for (const auto& entry : fs::directory_iterator(from)) {
        const auto name = entry.path().filename();
        if (name != "compilers" && name != "_CodeSignature" && name != "product.txt" && name != "product.state")
            copyTree(entry.path(), to / name);
    }
}

#ifdef __APPLE__
void plist(const fs::path& file, const std::string& key, const std::string& value)
{
    std::string said;
    if (!services::run({ "/usr/bin/plutil", "-replace", key, "-string", value, file }, said))
        throw std::runtime_error("the copy's Info.plist could not be changed: " + said);
}

// The Developer ID in the keychain, or "-": signed for this Mac only.
std::string signer()
{
    std::string said;
    services::run({ "/usr/bin/security", "find-identity", "-v", "-p", "codesigning" }, said);
    const auto at = said.find("\"Developer ID Application");
    if (at == std::string::npos)
        return "-";
    return said.substr(at + 1, said.find('"', at + 1) - at - 1);
}
#endif

// One format: the copy, its names, its files and its signature.
void make(const fs::path& from, const fs::path& to, const std::string& file, const Identity& as,
          const std::string& state, [[maybe_unused]] const std::string& sign)
{
    if (!fs::is_directory(from))
        throw std::runtime_error("a plugin that is a single file cannot be copied yet: use the VST3");
    copyTree(from, to);
    const std::string was = from.stem().u8string();
    fs::path program;
    for (const auto& folder : fs::directory_iterator(to / "Contents"))
        for (const char* ending : { "", ".vst3", ".so", ".clap" }) {
            const fs::path at = folder.path() / fs::u8path(was + ending);
            if (program.empty() && fs::is_regular_file(at))
                program = at;
        }
    if (program.empty())
        throw std::runtime_error("the program inside " + from.filename().u8string() + " was not found");
    fs::rename(program, program.parent_path() / fs::u8path(file + program.extension().u8string()));

    if (!write(to / "Contents" / "Resources" / "product.txt", as.id + "\n" + as.name + "\n" + as.vendor + "\n")
        || !write(to / "Contents" / "Resources" / "product.state", state))
        throw std::runtime_error("the copy could not be written");
#ifdef __APPLE__
    const fs::path info = to / "Contents" / "Info.plist";
    plist(info, "CFBundleExecutable", file);
    plist(info, "CFBundleName", as.name);
    plist(info, "CFBundleIdentifier", as.id + "." + to.extension().u8string().substr(1));
    if (to.extension() == ".component") {
        plist(info, "AudioComponents.0.name", as.vendor + ": " + as.name);
        plist(info, "AudioComponents.0.description", as.name);
        plist(info, "AudioComponents.0.subtype", auCode(as.id));
    }
    std::string said;
    if (!services::run({ "/usr/bin/codesign", "--force", "--sign", sign, "--options", "runtime",
                           "--timestamp=none", to }, said))
        throw std::runtime_error("signing failed: " + said);
#endif
}

struct Job {
    int id;
    std::future<std::string> answer;
};
std::vector<Job> jobs; // the main thread only, as every call from a page

std::string answer(bool ok, const std::string& message)
{
    return std::string("{\"done\":true,\"ok\":") + (ok ? "true" : "false") + ",\"message\":" + quote(message) + "}";
}

std::string build(fs::path own, Identity as, std::string file, std::string state)
{
    const char* test = std::getenv("HAFEN_DATA_DIR"); // tests leave the user's folders alone
    const fs::path home = services::home();
    std::error_code error;
    fs::path base = test ? fs::u8path(test) / "Exports"
        : fs::is_directory(home / "Desktop", error) ? home / "Desktop" : home / "Documents";
    fs::path folder = base / fs::u8path(file);
    for (int n = 2; fs::exists(folder, error) && n < 1000; ++n) // never over an earlier one
        folder = base / fs::u8path(file + " " + std::to_string(n));

    std::string made;
    try {
        fs::create_directories(folder);
#ifdef __APPLE__
        const std::string sign = signer();
#else
        const std::string sign;
#endif
        // This format, and the same plugin's other ones: beside it, or where they are installed.
        std::vector<fs::path> places { own.parent_path() };
#ifdef __APPLE__
        if (!test)
            for (const fs::path& root : { home / "Library/Audio/Plug-Ins", fs::path("/Library/Audio/Plug-Ins") })
                for (const char* kind : { "VST3", "Components", "CLAP" })
                    places.push_back(root / kind);
#endif
        for (const char* ending : { ".vst3", ".component", ".clap" }) {
            fs::path from = own.extension() == ending ? own : fs::path();
            for (const auto& place : places) {
                const fs::path there = place / fs::u8path(own.stem().u8string() + ending);
                if (from.empty() && fs::is_directory(there, error))
                    from = there;
            }
            if (from.empty())
                continue;
            const fs::path to = folder / fs::u8path(file + ending);
            make(from, to, file, as, state, sign);
            made += (made.empty() ? "" : ", ") + to.filename().u8string();
        }
        if (made.empty())
            throw std::runtime_error("no installed plugin was found to copy");
        std::string note;
#ifdef __APPLE__
        note = sign == "-" ? "\nSigned for this Mac only: there is no Developer ID certificate in your keychain."
                           : "\nSigned with your Developer ID, not notarized: other Macs ask before they open it.";
#endif
        return answer(true, "Exported " + made + " to " + folder.u8string() + note);
    } catch (const std::exception& e) {
        fs::remove_all(folder, error); // never a half-made plugin for a DAW to find
        return answer(false, std::string("Export failed: ") + e.what());
    }
}

} // namespace

const Identity* identity()
{
    static const Identity own = [] {
        Identity as;
        const fs::path bundle = ownBundle();
        std::ifstream in(bundle / "Contents" / "Resources" / "product.txt");
        std::getline(in, as.id);
        std::getline(in, as.name);
        std::getline(in, as.vendor);
        return as;
    }();
    return own.id.empty() || own.name.empty() ? nullptr : &own;
}

std::string state()
{
    return identity() ? read(ownBundle() / "Contents" / "Resources" / "product.state") : std::string();
}

std::string start(const std::string& name, const std::string& vendor, std::string state)
{
    const std::string file = fileName(name);
    if (file.empty())
        return "{\"error\":\"Give the plugin a name.\"}";
    Identity as;
    as.name = file;
    as.vendor = fileName(vendor).empty() ? std::string(manifest::vendor) : fileName(vendor);
    as.id = "product." + slug(as.vendor) + "." + slug(as.name);
    static int last = 0;
    jobs.push_back({ ++last, std::async(std::launch::async, build, ownBundle(), as, file, std::move(state)) });
    return "{\"job\":" + std::to_string(last) + "}";
}

std::string result(int id)
{
    for (auto job = jobs.begin(); job != jobs.end(); ++job) {
        if (job->id != id)
            continue;
        if (job->answer.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return "{\"done\":false}";
        std::string said = job->answer.get();
        jobs.erase(job);
        return said;
    }
    return answer(false, "There is no such export.");
}

} // namespace hafen::product

#else

namespace hafen::product {
const Identity* identity() { return nullptr; }
std::string state() { return {}; }
std::string start(const std::string&, const std::string&, std::string) { return "{}"; }
std::string result(int) { return "{\"done\":true,\"ok\":false}"; }
} // namespace hafen::product

#endif
