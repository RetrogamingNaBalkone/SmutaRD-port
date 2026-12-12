#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace smutard {
struct RayStep { int dx, dy; };

// The original table accumulates degrees in single precision. Its divisor
// discards the low 16 bits before taking the absolute value.
inline const std::array<RayStep,360> &visibilitySteps() {
    static const auto steps = [] {
        std::array<RayStep,360> result{};
        float angle = 0;
        for (auto &step : result) {
            const int x = int(std::sin(double(angle)) * 67108864);
            const int y = int(std::cos(double(angle)) * 67108864);
            auto divisor = [](int v) { return std::abs(int(std::floor(v / 65536.))); };
            if (std::abs(x) > std::abs(y))
                step = {x < 0 ? -65536 : 65536, y / divisor(x)};
            else
                step = {x / divisor(y), y < 0 ? -65536 : 65536};
            angle += .01745329252f;
        }
        return result;
    }();
    return steps;
}

inline void collectVisibleCells(int width, int height, int side, int limit,
                                const std::vector<unsigned char> &boundary,
                                int px, int py, int yaw, std::vector<int> &cells,
                                std::vector<unsigned char> &seen) {
    cells.clear();
    seen.assign(width * height, 0);
    auto visit = [&](int x, int y) {
        if (x < 0 || x >= width || y < 0 || y >= height) return false;
        const int cell = y * width + x;
        if (!seen[cell]) {
            cells.push_back(cell);
            seen[cell] = 1;
        }
        return !boundary[cell];
    };
    int lastX = px / side, lastY = py / side;
    if (limit < 64)
        for (int y = lastY - 1; y <= lastY + 1; ++y)
            for (int x = lastX - 1; x <= lastX + 1; ++x)
                visit(x,y);
    const auto &steps = visibilitySteps();
    const int first = (375 - yaw % 360) % 360;
    for (int i = 0; i < 150; ++i) {
        const auto step = steps[(first + i) % 360];
        std::int64_t xx = std::int64_t(px) * 65536, yy = std::int64_t(py) * 65536;
        int x = lastX, y = lastY;
        for (int k = 0; k < limit; ++k) {
            x = int(xx / 65536) / side;
            y = int(yy / 65536) / side;
            if (!visit(x,y)) break;
            xx += std::int64_t(step.dx) * side;
            yy += std::int64_t(step.dy) * side;
        }
        // Trace the rectangle from the new endpoint back to the previous one.
        for (int cy = y; cy != lastY; cy += cy < lastY ? 1 : -1) visit(x,cy);
        for (int cx = x; cx != lastX; cx += cx < lastX ? 1 : -1) visit(cx,lastY);
        for (int cy = lastY; cy != y; cy += cy < y ? 1 : -1) visit(lastX,cy);
        for (int cx = lastX; cx != x; cx += cx < x ? 1 : -1) visit(cx,y);
        lastX = x;
        lastY = y;
    }
}
} // namespace smutard
