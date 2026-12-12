#include "sound-check.hpp"
#include "../../src/scene.hpp"
#include "../../src/gameplay.hpp"
#include "../../src/input.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void walk(const smutard::World &world, View &view, float x, float y, int count) {
    view.yaw = 0;
    for (int i = 0; i < count; ++i)
        movePlayer(world, view, x, -y);
}
void check(bool good, const char *why) {
    if (!good)
        throw std::runtime_error(why);
}
void doorCommands(const char *data, bool rd) {
    auto base = smutard::World::load(data,rd,rd ? 3 : 1);
    auto panel = std::find_if(base.doors.panels.begin(),base.doors.panels.end(),
        [](const auto &door) { return door.type == 7 && door.mode != 10 && door.mask; });
    check(panel != base.doors.panels.end(), "No locked door in control map");
    auto door = *panel;
    door.x = 20;
    door.y = 21;
    base.doors.panels = {door};
    base.doors.sensors.clear();
    base.cells[20*64+20] = {};
    base.cells[20*64+20].ceiling = 3;
    for (int action=0; action<10; ++action) {
        auto world = base;
        smutard::Gameplay game(world);
        View view{20.5f,20.5f,world.eyeHeight,1.57079633f,0};
        smutard::InputFrame input{};
        game.keys = door.mask;
        switch (action) {
        case 0: break;
        case 1: input.forward = 1; break;
        case 2: input.forward = -1; break;
        case 3: input.right = 1; break;
        case 4: input.use = true; break;
        case 5: input.fire = true; break;
        case 6: input.yawDelta = .01f; break;
        case 7: input.horizon = 2; break;
        case 8: input.use = true; game.health = 0; break;
        case 9: input.forward = -1; game.keys = 0; break;
        }
        game.playFrame(world,view,input,.01f,480,false);
        const auto phase = world.doors.states[door.symbol].phase;
        if ((phase == smutard::DoorState::Opening) != (action > 0 && action < 8))
            throw std::runtime_error("Door command mismatch " + std::to_string(action));
        if (action == 9) check(!game.notice.empty(), "Missing locked door message");
        if (action == 7) {
            world.doors.states[door.symbol] = {};
            game.playFrame(world,view,input,.01f,480,false);
            check(world.doors.states[door.symbol].phase == smutard::DoorState::Closed,
                  "Holding a stationary horizon opened the door");
        }
    }
}


void climbFromWater(const char *dir, bool rd) {
    auto world = smutard::World::load(dir,rd,rd ? 3 : 4);
    // From fully immersed positions the high banks are inaccessible.
    // Each map also has a nearby low exit, reachable at the correct height.
    for (bool high : {false,true}) {
        const int x = rd || high ? 24 : 25;
        const int y = rd ? 3 : high ? 46 : 44;
        const int dx = rd ? int(!high) : -int(high);
        const int dy = dx ? 0 : -1;
        const auto &bank = world.cells[(y+dy)*world.width + x+dx];
        const auto &water = world.cells[y*world.width + x];
        const int rise = std::lround((bank.floor-water.floor)*512);
        check(water.terrainType == 12 && rise == (high ? (rd ? 640 : 612) : (rd ? 128 : 100)),
              "Unexpected bank geometry");
        for (int phase=0; phase<16; ++phase) {
            View v{x+.5f,y+.5f,0,0};
            v.stepPhase = phase;
            const int eye = standingEye(world,v)/4;
            v.z = water.floor + eye/512.f;
            for (int i=0;i<8;++i) movePlayer(world,v,dx*.1f,-dy*.1f,0);
            const bool reached = int(v.y)==y+dy && int(v.x)==x+dx;
            check(reached == (eye > rise), "Wrong bank clearance by submerged height");
        }
    }
}
// The previous eye height is 501 at the foot of a 512-unit step.
// A rising walk phase raises it to 521 after the first blocked substep.
void risingStep(const char *dir, bool rd) {
    auto w = smutard::World::load(dir,rd,rd?8:1);
    const int x=rd?61:13, y=rd?6:55;
    const auto &low=w.cells[(y-1)*64+x], &high=w.cells[y*64+x];
    check(high.floor-low.floor==1 && !low.solid && !high.solid, "Missing rising step");
    View v{x+.5f,y-239.f/512,low.floor+501.f/512,0};
    v.stepPhase=1;
    for (int i=0;i<3;++i) {
        movePlayer(w,v,0,-38.f/512,.055f/3);
        check(std::lround((v.y-y)*512)==-239+i*38, "Early step-up on rising eye");
        check(std::lround((v.z-low.floor)*512)==521+(i==2?512:0), "Wrong step-up height");
    }
    for (int i=0;i<8;++i) {
        movePlayer(w,v,0,38.f/512,.055f/3);
        check(std::lround((v.z-low.floor)*512)==521+std::max(0,512-(i+1)*75), "Wrong fall height");
    }
    check(std::lround((v.y-y)*512)==-467, "Stuck after descending");
}
void runAcross(const char *dir, bool rd) {
    auto world = smutard::World::load(dir, rd, rd ? 2 : 8);
    const int x = rd ? 38 : 45, y = rd ? 2 : 52;
    const int dx = rd ? -1 : 0, dy = rd ? 0 : 1;
    const float distance = rd ? 2.f : 3.f;
    View v{x + .5f, y + .5f, 0, float(std::atan2(dy,dx)), 0};
    movePlayer(world, v, 0, 0, 0);
    for (int n = 0; n < 60; ++n) {
        const float amount = distance / 60;
        const float dt = amount / (2 * world.moveSpeed);
        movePlayer(world, v, amount, 0, dt);
        updateFloor(world, v, dt);
    }
    check(std::hypot(v.x - (x + .5f + dx*distance), v.y - (y + .5f + dy*distance)) < .001f,
          "Could not cross the pit at running speed");
    std::cout << (rd ? "RD2" : "Smuta8") << " pit crossed to " << int(v.x) << ',' << int(v.y) << '\n';
}
void currentFrames(const char *dir, bool rd) {
    auto world = smutard::World::load(dir,rd,rd ? 3 : 4);
    auto scene = makeScene(world);
    View camera{world.spawnX,world.spawnY,0,0,0};
    const int size = rd ? 128 : 64;
    const int steps = rd ? 30 : 12;
    int directions = 0;
    for (int tick = 1; tick <= 60; ++tick) {
        updateFloor(world,camera,.055f);
        int frame = rd ? tick % 30 : (tick / 2) % 13;
        check(world.floors.surfaceFrame == frame, "Native current timer mismatch");
        for (const auto &cell : world.cells) {
            if (cell.terrainType != 12 || cell.action == 1000) {
                for (int id : {cell.floorTexture,cell.lowerTexture,cell.lowerTextureX})
                    check(!scene.materials.at(id).scrollFlags, "Water animation leaked into a static material");
                continue;
            }
            const auto &floor = scene.materials.at(cell.floorTexture);
            check(floor.width == size && floor.height == size, "Unexpected water tile size");
            const int flags = cell.scrollFlags & 0x3c00;
            directions |= flags;
            const auto offset = floor.scroll(frame,rd);
            int advance = size/steps*frame;
            int retreat = steps == frame ? 0 : -advance;
            int x = flags == 0x400 ? retreat : flags == 0x800 ? advance : 0;
            int y = flags == 0x1000 ? retreat : flags == 0x2000 ? advance : 0;
            check(offset[0]*size == x && offset[1]*size == y, "Current texture offset mismatch");
            for (int id : {cell.lowerTexture,cell.lowerTextureX}) {
                const auto &bank = scene.materials.at(id);
                const auto delta = bank.scroll(frame,rd);
                check(delta[0] == 0 && delta[1]*bank.height == retreat, "Waterfall did not flow down");
            }
        }
    }
    check(directions == 0x3c00, "Missing current direction");

    // Continue from the existing phase through a fall, waiting and respawn.
    smutard::Gameplay game(world);
    camera.z = world.eyeHeight + world.cells[int(camera.y)*world.width + int(camera.x)].floor;
    for (int tick = 61; tick <= 132; ++tick) {
        if (tick == 64) game.health = 0;
        smutard::InputFrame input{};
        input.use = tick == 125;
        const bool revived = game.playFrame(world,camera,input,.041f,480,false);
        check(revived == (tick == 125), "Unexpected respawn tick");
        check(world.floors.surfaceFrame == (rd ? (tick-1)%30 : ((tick-1)/2)%13),
              "Current advanced on a partial tick");
        game.playFrame(world,camera,input,.014f,480,false);
        check((game.health > 0) == (tick < 64 || tick >= 125),
              "Incorrect respawn during current test");
        check(world.floors.surfaceFrame == (rd ? tick%30 : (tick/2)%13),
              "Current stopped or advanced twice during death");
    }
}

static void portalContacts(smutard::World world, int origin, int dest, int mode) {
    world.objects = std::make_shared<smutard::ObjectSet>(*world.objects);
    auto &set = *world.objects;
    auto trap = set.items.at(0);
    trap.kind = 3;
    trap.action = 0;
    trap.value = -10;
    trap.hidden = false;
    trap.x = dest % world.width + .5f;
    trap.y = dest / world.width + .5f;
    trap.sound = "arrival-trap";
    trap.message.clear();
    set.items.clear();
    set.initialEnemyAliases.clear();
    world.doors = {};
    // As in trace-portal, isolate portal protection from the forward Use lookup.
    for (int tile : {origin,dest}) world.cells.at(tile+1).solid = false;
    world.cells[origin].value = mode;
    auto &type = set.projectiles[2];
    type.singleStep = false;
    type.step = 1.f/world.cellSide;
    world.playerHurtSound = "portal-test";
    View v{origin % world.width + .5f, origin / world.width + .5f,
           world.cells[origin].floor + world.eyeHeight, 0};
    smutard::Gameplay g(world);
    for (bool spawn : {false,true}) {
        auto map = world;
        map.objects = std::make_shared<smutard::ObjectSet>(set);
        auto enemy = trap;
        enemy.kind = 9;
        enemy.symbol = 33;
        enemy.health = 40;
        enemy.hidden = spawn;
        enemy.moveStep = 0;
        map.objects->items = {enemy};
        map.objects->encounterGroups.fill({});
        if (spawn) map.objects->encounterGroups[map.cells[origin].symbol] = "!";
        smutard::Gameplay arriving(map);
        auto camera = v;
        for (int tick = 1; tick <= 52; ++tick) {
            arriving.playFrame(map,camera,{},.055f,480,false);
            check(arriving.enemyAtCell(dest) == (!spawn && tick < 25 ? 0 : -1),
                  "Portal left an enemy symbol at the exit");
            check(arriving.enemyAtCell(origin) == -1 && arriving.enemyHealth[0] == 40 &&
                  !arriving.kills, "Transfer damaged or moved the enemy");
            if (tick >= 25) check(arriving.active[0], "Portal cancelled actor state");
        }
    }
    {
        auto afterDeath = g;
        auto map = world;
        auto camera = v;
        map.spawnYawDegrees = -90; // Face the cleared cell, as in the other probes.
        map.spawnX = camera.x;
        map.spawnY = camera.y;
        afterDeath.health = 0;
        afterDeath.playFrame(map,camera,{},.025f,480,false);
        smutard::InputFrame use;
        use.use = true;
        check(afterDeath.playFrame(map,camera,use,.010f,480,false), "Respawn failed");
        afterDeath.shots.push_back({v.x,v.y,v.z-10.f/world.cellSide,1,0,0,2});
        afterDeath.shots[0].hostile = true;
        afterDeath.shots[0].damage = 7;
        afterDeath.playFrame(map,camera,{},.020f,480,false);
        // The shot is registered last, so it reaches the player before
        // portal immunity starts, on the same boundary as the transfer.
        check(map.floors.teleporting() && afterDeath.shots.empty() && afterDeath.health == 93,
              "Portal and actor clocks diverged after respawn");
    }
    {
        auto map = world;
        map.objects = std::make_shared<smutard::ObjectSet>(set);
        auto source = trap;
        source.x = v.x;
        source.y = v.y;
        source.action = 10;
        source.value = 1;
        map.objects->items = {trap,source};
        smutard::Gameplay arriving(map);
        auto camera = v;
        arriving.playFrame(map,camera,{},.041f,480,false);
        check(!arriving.keys && arriving.active[1], "Picked up key between player ticks");
        arriving.playFrame(map,camera,{},.014f,480,false);
        check(arriving.keys == 1 && !arriving.active[1], "Missed key on portal entry");
        for (int tick = 2; tick <= 25; ++tick)
            arriving.playFrame(map,camera,{},.055f,480,false);
        check(arriving.health == 100 && arriving.active[0], "Trap triggered during transfer");
        arriving.playFrame(map,camera,{},.054f,480,false);
        check(arriving.health == 100 && arriving.active[0], "Trap triggered between player ticks");
        arriving.playFrame(map,camera,{},.001f,480,false);
        check(arriving.health == 90 && !arriving.active[0] && arriving.damageFlash() &&
              soundNames(arriving) == std::vector<std::string>{"arrival-trap"}, "Missing arrival trap");
        arriving.playFrame(map,camera,{},.110f,480,false);
        check(arriving.health == 90 && arriving.soundEvents.empty(), "Repeated arrival trap");
    }
    for (int tick = 0; tick <= 52; ++tick) {
        if (tick) g.playFrame(world,v,{},.055f,480,false);
        const bool protectedNow = tick > 0 && tick < 49;
        check(world.floors.teleporting() == protectedNow, "Wrong portal protection phase");
        check(int(v.y)*world.width + int(v.x) == (tick < 25 ? origin : dest), "Wrong portal position");
        auto probe = g;
        auto map = world;
        auto camera = v;
        auto &shot = probe.shots.emplace_back();
        shot.x = v.x;
        shot.y = v.y;
        shot.z = v.z - 10.f/world.cellSide;
        shot.dx = 1;
        shot.type = 2;
        shot.hostile = true;
        shot.damage = 7;
        probe.update(map,camera,{},.055f);
        check(probe.damageFlash() == !protectedNow, "Wrong flash on portal");
        check(probe.health == (protectedNow ? 100 : 93), "Wrong damage on portal");
        check(probe.soundEvents.size() == size_t(!protectedNow), "Wrong portal hurt sound count");
        check(probe.shots.empty() && probe.impacts.size() == 1 &&
              probe.impacts.front().clip == type.actorImpact, "Portal discarded contact effect");
        if (tick >= 47 && tick <= 49) {
            probe = g;
            map = world;
            probe.shots.push_back({v.x,v.y,v.z-10.f/world.cellSide,1,0,0,2});
            probe.shots[0].hostile = true;
            probe.shots[0].damage = 7;
            probe.playFrame(map,camera,{},.110f,480,false);
            // This freshly inserted flight is the ring head. It tests
            // immunity before the player ends the transfer on tick 49.
            check(probe.health == (tick < 49 ? 100 : 93), "Two-tick frame changed immunity");
            check(probe.soundEvents.size() == size_t(tick == 49), "Lost sound in a two-tick frame");
        }
    }
}

static void currentContacts(smutard::World world, int axis, int sign) {
    world.objects = std::make_shared<smutard::ObjectSet>(*world.objects);
    auto &set = *world.objects;
    set.items.clear();
    set.initialEnemyAliases.clear();
    world.doors = {};
    world.floors = {};
    world.playerHurtSound = "current-test";
    set.projectiles[2].singleStep = false;
    set.projectiles[2].step = 1.f/world.cellSide;
    for (auto &tile : world.cells) {
        tile = {};
        tile.terrainType = 12;
        tile.action = axis;
        tile.value = sign*500;
        tile.ceiling = 4;
    }
    View v{20.5f,20.5f,(int(std::lround(world.eyeHeight*world.cellSide))/4)/world.cellSide,0};
    (axis == 100 ? v.x : v.y) = (sign > 0 ? 21.f : 20.f) - sign*30.f/world.cellSide;
    smutard::Gameplay g(world);
    g.shots.push_back({20.5f,20.5f,100.f/world.cellSide,1,0,0,2});
    g.shots[0].hostile = true;
    g.shots[0].damage = 7;
    smutard::InputFrame input;
    input.yawDelta = .3f;
    g.playFrame(world,v,input,.110f,480,false);
    check(int(axis == 100 ? v.x : v.y) == 20+sign, "Current did not cross cell boundary");
    check(g.health == 93 && g.shots.empty() && g.soundEvents.size() == 1, "Current skipped first contact");
    check(std::abs(v.yaw+.3f) < .0001f, "Repeated mouse turn during a long frame");
}

void floorTests(const char *dir, bool rd) {
    auto world = smutard::World::load(dir, rd, rd ? 2 : 10);
    auto portal = std::find_if(world.cells.begin(), world.cells.end(), [rd](const auto &c) {
        return c.terrainType == 13 && c.value == (rd ? -1 : -2);
    });
    check(portal != world.cells.end(), "Missing portal");
    const int origin = int(portal - world.cells.begin());
    const int dest = world.floors.destinations.at(portal->action);
    check(dest >= 0 && dest != origin, "Invalid destination");
    for (int mode : {-1,-2}) portalContacts(world, origin, dest, mode);
    View v{origin % world.width + .5f, origin / world.width + .5f, 0, 1.2f, 0};
    const int priorEdge = world.light.edge, priorStep = world.light.step;
    updateFloor(world,v,.041f);
    check(world.floors.target < 0 && world.floors.surfaceFrame == 0, "Floor advanced before its first tick");
    updateFloor(world,v,.014f);
    check(world.floors.target == dest && world.floors.surfaceFrame == int(rd), "Portal failed to start on tick one");
    for (int tick = 1; tick <= 49; ++tick) {
        if (tick > 1) updateFloor(world,v,.055f);
        const int eye = tick <= 24 ? 501 - (tick-1)*16 : std::min(501,125 + (tick-25)*16);
        const int location = tick < 25 ? origin : dest;
        check(world.floors.heightOffset == 501-eye && int(v.y)*world.width + int(v.x) == location &&
              world.floors.surfaceFrame == (rd ? tick%30 : (tick/2)%13), "Portal phase differs from native player callback");
        check(std::lround((v.z - world.cells[location].floor) * world.cellSide) == eye,
              "Rendered portal camera height differs from native position");
        const bool bright = !rd && tick >= 25;
        check(world.light.edge == (bright ? 30000 : priorEdge) && world.light.step == (bright ? 30000 : priorStep),
              "Portal changed lighting on the wrong tick");
    }
    check(int(v.y) * world.width + int(v.x) == dest && world.floors.heightOffset == 0 &&
              std::abs(v.z - world.cells[dest].floor - world.eyeHeight) < .001f && v.yaw == 1.2f,
          "Player did not emerge at portal destination");
    if (!rd)
        check(world.light.edge == 30000 && world.light.step == 30000, "Portal lighting mismatch");
    std::cout << (rd ? "RD" : "Smuta") << " portal " << origin % world.width << "," << origin / world.width
              << " -> " << dest % world.width << "," << dest / world.width << '\n';
    world = smutard::World::load(dir, rd, rd ? 3 : 4);
    const auto &cells = world.cells;
    bool testedPlate = false;
    for (const auto &plate : world.doors.sensors) {
        const auto door =
            std::find_if(world.doors.panels.begin(), world.doors.panels.end(),
                         [&](const auto &entry) { return entry.symbol == plate.target && entry.mode != 10; });
        if (door == world.doors.panels.end())
            continue;
        smutard::Gameplay player(world);
        View camera{plate.x + .5f, plate.y + .5f,
                    cells[plate.y * world.width + plate.x].floor + world.eyeHeight, 0};
        auto &state = world.doors.states[plate.target];
        player.playFrame(world,camera,{},.054f,480,false);
        check(state.phase == smutard::DoorState::Closed, "Plate fired before player tick");
        player.playFrame(world,camera,{},.001f,480,false);
        check(state.phase == smutard::DoorState::Opening, "Plate missed player tick");
        const auto sounds = player.soundEvents;
        player.playFrame(world,camera,{},.78f,480,false);
        check(state.phase == smutard::DoorState::Open,
              "Plate did not open its remote door");
        if (!plate.sound.empty()) {
            check(std::any_of(sounds.begin(), sounds.end(), [&](const auto &event) { return event.source.role == smutard::SoundSource::Plate && event.name == plate.sound; }),
                  "Plate activation sound missing");
        }
        state = {};
        camera.x = world.spawnX;
        camera.y = world.spawnY;
        player.playFrame(world,camera,{},.055f,480,false);
        camera.x = plate.x + .5f;
        camera.y = plate.y + .5f;
        player.playFrame(world,camera,{},.055f,480,false);
        check(state.phase == smutard::DoorState::Closed, "Plate opened twice");
        testedPlate = true;
        break;
    }
    check(testedPlate, "Expected remote door sensor");
    for (const int axis : {100, 102}) {
        for (const int sign : {-1, 1}) {
            const auto it = std::find_if(cells.begin(), cells.end(), [axis, sign](const auto &c) {
                return !c.solid && c.terrainType == 12 && c.action == axis && c.value == 500 * sign;
            });
            check(it != cells.end(), "Missing test current");
            currentContacts(world,axis,sign);
            const int i = int(it - cells.begin());
            v = {i % world.width + .5f, i / world.width + .5f, 0, .7f, 0};
            // Start immersed, as the original samples Z before gravity.
            v.z = it->floor + (standingEye(world,v)/4)/world.cellSide;
            const float x = v.x, y = v.y;
            updateFloor(world, v, .055f);
            // The first southbound Smuta current and eastbound RD current
            // meet high banks. At 238 units only 17 units remain from centre.
            const bool bank = i == (rd ? 216 : 544);
            const auto &next = cells[i+sign*(axis == 100 ? 1 : world.width)];
            check(std::lround((next.floor-it->floor)*512) == (bank ? (rd ? 128 : 612) : 0),
                  "Unexpected current geometry");
            const float distance = (bank ? 17 : it->value / 24) / world.cellSide;
            check(std::abs(v.x - x - (axis == 100 ? distance : 0)) < .0001f &&
                      std::abs(v.y - y - (axis == 102 ? distance : 0)) < .0001f,
                  "Current displacement mismatch");
        }
    }
}
// Same boundary samples as trace-portal.py mode 1000, in original world units.
void exitBoundary(const char *dir, bool rd) {
    auto w = smutard::World::load(dir,rd);
    const int cell = 20*w.width+20;
    for (int i = cell-1; i <= cell+1; ++i) {
        w.cells[i] = {};
        w.objects->exits[i] = i == cell;
    }
    w.cells[cell].terrainType = 12;
    w.cells[cell].action = 1000;
    w.cells[cell].symbol = '#';
    w.objects->exitSounds['#'] = "exit";
    for (int eye : {500,501,521,661}) {
        w.eyeHeight = eye / w.cellSide;
        for (int height : {eye+1,eye,eye-1,eye/4+1,eye/4,eye/4-1}) {
            for (int x : {10239,10240,10496,10751,10752}) {
                smutard::Gameplay g(w);
                View v{x / w.cellSide,10496 / w.cellSide,height / w.cellSide,0};
                g.update(w,v,{},0);
                const bool on = x >= 10240 && x < 10752;
                const bool immersed = rd ? height < eye : height == eye/4;
                check(g.exitReached == (on && immersed), "Wrong exit boundary");
                check(bool(exitSoundEvent(g)) == on, "Wrong exit audio boundary");
            }
        }
    }
}
void sharedPlate(const char *dir) {
    auto w = smutard::World::load(dir,false,3,1);
    smutard::Gameplay g(w);
    const auto &group = w.objects->encounterGroups['V'];
    check(group.size() == 4, "Expected four actors on V");
    auto &door = w.doors.states['B'];
    int visits = 0;
    for (const auto &plate : w.doors.sensors) {
        if (plate.symbol != 'V') continue;
        View v{plate.x + .5f, plate.y + .5f,
               w.cells[plate.y*w.width+plate.x].floor + w.eyeHeight, 0};
        g.playFrame(w,v,{},.054f,480,false);
        check(door.phase == smutard::DoorState::Closed, "Early shared door");
        for (unsigned char symbol : group) {
            const auto it = std::find_if(g.actors.begin(),g.actors.end(),[&](const auto &a) {
                return a.kind == 9 && a.symbol == symbol;
            });
            check(it != g.actors.end() && g.active[it-g.actors.begin()] == bool(visits),
                  "Unexpected group before tick");
        }
        g.playFrame(w,v,{},.001f,480,false);
        check(door.phase == (visits ? smutard::DoorState::Closed : smutard::DoorState::Opening),
              "Shared plate door activation");
        for (unsigned char symbol : group) {
            const auto it = std::find_if(g.actors.begin(),g.actors.end(),[&](const auto &a) {
                return a.kind == 9 && a.symbol == symbol;
            });
            check(it != g.actors.end() && g.active[it-g.actors.begin()], "Missing plate enemy");
        }
        door = {};
        ++visits;
    }
    check(visits == 2 && g.kills == 0, "Shared plate repeated group");
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 3)
        return 2;
    try {
        const auto smuta = smutard::World::load(argv[1], false);
        View v{smuta.spawnX, smuta.spawnY, 0, 0, 0};
        walk(smuta, v, 0, -.05f, 120);
        check(std::abs(v.y - 53.5f) < .001f && std::abs(v.z - 1.5f - smuta.eyeHeight) < .001f,
              "Could not descend from the starting platform");
        walk(smuta, v, 0, .05f, 100);
        check(v.y < 55 && v.y > 54.5f, "Climbed back up the 768-unit ledge");
        walk(smuta, v, .05f, 0, 40);
        check(std::abs(v.x - 33.5f) < .001f, "Could not slide alongside the ledge");
        std::cout << "Smuta drop 1536 -> 768, return blocked at y=" << v.y << ", strafe x=" << v.x << '\n';
        const auto rd = smutard::World::load(argv[2], true);
        v = {rd.spawnX, rd.spawnY, 0, 0, 0};
        walk(rd, v, .05f, 0, 40);
        walk(rd, v, 0, -.05f, 40);
        check(std::abs(v.y - 58.5f) < .001f && std::abs(v.z - .25f - rd.eyeHeight) < .001f,
              "RD street descent failed");
        walk(rd, v, 0, .05f, 40);
        check(std::abs(v.y - 60.5f) < .001f && std::abs(v.z - .375f - rd.eyeHeight) < .001f,
              "RD curb step-up failed");
        std::cout << "RD street 192 -> 128 -> 192, final (" << v.x << ", " << v.y << ")\n";
        doorCommands(argv[1], false);
        doorCommands(argv[2], true);
        currentFrames(argv[1], false);
        currentFrames(argv[2], true);
        exitBoundary(argv[1],false);
        exitBoundary(argv[2],true);
        sharedPlate(argv[1]);
        floorTests(argv[1], false);
        floorTests(argv[2], true);
        climbFromWater(argv[1], false);
        climbFromWater(argv[2], true);
        risingStep(argv[1], false);
        risingStep(argv[2], true);
        runAcross(argv[1], false);
        runAcross(argv[2], true);
        const auto secret = smutard::World::load(argv[1], false, 4);
        v = {19.5f,44.5f,0,0,0};
        check(secret.cells[44*64+20].solid && secret.cells[44*64+20].passableWall,
              "Hidden passage must still render as a wall");
        walk(secret, v, .05f, 0, 40);
        check(std::abs(v.x - 21.5f) < .001f, "Smuta4 hidden passage is blocked");
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
