// Whole reads and writes on CLAP's streams: hosts may move fewer bytes per call than asked for.
#pragma once
#include <cstddef>
#include <cstdint>

#include <clap/clap.h>

namespace hafen {

inline bool writeAll(const clap_ostream_t* stream, const void* data, std::size_t size)
{
    for (auto* at = static_cast<const char*>(data); size > 0;) {
        const std::int64_t n = stream->write(stream, at, size);
        if (n <= 0)
            return false;
        at += n;
        size -= static_cast<std::size_t>(n);
    }
    return true;
}

inline bool readAll(const clap_istream_t* stream, void* data, std::size_t size)
{
    for (auto* at = static_cast<char*>(data); size > 0;) {
        const std::int64_t n = stream->read(stream, at, size);
        if (n <= 0)
            return false;
        at += n;
        size -= static_cast<std::size_t>(n);
    }
    return true;
}

} // namespace hafen
