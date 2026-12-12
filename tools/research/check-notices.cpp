#include "frontend.hpp"
#include "gameplay.hpp"
#include "input.hpp"
#include "notices.hpp"
#include "render.hpp"
#include <cassert>

#include <iostream>

int main(int argc, char **argv) {
    if (argc != 3)
        return 2;
    for (int rd = 0; rd < 2; ++rd) {
        auto w = smutard::World::load(argv[rd + 1], rd != 0);
        smutard::Gameplay g(w);
        int width = rd ? 640 : 320, height = rd ? 480 : 200;
        View safe{w.spawnX, w.spawnY, 1, 0, 0};
        int count = 0;
        auto empty = w.frontend->hud(100, 0, width, height);
        for (int outputHeight : {240,480,600,720,768,960}) {
            const int outputWidth = outputHeight*4/3;
            auto layer = w.frontend->scaledSight(outputWidth,outputHeight,rd ? 26.f/32.f : 1.f);
            Scene scene;
            scene.sight = &layer;
            const auto rect = scene.sightRect(outputWidth,outputHeight);
            const auto ink = rd ? 0xffff6100u : 0xff548c30u;
            bool left = false, right = false, above = false, below = false;
            for (int row = 0; row < rect.h; ++row) for (int col = 0; col < rect.w; ++col) {
                const int x = rect.x + col - outputWidth/2, y = rect.y + row - outputHeight/2;
                const auto color = layer.pixels[row*rect.w+col];
                // Exact masks from the two original first-level windows.
                if (rd && outputHeight == 480) {
                    bool mark = ((x == 0 || x == 1) && ((y >= -8 && y <= -4) || (y >= 2 && y <= 6))) ||
                                (y == -1 && ((x >= -6 && x <= -2) || (x >= 4 && x <= 8)));
                    assert(color == (mark ? ink : 0u));
                }
                if (!rd && outputHeight == 768) {
                    bool mark = (x >= 0 && x <= 2 && ((y >= -17 && y <= -6) || (y >= 7 && y <= 18))) ||
                                (y >= -1 && y <= 2 && ((x >= -14 && x <= -5) || (x >= 6 && x <= 15)));
                    assert(color == (mark ? ink : 0u));
                }
                if (color != ink) continue;
                left |= x <= -2;
                right |= x >= 2;
                above |= y <= -2;
                below |= y >= 2;
            }
            assert(left && right && above && below);
        }
        for (size_t n = 0; n < g.actors.size(); ++n) {
            auto item = g.actors[n];
            if (!g.active[n] || (item.kind != 3 && item.kind != 10) || item.message.empty())
                continue;
            g.health = g.maxHealth - 1;
            View hit{item.x, item.y, item.baseZ + w.eyeHeight, 0, 0};
            g.update(w, hit, {}, .001f);
            if (g.notice.empty() || g.active[n])
                continue;
            auto layer = w.frontend->hud(100, 0, width, height, g.notice);
            int topInk = 0;
            for (int i = 0; i < width * height / 4; ++i)
                if (layer.pixels[i] != empty.pixels[i])
                    ++topInk;
            assert(topInk > 2);
            assert(g.notice == item.message);
            ++count;
        }
        assert(count >= 2 && !g.notice.empty());
        const auto last = g.notice;
        for (size_t i = 0; i < g.actors.size(); ++i)
            if (g.actors[i].kind == 3 || g.actors[i].kind == 10)
                g.active[i] = false;
        for (int n = 0; n < 5; ++n)
            g.update(w, safe, {}, 1);
        assert(g.notice == last);
        g.update(w, safe, {}, rd ? .224f : .279f);
        assert(g.notice == last);
        g.update(w, safe, {}, .003f);
        assert(g.notice.empty() && w.frontend->hud(100, 0, width, height, g.notice).pixels == empty.pixels);
        g.health = g.maxHealth;
        bool doorTested = false;
        for (int lev = 1; lev <= (rd ? 11 : 10) && !doorTested; ++lev) {
            auto dw = smutard::World::load(argv[rd + 1], rd != 0, lev);
            smutard::Gameplay dg(dw);
            View doorView{dw.spawnX, dw.spawnY, dw.eyeHeight, 0, 0};
            for (auto &door : dw.doors.panels) {
                if (door.type != 7 || door.mode == 10)
                    continue;
                door.mask = 2;
                door.mode = 1;
                door.delayMs = 1000;
                auto key = dw.doors.use(door.x - .5f, door.y + .5f, 0, 0);
                assert(key == 2);
                dg.update(dw, doorView, {}, .01f);
                assert(dg.notice == "Need a blue key");
                assert(smutard::noticeText(dg.notice, true) != smutard::noticeText(dg.notice, false));
                dw.doors.use(door.x - .5f, door.y + .5f, 0, 2);
                dw.doors.update(.78f, -20, -20);
                dg.update(dw, doorView, {}, .01f);
                assert(dg.notice == "Door opened");
                dw.doors.update(.66f, -20, -20);
                dw.doors.update(.78f, -20, -20);
                dg.update(dw, doorView, {}, .01f);
                assert(dg.notice == "Door opened");
                dw.doors.update(25*.055f, -20, -20);
                dg.update(dw, doorView, {}, .01f);
                assert(dg.notice == "Door closed");
                doorTested = true;
                break;
            }
        }
        assert(doorTested);
        std::cout << (rd ? "RD" : "Smuta") << " " << count << " pickups; time and clean overlay verified\n";
    }
}
