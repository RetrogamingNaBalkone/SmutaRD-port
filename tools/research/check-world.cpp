#include "../../src/world.hpp"
#include "../../src/gameplay.hpp"
#include "../../src/scene.hpp"
#include "../../src/objects.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

void checkLighting(const smutard::Lighting& light, bool rd) {
    if (rd) {
        if (light.level(30) != 32 || light.level(30.125f) != 30 ||
            light.level(34) != 0 || light.level(34, true) != 1 ||
            light.shade(0xff00ff00, 0, 16) != 0xff007d00)
            throw std::runtime_error("RD depth or RGB565 shade mismatch");
    } else {
        if (light.shade(0xffffffff, 11, 0) != 0xffa08060 ||
            light.shade(0xffffffff, 11, 16) != 0xff54442c ||
            light.shade(0xffffffff, 11, 31) != 0xff000000)
            throw std::runtime_error("Smuta LIGHT1 mismatch");
    }
}

void checkDoor(smutard::Doors& doors, bool rd) {
    const auto hit = std::find_if(doors.panels.begin(), doors.panels.end(), [rd](const auto& d) {
        return d.type == 7 && (rd ? d.mode == 1 : d.symbol == 'I');
    });
    if (hit == doors.panels.end()) throw std::runtime_error("Expected test door");
    const auto& d = *hit;
    const float x = d.x + .5f, y = d.y + .5f;
    if (!rd && (!d.horizontal || d.mask != 2 || d.delayMs != 4000))
        throw std::runtime_error("Smuta blue door mismatch");
    if (!doors.blocks(x,y,0) || doors.use(x-1,y,0,0) != d.mask)
        throw std::runtime_error("Door key or closed collision mismatch");
    doors.use(x-1,y,0,d.mask);
    auto &state = doors.states[d.symbol];
    constexpr float tick = .055f;
    if (!doors.takeSounds().empty()) throw std::runtime_error("Door sound preceded first callback");
    for (int step = 1; step <= 14; ++step) {
        doors.update(tick,x-1,y);
        if (state.frame != std::min(step,13) || doors.blocks(x,y,0) != (step < 4) ||
            (state.phase == smutard::DoorState::Open) != (step == 14))
            throw std::runtime_error("Opening door phase or collision differs from original");
        const auto sounds = doors.takeSounds();
        if (sounds.size() != std::size_t(!d.sound.empty()) ||
            (!sounds.empty() && (sounds[0].name != d.sound || sounds[0].symbol != d.symbol ||
             sounds[0].action != (step == 14 ? smutard::DoorSound::Stop : smutard::DoorSound::Continue))))
            throw std::runtime_error("Opening sound mismatch");
    }
    const int period = 1 + d.delayMs*24/1000;
    for (int step = 15; step <= period+1; ++step)
        doors.update(tick,d.x + doors.playerRadius/2,y);
    if (doors.blocks(x,y,0)) throw std::runtime_error("Door closed with player centre inside");
    for (int step = 1; step < 2*period; ++step) doors.update(tick,x-1,y);
    if (state.phase != smutard::DoorState::Open) throw std::runtime_error("Door retried closing early");
    for (int step = 1; step <= 14; ++step) {
        doors.update(tick,x-1,y);
        if (state.frame != std::max(0,13-step) || !doors.blocks(x,y,0) ||
            (state.phase == smutard::DoorState::Closed) != (step == 14))
            throw std::runtime_error("Closing door phase or collision differs from original");
        const auto sounds = doors.takeSounds();
        if (sounds.size() != std::size_t(!d.sound.empty()) ||
            (!sounds.empty() && (sounds[0].name != d.sound || sounds[0].symbol != d.symbol ||
             sounds[0].action != (step == 14 ? smutard::DoorSound::Stop : smutard::DoorSound::Continue))))
            throw std::runtime_error("Closing sound mismatch");
    }
}

void checkOccupiedByEnemy(smutard::World world) {
    auto &doors = world.doors;
    const auto &door = *std::find_if(doors.panels.begin(),doors.panels.end(),[](const auto &d) { return d.type == 7 && d.mode == 1; });
    world.objects = std::make_shared<smutard::ObjectSet>(*world.objects);
    auto enemy = *std::find_if(world.objects->items.begin(),world.objects->items.end(),[](const auto &a) { return a.kind == 9; });
    enemy.hidden = false;
    enemy.x = door.x+.5f;
    enemy.y = door.y+.5f;
    world.objects->items = {enemy};
    world.objects->initialEnemyAliases.clear();
    smutard::Gameplay game(world);
    View view{};
    view.x = enemy.x-1;
    view.y = enemy.y;
    doors.use(view.x,view.y,0,door.mask);
    const int period = 1+door.delayMs*24/1000;
    for (int step=0; step<=period; ++step) game.updateDoors(world,view,.055f);
    if (doors.blocks(enemy.x,enemy.y,0)) throw std::runtime_error("Door closed on enemy");
    game.active[0] = false;
    for (int step=0; step<2*period+13; ++step) game.updateDoors(world,view,.055f);
    if (doors.states[door.symbol].phase != smutard::DoorState::Closed)
        throw std::runtime_error("Door remained open after enemy left");
}

static void checkDoorTiming(smutard::World world) {
    world.cells.assign(world.cells.size(),smutard::Cell{});
    for (auto &tile : world.cells) tile.ceiling = 4;
    auto &tile = world.cells[21*world.width+21];
    tile.sightDoor = 33;
    tile.sightHeight = 128;
    auto &doors = world.doors;
    doors = {};
    doors.playerRadius = 64.f/512;
    smutard::Door panel;
    panel.x = panel.y = 21;
    panel.symbol = 33;
    panel.mode = 1;
    panel.type = 7;
    panel.delayMs = 4000;
    doors.panels.push_back(panel);
    doors.use(20.5f,21.5f,0,0);
    for (int tick = 1; tick <= 307; ++tick) {
        std::array<bool,256> occupied{};
        occupied[33] = tick == 98 || tick == 295 || tick == 296;
        doors.update(.055f,20.5f,21.5f,occupied);
        const auto &state = doors.states[33];
        int frame = tick <= 291 ? std::min(tick,13) :
            std::max(0,13-(tick-291)+std::clamp(tick-294,0,2));
        if (state.frame != frame || state.transparent() != (tick < 307))
            throw std::runtime_error("Door sight or interrupted closing differs from native trace");
        for (int eye : {128,129,470}) {
            View v{20.75f,21.5f,eye/512.f,0,0};
            movePlayer(world,v,.1875f,0);
            // A blocked step still advances to the near edge of the doorway.
            const bool pass = tick >= 4 && tick <= 291 && eye > 128;
            if (v.x*512 != (pass ? 10720 : 10687) || v.y != 21.5f)
                throw std::runtime_error("Door height test differs from native trace");
        }
    }
}

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: check-world <smuta install> <rd install>\n";
        return 2;
    }
    try {
        for (int game = 0; game <= 1; ++game) {
            for (int level = 1; level <= (game ? 11 : 10); ++level) {
                auto world = smutard::World::load(argv[game + 1], game != 0, level);
                if (world.width != 64 || world.height != 64 || world.cells.size() != 4096 ||
                    world.textures.empty() || !world.objects)
                    throw std::runtime_error("Incomplete scene");
                const auto& start = world.cells.at(int(world.spawnY) * world.width + int(world.spawnX));
                if (start.solid || start.ceiling < start.floor + world.eyeHeight)
                    throw std::runtime_error("Obstructed start position");
                if (level == 1) {
                    const bool smuta = game == 0;
                    checkLighting(world.light, !smuta);
                    checkDoorTiming(world);
                    if (world.spawnX != (smuta ? 31.5f : 2.5f) ||
                        world.spawnY != (smuta ? 59.5f : 60.5f) ||
                        world.spawnYawDegrees != (smuta ? 180 : 270) ||
                        start.floor != (smuta ? 3.0f : 0.375f) ||
                        start.ceiling != (smuta ? 8.0f : 11.0f) ||
                        world.eyeHeight != 501.0f / 512.0f)
                        throw std::runtime_error("Unexpected initial camera or geometry");
                }
                if (level == (game ? 3 : 1)) {
                    checkOccupiedByEnemy(world);
                    checkDoor(world.doors, game != 0);
                }
                if (!game && level == 7) {
                    const auto& panels = world.doors.panels;
                    const auto found = std::find_if(panels.begin(), panels.end(),
                        [](const auto& d) { return d.mode == 10; });
                    if (found == panels.end()) throw std::runtime_error("Missing destructible door");
                    float x = found->x+.5f, y = found->y+.5f;
                    if (!world.doors.blocks(x,y,0) || !world.doors.hit(x,y) ||
                        world.doors.blocks(x,y,0) || world.doors.hit(x,y))
                        throw std::runtime_error("Destructible door impact mismatch");
                }
                std::cout << (game ? "rd " : "smuta ") << level << " textures=" << world.textures.size()
                          << " spawn=" << world.spawnX << "," << world.spawnY << "\n";
            }
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
