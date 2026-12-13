#include "../../src/render.hpp"
#include "../../src/gameplay.hpp"
#include "../../src/input.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace smutard;

// Replay each player position in the original type 9 callbacks as well.
static void chase(World &world, bool rd) {
    auto &set = *world.objects;
    const auto &a = set.items.front();
    std::cout << "skull " << rd << ' ' << a.sightHeight << ' ' << std::lround(512*a.moveStep)
              << ' ' << std::lround(512*a.wakeDistance) << ' ' << a.yawDegrees << ' ' << a.patrolTicks
              << ' ' << std::lround(a.unitsPerPixel*512) << '\n';
    for (auto index : {a.clip,a.attackClip}) {
        const auto &clip = set.clips[index];
        std::cout << "clip " << clip.angleStep << ' ' << clip.framesPerDirection << ' ' << clip.count;
        for (int i=0; i<clip.count; ++i) {
            const int f = clip.firstFrame+i;
            std::cout << ' ' << set.durationMs[f] << ' ' << set.frames[f].width << ' ' << set.frames[f].height;
        }
        std::cout << '\n';
    }
    for (int offset : {-768, -384, 0, 384, 768}) for (int retreat : {0, 24, 42, 56, 70}) {
        Gameplay game(world);
        std::cout << "case " << offset << ' ' << retreat << '\n';
        for (int tick=0; tick<96; ++tick) {
            const int d = 1408 + (retreat ? std::clamp(tick-retreat,0,6)*104 : 0);
            View view{a.x-d/512.f, a.y+offset/512.f, world.eyeHeight, std::atan2(float(-offset),float(d)), 0};
            const int before = game.health;
            game.update(world,view,{},.055f);
            const auto &enemy = game.actors.front();
            const auto attack = std::count_if(game.soundEvents.begin(),game.soundEvents.end(),
                [&](const auto &event){ return event.name==a.attackSound; });
            std::cout << d << ' ' << std::lround(enemy.x*512) << ' ' << std::lround(enemy.y*512)
                      << ' ' << enemy.yawDegrees << ' ' << attack << ' ' << game.shotEvents.size()
                      << ' ' << before-game.health << ' ' << game.cellPoses.size() << '\n';
        }
    }
}

int main(int argc, char **argv) {
    const bool mobile = argc == 4 && std::string(argv[3]) == "--chase";
    if (argc != 3 && !mobile) return 2;
    for (int rd : {0, 1}) {
        auto world = World::load(argv[rd+1], rd);
        auto &set = *world.objects;
        const auto found = std::find_if(set.items.begin(), set.items.end(), [rd](const auto &a) {
            return a.kind == 9 && a.symbol == (rd ? 62 : 199);
        });
        if (found == set.items.end() || found->attackSound != (rd ? "AMAM.WAV" : "amam.wav"))
            throw std::runtime_error("Missing level one skull");
        auto skull = *found;
        // Hold both endpoints fixed in an empty room, keeping the real attack and projectile.
        skull.hidden = false;
        skull.patrolTicks = 0;
        skull.baseZ = 0;
        if (!mobile) skull.moveStep = 0;
        skull.x = skull.y = 20.5f;
        set.items = {skull};
        set.initialEnemyAliases.clear();
        set.sightBoundary.assign(world.cells.size(), 0);
        set.traceLength = 12;
        world.cells.assign(world.cells.size(), Cell{});
        for (auto &cell : world.cells) cell.ceiling = 4;
        world.doors = {};
        if (mobile) {
            chase(world,rd);
            continue;
        }
        for (int diagonal : {0, 1}) for (int d : {512, 767, 768, 769, 1024}) for (int retreat : {0, 1}) {
            Gameplay game(world);
            View view{skull.x - d/512.f, skull.y - diagonal*d/512.f, world.eyeHeight, 0, 0};
            int start = 0, launch = 0, hit = 0;
            const int hp = game.health;
            for (int tick = 1; tick <= 100; ++tick) {
                game.update(world, view, {}, .055f);
                for (auto &e : game.soundEvents)
                    if (!start && e.name == skull.attackSound) {
                        start = tick;
                        if (retreat) view.x = skull.x - 769/512.f;
                    }
                if (!launch && !game.shotEvents.empty()) launch = tick;
                if (!hit && game.health < hp) hit = tick;
            }
            std::cout << rd << ' ' << std::lround(skull.wakeDistance*512) << ' ' << d << ' '
                      << diagonal*d << ' ' << retreat << ' ' << start << ' ' << launch << ' ' << hit << '\n';
        }
    }
}
