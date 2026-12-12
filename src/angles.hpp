#pragma once

#include <cmath>
#include <utility>

namespace smutard {
// Signed Q15 products are shifted down before either coordinate is updated.
inline std::pair<int,int> forwardDisplacement(int heading, int distance) {
    const double radians = heading * (3.14159265359 / 180.);
    const int sine = int(std::sin(radians) * 32768);
    const int cosine = int(std::cos(radians) * 32768);
    return {int(std::floor(sine * distance / 32768.)), -int(std::floor(cosine * distance / 32768.))};
}

} // namespace smutard
