#pragma once
#include <algorithm>
#include <cmath>
#include <utility>

namespace smutard {
// 0x411634 / 0x4167f8 sample three corners. (+x,+y) contributes to
// collision and headroom, but never to the height of the supporting floor.
template<class T, class Sample>
float supportHeight(T x, T y, T radius, Sample sample) {
    return std::max({sample(x-radius,y-radius), sample(x-radius,y+radius), sample(x+radius,y-radius)});
}

// VA 0x412628 / 0x4177ec. Resolve the larger displacement first.
// The centre probe is deliberately asymmetric between the two axes.
template<class T, class Fits>
std::pair<T,T> resolveContact(T x, T y, T stepX, T stepY, int side, int radius, Fits fits) {
    const T tx = x + stepX, ty = y + stepY;
    auto edge = [&](T pos, T step) {
        return int(pos / side) * side + (step < 0 ? radius : side-radius-1);
    };
    T nx = tx, ny = ty;
    if (std::abs(stepX) > std::abs(stepY)) {
        if (!fits(tx,y)) {
            ny = int(std::min(y,ty)/side) * side + side/2;
            if (!fits(tx,ny)) {
                nx = edge(x,stepX);
                ny = fits(nx,ty) ? ty : edge(y,stepY);
            }
        } else if (!fits(tx,ty)) ny = edge(y,stepY);
    } else {
        if (!fits(x,ty)) {
            nx = int(std::min(x,tx)/side) * side + side/2;
            if (nx < std::min(x,tx) || nx > std::max(x,tx)) nx = std::min(x,tx);
            if (!fits(nx,ty)) {
                ny = edge(y,stepY);
                nx = fits(tx,ny) ? tx : edge(x,stepX);
            }
        } else if (!fits(tx,ty)) nx = edge(x,stepX);
    }
    return {nx,ny};
}
} // namespace smutard
