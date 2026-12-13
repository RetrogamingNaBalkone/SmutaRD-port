#pragma once

#include "render.hpp"

namespace smutard {
struct Gameplay;

// Exploration belongs to the current level. A respawn or video change does not clear it.
class Automap {
    std::vector<unsigned char> explored;
    float lastX = -1, lastY = -1, lastYaw = 0;
    unsigned revision = 0;
    bool changed = true, poleaxeCharge = true;
    std::array<bool,256> passable{};
    std::array<int,10> ammo{}, capacity{};
    std::array<bool,10> owned{};
    int keys = 0, kills = 0, minutes = 0;

public:
    bool open = false;
    bool keyHeld = false, buttonHeld = false;
    void close() { open = keyHeld = buttonHeld = false; }

    void discover(const World &world, const View &view, float scale) {
        if (lastX == view.x && lastY == view.y && lastYaw == view.yaw &&
                     revision == world.doors.visibilityRevision) return;
        changed = true;
        lastX = view.x;
        lastY = view.y;
        lastYaw = view.yaw;
        revision = world.doors.visibilityRevision;
        explored.resize(world.cells.size());
        // Keep a separate view of occluded columns. The wider enemy activation
        // pass can reach behind a thin wall and would reveal unopened rooms.
        const float fx = std::cos(view.yaw), fy = std::sin(view.yaw);
        for (int column = 0; column < 320; ++column) {
            const float slope = (column - 159.5f) / (128 * scale);
            const float dx = fx - slope*fy, dy = fy + slope*fx;
            const int sx = dx > 0 ? 1 : -1, sy = dy > 0 ? 1 : -1;
            const float ux = 1 / std::max(std::abs(dx), 1e-8f);
            const float uy = 1 / std::max(std::abs(dy), 1e-8f);
            int x = int(view.x), y = int(view.y);
            float tx = std::abs(x + (sx > 0) - view.x)*ux;
            float ty = std::abs(y + (sy > 0) - view.y)*uy;
            while (x >= 0 && y >= 0 && x < world.width && y < world.height) {
                const int i = y * world.width + x;
                explored[i] = 1;
                const auto &c = world.cells[i];
                if ((c.sightFlags & 2) && (c.sightDoor < 0 ||
                    (!world.doors.states[c.sightDoor].transparent() && !world.doors.replaced(i)))) break;
                if (tx < ty) { x += sx; tx += ux; }
                else { y += sy; ty += uy; }
            }
        }
    }

    bool needsRedraw(const World &, const Gameplay &);
    Texture draw(const World &, const Gameplay &, const View &, int level) const;
};
} // namespace smutard
