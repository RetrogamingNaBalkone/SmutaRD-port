#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace smutard {
// Coordinates in the camera basis, beginning at texture (0,0).
struct PlanePoint {
    int side, forward;
};
struct PlaneEdge {
    int x, u, v;
};
struct PlaneRows {
    std::vector<PlaneEdge> left, right;
    int start, direction, nearest, farthest;
    // The PE projects each of the two edge chains from far to near. All
    // divisions truncate toward zero, except the arithmetic shift of Q15 X.
    bool project(const std::array<PlanePoint, 4> &p, int down, int focus, int extent, int size) {
        using Wide = std::int64_t;
        if (!down || extent < 1 || size < 2)
            return false;
        int first = 0, last = 0;
        for (int i = 1; i < 4; i++) {
            if (p[i].forward > p[first].forward)
                first = i;
            if (p[i].forward < p[last].forward)
                last = i;
        }
        direction = down < 0 ? -1 : 1;
        const int lens = focus >> 15;
        const Wide height = Wide(down) * lens;
        const int clip = int(height / (direction * extent));
        nearest = std::max(clip, p[last].forward);
        farthest = p[first].forward;
        if (!clip || nearest >= farthest)
            return false;

        const auto origin = p[0];
        const int a = p[1].side - origin.side, b = p[1].forward - origin.forward;
        const int c = p[3].side - origin.side, d = p[3].forward - origin.forward;
        const int divisor = (a * d - b * c) / (size - 1);
        if (!divisor)
            return false;
        const Wide ux = Wide(d) * down / divisor, uy = -c * height / divisor;
        const Wide vx = Wide(-b) * down / divisor, vy = a * height / divisor;
        const int u0 = (c * origin.forward - d * origin.side) / divisor;
        const int v0 = (b * origin.side - a * origin.forward) / divisor;
        start = int(height / farthest);
        auto chain = [&](int step, std::vector<PlaneEdge> &out) {
            out.clear();
            for (int i = first; i != last;) {
                auto from = p[i];
                i = (i + step + 4) % 4;
                auto to = p[i];
                if (from.forward <= clip)
                    break;
                if (to.forward < clip) {
                    to.side += (clip - to.forward) * (from.side - to.side) / (from.forward - to.forward);
                    to.forward = clip;
                }
                int y = int(height / from.forward);
                const int rows = std::abs(int(height / to.forward) - y);
                if (!rows)
                    continue;
                Wide side = Wide(focus / from.forward) * from.side;
                const Wide dx = (Wide(focus / to.forward) * to.side - side) / rows;
                for (int n = 0; n < rows; ++n, side += dx, y += direction) {
                    if (!y)
                        y = 1;
                    const int x = int(side >> 15);
                    auto texel = [&](Wide k, Wide z, int base) {
                        return int(std::clamp<Wide>((k * x + z) / y + base, 0, size - 1));
                    };
                    out.push_back({x, texel(ux, uy, u0), texel(vx, vy, v0)});
                }
            }
        };
        chain(-1, left);
        if (left.empty())
            return false;
        chain(1, right);
        return left.size() == right.size();
    }
};
} // namespace smutard
