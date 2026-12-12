#pragma once
#include <cstdint>

namespace smutard {
struct GlMetrics {
    std::uint64_t calls{}, textureBytes{}, bufferBytes{}, copiedPixels{};
};
inline GlMetrics glMetrics;
} // namespace smutard
