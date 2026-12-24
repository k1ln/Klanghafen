#include "engine.h"

#include <algorithm>
#include <cstring>

namespace hafen {

bool Engine::process(float* left, float* right, int frames)
{
    float* channels[2] { left, right };
    for (int done = 0; done < frames;) {
        const int n = std::min(frames - done, HAFEN_MAX_FRAMES);
        const auto bytes = sizeof(float) * static_cast<std::size_t>(n);
        for (int c = 0; c < 2; ++c) {
            float* b = buffer(c);
            if (!b)
                return false;
            std::memcpy(b, channels[c] + done, bytes);
        }
        if (!run(n))
            return false;
        for (int c = 0; c < 2; ++c)
            std::memcpy(channels[c] + done, buffer(c), bytes);
        done += n;
    }
    return true;
}

} // namespace hafen
