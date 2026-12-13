#pragma once

// Instrument only check-campaign. The game has no timing calls in draw loops.
#ifdef SMUTARD_PROFILE_GL
#include <SDL.h>
#include <array>

namespace smutard {
struct FrameStages {
    enum Stage { clear, geometry, planes, walls, triangles, submit, sprites, overlay, present, sync, count };
    std::array<Uint64, count> elapsed{};
    Uint64 last{}, planePixels{}, wallPixels{};
#ifdef SMUTARD_COUNT_WRITES
    Uint64 planeRejected{}, wallRejected{}, writes{}, overwrites{};
    void recordWrite(float previousDepth) {
        ++writes;
        overwrites += previousDepth != 0.f;
    }
#endif
    Stage current = clear;
    bool active = false;

    void begin(Uint64 start) {
        *this = {};
        active = true;
        last = start;
    }
    void change(Stage next) {
        if (!active || current == next) return;
        const auto now = SDL_GetPerformanceCounter();
        elapsed[current] += now - last;
        current = next;
        last = now;
    }
    void finish(Uint64 stop) {
        elapsed[current] += stop - last;
        active = false;
    }
};
inline FrameStages frameStages;
inline bool immediateWalls = false;
} // namespace smutard
#define SMUTARD_STAGE(name) smutard::frameStages.change(smutard::FrameStages::name)
#else
#define SMUTARD_STAGE(name) ((void)0)
#endif
