#include "effects.hpp"
#include "objects.hpp"
#include <algorithm>
#include <cmath>

namespace smutard {
int effectSprite(const ObjectSet &objects, int id, int angle, int phase) {
    if (id < 0)
        return -1;
    const auto &clip = objects.clips.at(id);
    int band = 0;
    if (clip.angleStep > 0) {
        const int wrapped = ((angle + clip.angleStep / 2) % 360 + 360) % 360;
        band = wrapped / clip.angleStep;
    }
    const int offset = band * clip.framesPerDirection + phase;
    if (phase < 0 || phase >= clip.framesPerDirection || offset >= clip.count)
        return -1;
    return clip.firstFrame + offset;
}

void Impact::advance(const ObjectSet &set) {
    if (delayMs == 0) {
        frame = effectSprite(set,clip,0,++phase);
        if (frame < 0) return;
        delayMs = set.durationMs[frame];
    }
    delayMs = std::max(0,delayMs-41);
}
} // namespace smutard
