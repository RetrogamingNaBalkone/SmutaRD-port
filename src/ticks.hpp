#pragma once

#include <cmath>

namespace smutard {
// Frame times arrive as floats. Snap only at a tick boundary so that
// three equal parts of 55 ms cannot leave a growing negative remainder.
inline int advanceTicks(double &clockMs, double elapsedMs) {
    constexpr double toleranceMs = 0.00001;
    clockMs += elapsedMs;
    const int ticks = int((clockMs + toleranceMs) / 55);
    clockMs -= ticks * 55.;
    if (ticks && std::abs(clockMs) < toleranceMs) clockMs = 0;
    return ticks;
}
} // namespace smutard
