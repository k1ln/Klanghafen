// What both LV2 tests need of a host: the port list from the plugin's description file, and the
// URIs as numbers.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include <lv2/urid/urid.h>

inline int failures = 0;

inline void check(bool ok, const char* what)
{
    failures += !ok;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    std::fflush(stdout);
}

inline std::string readFile(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    std::ostringstream all;
    all << in.rdbuf();
    return all.str();
}

struct Port {
    std::uint32_t index;
    float start; // its default, for a control port
};

// By symbol.
inline std::map<std::string, Port> readPorts(const std::string& ttl)
{
    const std::string text = readFile(ttl);
    const std::regex port("lv2:index (\\d+) ;\\s*lv2:symbol \"([^\"]+)\""), value("lv2:default ([-+0-9.e]+)");
    std::map<std::string, Port> ports;
    for (std::sregex_iterator at(text.begin(), text.end(), port), end; at != end; ++at) {
        auto next = at;
        ++next;
        const auto from = text.begin() + at->position(), to = next == end ? text.end() : text.begin() + next->position();
        std::smatch found;
        const bool has = std::regex_search(from, to, found, value);
        ports[(*at)[2]] = { static_cast<std::uint32_t>(std::stoul((*at)[1])), has ? std::strtof(found[1].str().c_str(), nullptr) : 0 };
    }
    return ports;
}

struct Urids {
    std::vector<std::string> uris;
    LV2_URID_Map map { this, [](LV2_URID_Map_Handle handle, const char* uri) {
        auto& all = static_cast<Urids*>(handle)->uris;
        for (std::size_t i = 0; i < all.size(); ++i)
            if (all[i] == uri)
                return static_cast<LV2_URID>(i + 1);
        all.emplace_back(uri);
        return static_cast<LV2_URID>(all.size());
    } };
};
