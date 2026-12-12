#include "doors.hpp"
#include "gameplay.hpp"
#include "input.hpp"
#include "render.hpp"
#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <string_view>

static void enemyDoors() {
    using namespace smutard;
    World world;
    world.width = world.height = 64;
    world.cellSide = 512;
    world.cells.resize(4096);
    world.objects = std::make_shared<ObjectSet>();
    auto &set = *world.objects;
    set.exits.resize(4096);
    set.sightBoundary.resize(4096);
    set.traceLength = 12;
    set.frames.resize(1);
    set.clips.push_back({0,1,0,1});
    set.durationMs.push_back(5000);
    set.items.resize(1);
    auto &enemy = set.items.front();
    enemy.kind = 9;
    enemy.health = 10;
    enemy.x = enemy.y = 20.5f;
    enemy.sightHeight = 470;
    enemy.clip = 0;
    enemy.wakeDistance = 6;
    enemy.moveStep = 12.f/512;
    enemy.sound = "wake";
    int rd,heading,mode,mask,keys;
    while (std::cin >> rd >> heading >> mode >> mask >> keys) {
        world.doors = {};
        set.raisingDead = rd;
        Door panel;
        panel.symbol = 35;
        panel.type = 7;
        panel.mode = mode;
        panel.mask = mask;
        panel.x = 20 + (heading == 270) - (heading == 90);
        panel.y = 20 + (heading == 0 || heading == 29) - (heading == 180);
        world.doors.panels.push_back(panel);
        auto &state = world.doors.states[panel.symbol];
        Gameplay game(world);
        game.keys = keys;
        View view{16.5f,20.5f,501.f/512,0};
        game.update(world,view,{},.055f);
        if (game.soundEvents.size()!=1 || state.phase!=DoorState::Closed)
            throw std::runtime_error("Door used before walking");
        view.yaw = 3.14159265f;
        for (int repeat=0; repeat<2; ++repeat) {
            game.actors.front().yawDegrees = heading;
            game.update(world,view,{},.055f);
            if (!world.doors.takeNotice().empty() || !game.notice.empty() || game.keys!=keys)
                throw std::runtime_error("Enemy door request changed player feedback or keys");
            std::cout << (state.phase==DoorState::Opening) << '\n';
        }
        if (mode == 10 || !mask || (keys & mask)) continue;
        // A missing key must not clear an existing player message. Raising
        // the key bit later must affect the same actor on its next visit.
        world.doors.useAt(panel.x,panel.y,keys);
        world.doors.useByEnemy(enemy.x,enemy.y,heading,keys);
        if (world.doors.takeNotice().empty())
            throw std::runtime_error("Enemy cleared the player's locked-door message");
        game.keys |= mask;
        game.actors.front().moveStep = 0;
        game.actors.front().yawDegrees = heading;
        game.update(world,view,{},.055f);
        if (state.phase != DoorState::Closed)
            throw std::runtime_error("Stationary enemy opened a door");
        game.actors.front().moveStep = enemy.moveStep;
        game.actors.front().yawDegrees = heading;
        game.update(world,view,{},.055f);
        if (state.phase != DoorState::Opening)
            throw std::runtime_error("Enemy failed to use a newly acquired key");
    }
}

int main(int argc, char **argv) {
    if (argc==2 && std::string_view(argv[1])=="--enemy-clock") {
        smutard::Doors doors;
        smutard::Door panel;
        panel.x = 20;
        panel.y = 21;
        panel.symbol = 35;
        panel.type = 7;
        panel.mask = 4;
        panel.mode = 1;
        panel.delayMs = 4000;
        doors.panels.push_back(panel);
        for (int tick=0; tick<740; ++tick) {
            if (tick==616) doors.panels.front().delayMs = 2000;
            const int keys = ((tick>=4 && tick<10) || tick>=120) ? 4 : 0;
            doors.useByEnemy(20.5f,20.5f,0,keys);
            std::array<bool,256> occupied{};
            occupied[panel.symbol] = tick==309 || tick==503 || tick==602 || tick==603;
            doors.update(.055f,16.5f,20.5f,occupied);
            const auto &state = doors.states[panel.symbol];
            std::cout << state.frame << ' ' << state.transparent() << ' ' << state.passable() << '\n';
        }
        return 0;
    }
    if (argc==2 && std::string_view(argv[1])=="--enemy") {
        enemyDoors();
        return 0;
    }
    smutard::Doors doors;
    for (int i = 0; i < 9; ++i) {
        smutard::Door panel;
        panel.x = 19 + i % 3;
        panel.y = 19 + i / 3;
        panel.type = 7;
        panel.mask = panel.symbol = i + 1;
        doors.panels.push_back(panel);
    }
    // Sweep both axes together. Each digit identifies a unique (column,row).
    for (int h = 0; h < 360; ++h) {
        const float yaw = float((h - 270) * (3.14159265359 / 180.));
        for (int i = 0; i < 512; ++i) {
            const float p = 20 + i / 512.f;
            std::putchar('0' + doors.use(p,p,yaw,0));
        }
        std::putchar('\n');
    }
}
