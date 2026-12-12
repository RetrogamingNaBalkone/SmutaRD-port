#pragma once
#include <cstddef>

namespace smutard {
struct ObjectSet;

struct Impact {
    float x, y, z, pixelSize;
    int clip, frame;
    int phase, delayMs;
    std::size_t flightId = 0;
    int projectileType = -1;
    void advance(const ObjectSet &);
};

// FL stores its direction bands contiguously. Each 55 ms scheduler tick consumes 41 ms of FL animation time.
int effectSprite(const ObjectSet &, int clipId, int angleDegrees, int phase);
} // namespace smutard
