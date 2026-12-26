#include "product.h"

#ifndef __wasm__

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <system_error>
#include <algorithm>
#include <cstring>
#include <vector>

#include "dialog.h"
#include "plugin_manifest.h" // generated
#include "services.h"
#ifdef HAFEN_EXPORT_LV2
#include "export_lv2.h" // generated: the LV2 description, with places to fill
#endif
#ifdef HAFEN_EXPORT_LOADER
#include "export_loader.h" // generated: the program of a standalone app (Windows, Linux)
#endif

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
        if ((ending == ".vst3" || ending == ".component" || ending == ".clap" || ending == ".lv2")
            && fs::is_directory(at, error))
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

// A plugin that is a single file (a .clap on Windows and Linux) carries who it is at its end:
// the text, the state, both lengths and this.
constexpr char mark[] = "HAFENPRD";

struct Carried {
    std::string identity, state;
};

Carried carried()
{
    Carried found;
    const fs::path own = ownBundle();
    std::error_code error;
    if (fs::is_directory(own, error)) {
        const fs::path resources = own / "Contents" / "Resources";
        found.identity = read(resources / "product.txt");
        found.state = read(resources / "product.state");
        return found;
    }
    std::ifstream in(own, std::ios::binary | std::ios::ate);
    const auto size = static_cast<std::int64_t>(in.tellg());
    std::uint64_t lengths[2] {};
    char end[8] {};
    if (size < 24 || !in.seekg(size - 24).read(reinterpret_cast<char*>(lengths), 16) || !in.read(end, 8)
        || std::memcmp(end, mark, 8) || lengths[0] > 4096 || lengths[1] > static_cast<std::uint64_t>(size))
        return found;
    found.identity.resize(lengths[0]);
    found.state.resize(lengths[1]);
    in.seekg(size - 24 - static_cast<std::int64_t>(lengths[0] + lengths[1]));
    in.read(found.identity.data(), static_cast<std::streamsize>(lengths[0]));
    in.read(found.state.data(), static_cast<std::streamsize>(lengths[1]));
    return in ? found : Carried {};
}

// What is exported, and as what.
struct Order {
    fs::path own; // this plugin's bundle, or its file
    Identity as;
    std::string file, state, notary;
    std::vector<std::string> knobs; // the names of the host's parameters
    std::vector<double> values;     // and where they stand, 0..1
    std::string formats;            // the ones to make, with commas between; empty: all
    bool wants(const std::string& format) const
    {
        return formats.empty() || ("," + formats + ",").find("," + format + ",") != std::string::npos;
    }
};

std::string identityText(const Identity& as) { return as.id + "\n" + as.name + "\n" + as.vendor + "\n"; }

void need(bool done, const std::string& what)
{
    if (!done)
        throw std::runtime_error(what + " could not be written");
}

void copyProgram(const fs::path& to)
{
    fs::create_directories(to.parent_path());
    fs::copy_file(services::ownFile(), to);
    fs::permissions(to, fs::perms::owner_write | fs::perms::owner_exec, fs::perm_options::add);
}

// What lies in this plugin's Resources, but for what a product does not need.
void copyResources(const Order& order, const fs::path& to)
{
    const fs::path from = order.own / "Contents" / "Resources";
    std::error_code error;
    fs::create_directories(to);
    if (!fs::is_directory(order.own, error) || !fs::is_directory(from, error))
        return;
    for (const auto& entry : fs::directory_iterator(from)) {
        const auto name = entry.path().filename();
        if (name != "compilers" && name != "formats" && name != "product.txt" && name != "product.state")
            fs::copy(entry.path(), to / name, fs::copy_options::recursive | fs::copy_options::copy_symlinks);
    }
}

// Who the copy is, in the Resources of a bundle.
void writeIdentity(const Order& order, const fs::path& resources)
{
    need(write(resources / "product.txt", identityText(order.as))
             && write(resources / "product.state", order.state),
        "the product's files");
}

#if !defined(__APPLE__)
void singleFile(const Order& order, const fs::path& to)
{
    copyProgram(to);
    std::ofstream out(to, std::ios::binary | std::ios::app);
    const std::string identity = identityText(order.as);
    const std::uint64_t lengths[2] { identity.size(), order.state.size() };
    out.write(identity.data(), static_cast<std::streamsize>(identity.size()));
    out.write(order.state.data(), static_cast<std::streamsize>(order.state.size()));
    out.write(reinterpret_cast<const char*>(lengths), 16);
    out.write(mark, 8);
    need(out.good(), to.filename().u8string());
}
#endif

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

struct Signing {
    std::string identity;
    bool stamped; // with Apple's time stamp, which notarizing needs and the internet gives
};

void sign(const fs::path& what, Signing& signing, const fs::path& entitlements = {})
{
    std::vector<fs::path> command { "/usr/bin/codesign", "--force", "--sign", signing.identity, "--options",
        "runtime" };
    if (!entitlements.empty())
        command.insert(command.end(), { "--entitlements", entitlements });
    std::string said;
    const auto with = [&](const char* stamp) {
        auto all = command;
        all.push_back(stamp);
        all.push_back(what);
        return services::run(all, said);
    };
    signing.stamped = signing.stamped && with("--timestamp");
    if (!signing.stamped && !with("--timestamp=none"))
        throw std::runtime_error("signing failed: " + said);
}

// One bundle: the program, the Info.plist of its kind with the copy's names, and the Resources.
void bundle(const Order& order, const fs::path& to, const std::string& kind, const std::string& program,
    Signing& signing)
{
    const fs::path templates = order.own / "Contents" / "Resources" / "formats";
    const fs::path contents = to / "Contents", info = contents / "Info.plist";
    copyProgram(contents / "MacOS" / fs::u8path(program));
    copyResources(order, contents / "Resources");
    writeIdentity(order, contents / "Resources");
    need(write(contents / "PkgInfo", "BNDL????"), "PkgInfo");
    fs::copy_file(templates / (kind + ".plist"), info);
    plist(info, "CFBundleExecutable", program);
    plist(info, "CFBundleName", order.as.name);
    plist(info, "CFBundleIdentifier", order.as.id + "." + kind);
    if (kind == "component") {
        plist(info, "AudioComponents.0.name", order.as.vendor + ": " + order.as.name);
        plist(info, "AudioComponents.0.description", order.as.name);
        plist(info, "AudioComponents.0.subtype", auCode(order.as.id));
    }
    sign(to, signing);
}

// The app: the launcher that lies in this plugin's Resources, with the plugin inside it.
bool app(const Order& order, const fs::path& to, Signing& signing)
{
    const fs::path loader = order.own / "Contents" / "Resources" / "formats" / "standalone";
    std::error_code error;
    if (!fs::is_directory(loader / "MacOS", error))
        return false;
    const fs::path contents = to / "Contents", info = contents / "Info.plist";
    fs::create_directories(contents);
    for (const auto& entry : fs::directory_iterator(loader))
        if (entry.path().filename() != "_CodeSignature" && entry.path().filename() != "MacOS")
            fs::copy(entry.path(), contents / entry.path().filename(),
                fs::copy_options::recursive | fs::copy_options::copy_symlinks);
    for (const auto& program : fs::directory_iterator(loader / "MacOS")) {
        const fs::path named = contents / "MacOS" / fs::u8path(order.file);
        fs::create_directories(named.parent_path());
        fs::copy_file(program.path(), named);
    }
    plist(info, "CFBundleExecutable", order.file);
    plist(info, "CFBundleName", order.as.name);
    plist(info, "CFBundleIdentifier", order.as.id + ".app");
    bundle(order, contents / "PlugIns" / "plugin.clap", "clap", "plugin", signing);
    // The hardened program compiles the audio code as it runs, loads the plugin and may listen.
    const fs::path entitlements = fs::path(to).concat(".entitlements");
    std::string keys;
    for (const char* key : { "com.apple.security.cs.allow-jit", "com.apple.security.cs.allow-unsigned-executable-memory",
             "com.apple.security.cs.disable-library-validation", "com.apple.security.device.audio-input" })
        keys += std::string("<key>") + key + "</key><true/>";
    need(write(entitlements, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\"><dict>" + keys
                                 + "</dict></plist>\n"),
        "the app's entitlements");
    sign(to, signing, entitlements);
    fs::remove(entitlements, error);
    return true;
}
#endif

#ifdef HAFEN_EXPORT_LV2
// Turtle's text is JSON's.
std::string turtle(const std::string& text) { return quote(text); }

template <std::size_t n>
std::string joined(const char* const (&parts)[n])
{
    std::string out;
    for (const char* part : parts)
        out += part;
    return out;
}

std::string filled(std::string text, const std::string& place, const std::string& with)
{
    for (auto at = text.find(place); at != std::string::npos; at = text.find(place, at + with.size()))
        text.replace(at, place.size(), with);
    return text;
}

// An LV2 plugin: a folder with the program and its description.
void lv2(const Order& order, const fs::path& to, [[maybe_unused]] void* signing)
{
#if defined(__APPLE__)
    const std::string program = slug(order.as.name) + ".dylib";
#elif defined(_WIN32)
    const std::string program = slug(order.as.name) + ".dll";
#else
    const std::string program = slug(order.as.name) + ".so";
#endif
    copyProgram(to / program);
    copyResources(order, to / "Contents" / "Resources");
    writeIdentity(order, to / "Contents" / "Resources");
    std::string listing = joined(lv2template::manifest), description = joined(lv2template::plugin);
    for (std::string* text : { &listing, &description }) {
        *text = filled(*text, "@ID@", order.as.id);
        *text = filled(*text, "@BINARY@", program);
        *text = filled(*text, "@NAME@", turtle(order.as.name));
    }
    for (std::size_t n = 0; n < order.knobs.size(); ++n) {
        const std::string number = std::to_string(n);
        description = filled(description, "@N" + number + "@", turtle(order.knobs[n]));
        char value[32];
        const int thousandths = static_cast<int>(std::max(0.0, std::min(1.0, order.values[n])) * 1000000 + 0.5);
        std::snprintf(value, sizeof value, "%d.%06d", thousandths / 1000000, thousandths % 1000000); // no locale
        description = filled(description, "@D" + number + "@", value);
    }
    need(write(to / "manifest.ttl", listing) && write(to / "plugin.ttl", description), "the LV2 description");
#ifdef __APPLE__
    sign(to / program, *static_cast<Signing*>(signing));
#endif
}
#endif

struct Job {
    int id;
    Order order;
    std::shared_ptr<dialog::Choice> where; // while the user is asked
    std::future<std::string> answer;
};
std::vector<Job> jobs; // the main thread only, as every call from a page

std::string answer(bool ok, const std::string& message)
{
    return std::string("{\"done\":true,\"ok\":") + (ok ? "true" : "false") + ",\"message\":" + quote(message) + "}";
}

// Where the folder with the copies goes, unless the user says otherwise.
fs::path desktop()
{
    if (const char* test = std::getenv("HAFEN_DATA_DIR")) // tests leave the user's folders alone
        return fs::u8path(test) / "Exports";
    const fs::path home = services::home();
    std::error_code error;
    return fs::is_directory(home / "Desktop", error) ? home / "Desktop" : home / "Documents";
}

#ifdef __APPLE__
// Apple checks the copies in `folder` and each gets the ticket that says so. What to tell the user.
std::string notarize(const fs::path& folder, const std::vector<fs::path>& bundles, const std::string& profile)
{
    std::error_code error;
    const fs::path zip = fs::path(folder).concat(".notarize.zip");
    std::string said;
    bool accepted = services::run({ "/usr/bin/ditto", "-c", "-k", "--keepParent", folder, zip }, said)
        && services::run({ "/usr/bin/xcrun", "notarytool", "submit", zip, "--keychain-profile", profile, "--wait" }, said)
        && said.find("status: Accepted") != std::string::npos;
    fs::remove(zip, error);
    if (!accepted) {
        const auto from = said.size() > 600 ? said.size() - 600 : 0;
        return "\nSigned with your Developer ID, but not notarized. What Apple's tool said:\n" + said.substr(from);
    }
    for (const auto& copy : bundles)
        if (!services::run({ "/usr/bin/xcrun", "stapler", "staple", copy }, said) && copy.extension() != ".clap")
            return "\nNotarized by Apple, but a ticket could not be attached: other Macs look it up online.";
    return "\nSigned with your Developer ID and notarized by Apple: it opens on any Mac.";
}
#endif

[[maybe_unused]] const char* systemFolder()
{
#if defined(_WIN32) && defined(_M_ARM64)
    return "arm64-win";
#elif defined(_WIN32)
    return "x86_64-win";
#elif defined(__aarch64__)
    return "aarch64-linux";
#else
    return "x86_64-linux";
#endif
}

// Every format from the one program this plugin is, into a folder of their own.
std::string build(Order order, fs::path wanted)
{
    std::error_code error;
    fs::path folder = wanted;
    for (int n = 2; fs::exists(folder, error) && n < 1000; ++n) // never over an earlier one
        folder = fs::path(wanted).concat(" " + std::to_string(n));

    const std::string& file = order.file;
    std::string made;
    const auto say = [&](const std::string& what) { made += (made.empty() ? "" : ", ") + what; };
    try {
        fs::create_directories(folder);
        const auto at = [&](const std::string& name) { return folder / fs::u8path(name); };
        std::string note;
#ifdef __APPLE__
        if (!fs::is_regular_file(order.own / "Contents" / "Resources" / "formats" / "vst3.plist", error))
            throw std::runtime_error("this build of the plugin cannot export");
        Signing signing { signer(), false };
        signing.stamped = !order.notary.empty() && signing.identity != "-";
        std::vector<fs::path> bundles;
        for (const std::string kind : { "vst3", "component", "clap" }) {
            if (!order.wants(kind == "component" ? "au" : kind))
                continue;
            const fs::path to = at(file + "." + kind);
            bundle(order, to, kind, file, signing);
            bundles.push_back(to);
            say(to.filename().u8string());
        }
#ifdef HAFEN_EXPORT_LV2
        if (order.wants("lv2")) {
            lv2(order, at(file + ".lv2"), &signing);
            say(file + ".lv2");
        }
#endif
        if (order.wants("app") && app(order, at(file + ".app"), signing)) {
            bundles.push_back(at(file + ".app"));
            say(file + ".app");
        }
        if (made.empty())
            throw std::runtime_error("this build of the plugin makes none of the chosen formats");
        if (signing.identity == "-")
            note = "\nSigned for this Mac only: there is no Developer ID certificate in your keychain.";
        else if (signing.stamped)
            note = notarize(folder, bundles, order.notary);
        else if (!order.notary.empty())
            note = "\nSigned with your Developer ID, not notarized: Apple's time stamp could not be had (no internet?).";
        else
            note = "\nSigned with your Developer ID, not notarized: other Macs ask before they open it.";
#else
        const fs::path vst3 = at(file + ".vst3");
#ifdef _WIN32
        const char* ending = ".vst3";
        const char* exe = ".exe";
#else
        const char* ending = ".so";
        const char* exe = "";
#endif
        if (order.wants("vst3")) {
            copyProgram(vst3 / "Contents" / systemFolder() / fs::u8path(file + ending));
            copyResources(order, vst3 / "Contents" / "Resources");
            writeIdentity(order, vst3 / "Contents" / "Resources");
            say(file + ".vst3");
        }
        if (order.wants("clap")) {
            singleFile(order, at(file + ".clap"));
            say(file + ".clap");
        }
#ifdef HAFEN_EXPORT_LV2
        if (order.wants("lv2")) {
            lv2(order, at(file + ".lv2"), nullptr);
            say(file + ".lv2");
        }
#endif
#ifdef HAFEN_EXPORT_LOADER
        if (order.wants("app")) {
            const fs::path standalone = at(file + " app");
            fs::create_directories(standalone);
            singleFile(order, standalone / fs::u8path(file + ".clap"));
            const fs::path program = standalone / fs::u8path(file + exe);
            need(write(program, std::string(reinterpret_cast<const char*>(standaloneProgram), sizeof standaloneProgram)),
                "the standalone app");
            fs::permissions(program, fs::perms::owner_exec | fs::perms::group_exec, fs::perm_options::add);
            say(file + " app (standalone)");
        }
#else
        (void) exe;
#endif
        if (made.empty())
            throw std::runtime_error("this build of the plugin makes none of the chosen formats");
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
        const std::string text = carried().identity;
        const auto first = text.find('\n'), second = text.find('\n', first + 1), third = text.find('\n', second + 1);
        if (third != std::string::npos) {
            as.id = text.substr(0, first);
            as.name = text.substr(first + 1, second - first - 1);
            as.vendor = text.substr(second + 1, third - second - 1);
        }
        return as;
    }();
    return own.id.empty() || own.name.empty() ? nullptr : &own;
}

std::string state()
{
    return identity() ? carried().state : std::string();
}

std::string start(const std::string& name, const std::string& vendor, std::string state,
    std::vector<std::string> knobs, std::vector<double> values, const std::string& notary, bool ask,
    const std::string& formats)
{
    const std::string file = fileName(name);
    if (file.empty())
        return "{\"error\":\"Give the plugin a name.\"}";
#ifndef HAFEN_ONE_PROGRAM
    return "{\"error\":\"A development build cannot export.\"}";
#endif
    Identity as;
    as.name = file;
    as.vendor = fileName(vendor).empty() ? std::string(manifest::vendor) : fileName(vendor);
    as.id = "product." + slug(as.vendor) + "." + slug(as.name);
    static int last = 0;
    Job job { ++last, { ownBundle(), as, file, std::move(state), notary, std::move(knobs), std::move(values), formats },
        nullptr, {} };
    if (ask)
        job.where = dialog::save("Export " + file + ": a folder with the plugins is made here", desktop(), file);
    else
        job.answer = std::async(std::launch::async, build, job.order, desktop() / fs::u8path(file));
    jobs.push_back(std::move(job));
    return "{\"job\":" + std::to_string(last) + "}";
}

std::string result(int id)
{
    for (auto job = jobs.begin(); job != jobs.end(); ++job) {
        if (job->id != id)
            continue;
        if (job->where) {
            if (!job->where->done)
                return "{\"done\":false}";
            const fs::path chosen = job->where->path;
            if (chosen.empty()) {
                jobs.erase(job);
                return answer(false, "Cancelled.");
            }
            job->where = nullptr;
            job->answer = std::async(std::launch::async, build, job->order, chosen);
        }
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
std::string start(const std::string&, const std::string&, std::string, std::vector<std::string>, std::vector<double>,
    const std::string&, bool, const std::string&)
{
    return "{}";
}
std::string result(int) { return "{\"done\":true,\"ok\":false}"; }
} // namespace hafen::product

#endif
