#include "sound-check.hpp"
#include "../../src/scene.hpp"
#include "../../src/frontend.hpp"
#include "../../src/gameplay.hpp"
#include "../../src/input.hpp"
#include "../../src/render.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace smutard;

static void checkSharedSpawn(const World &level, int symbol, int oldCell, int spawn) {
    for (int parts : {1,3,7}) {
        auto world = level;
        const auto &set = *world.objects;
        Gameplay game(world);
        const int n = game.enemyAtCell(spawn);
        if (!set.initialEnemyAliases.empty() || game.enemyAtCell(oldCell) >= 0 ||
            set.totalEnemies != 69 || n < 0 || set.items[n].symbol != symbol ||
            std::count_if(set.items.begin(),set.items.end(),[&](const auto &other) {
                return other.kind == 9 && other.symbol == symbol;
            }) != 1)
            throw std::runtime_error("Wrong enemy placement on Smuta 7-1");
        const int hp = game.enemyHealth[n];
        const float floor = world.cells[oldCell].floor;
        View view{oldCell%64-.5f, oldCell/64+.5f, floor+world.eyeHeight, 0};
        InputFrame input{};
        input.keyboardMovement = true;
        input.forward = 1;
        game.shots.push_back({view.x+1,view.y,floor+.05f,1,0,0,1,0,false,-1,500});
        for (int i=0; i<8*parts; ++i)
            game.playFrame(world,view,input,.055f/parts,480,false);
        if (game.enemyHealth[n]!=hp || view.x < oldCell%64+.5f)
            throw std::runtime_error("Invisible obstruction on Smuta 7-1");
        // A second hit can only score again if another enemy entered the cell.
        world = level;
        Gameplay combat(world);
        const auto &a = set.items[n];
        if (world.cells.at(spawn-128).solid || world.cells.at(spawn-64).solid)
            throw std::runtime_error("Blocked view of the level 7 encounter");
        View observer{a.x,a.y-2,a.baseZ+world.eyeHeight,1.57079633f};
        int next = -1;
        for (int tick=0; tick<48; ++tick) {
            if (tick==32) {
                next=combat.enemyAtCell(spawn);
                if (combat.active[n] || combat.kills!=1 ||
                    (symbol==198 ? next<0 || combat.actors[next].symbol!=203 : next>=0))
                    throw std::runtime_error("Wrong occupant before the second hit on Smuta 7-1");
            }
            if (tick==0 || tick==32)
                combat.shots.push_back({a.x,a.y,a.baseZ+.05f,1,0,0,1,0,false,-1,500});
            for (int i=0; i<parts; ++i)
                combat.playFrame(world,observer,{},.055f/parts,480,false);
        }
        if (combat.active[n] || combat.enemyHealth[n] || combat.kills!=1+int(next>=0) ||
            (next>=0 && (combat.active[next] || combat.enemyHealth[next])))
            throw std::runtime_error("Wrong death count on Smuta 7-1");
    }
}

static bool checkHazard(World &world, int level) {
    const auto &set = *world.objects;
    const auto item = std::find_if(set.items.begin(),set.items.end(),[&](const LevelObject &obj) {
        const int x = int(obj.x), y = int(obj.y), cell = y * world.width + x;
        return obj.kind == 3 && obj.action == 0 && obj.value < 0 && x + 1 < world.width &&
               world.cells[cell].floor == world.cells[cell+1].floor &&
               (x != int(world.spawnX) || y != int(world.spawnY));
    });
    if (item == set.items.end()) return false;
    const int index = int(item - set.items.begin());
    const auto &cell = world.cells[int(item->y) * world.width + int(item->x)];
    const int height = int(std::lround(set.frames[set.clips[item->clip].firstFrame].height *
                                       item->unitsPerPixel * world.cellSide));
    const int limit = std::max(100,height / 2);
    for (bool low : {false,true}) {
        Gameplay game(world);
        View view{world.spawnX,world.spawnY,world.eyeHeight,0,0};
        const float altitude = cell.floor + (limit - int(low)) / world.cellSide;
        game.shots.push_back({item->x,item->y,altitude,1,0,0,1});
        game.update(world,view,{},.056f);
        if (game.active[index] == low || (low && game.spriteFrame[index] >= 0))
            throw std::runtime_error("Wrong projectile height test on harmful pickup");
        if (low && (game.impacts.empty() || game.impacts.front().clip != set.projectiles[1].wallImpact))
            throw std::runtime_error("Missing surface impact on harmful pickup");
        view.x = item->x;
        view.y = item->y;
        const int before = game.health;
        game.update(world,view,{},0);
        if (game.health != (low ? before : std::max(0,before + item->value)))
            throw std::runtime_error("Wrong contact damage after shooting pickup");
        if (game.damageFlash() == low) throw std::runtime_error("Wrong pickup flash");
        game.update(world, view, {}, .040f);
        if (game.damageFlash() == low) throw std::runtime_error("Flash ended early");
        game.update(world, view, {}, .015f);
        if (game.damageFlash()) throw std::runtime_error("Flash did not end");
    }
    // Damage at 55 ms must expire at 110 ms, including when a frame
    // straddles the pickup callback rather than ending on it.
    for (float first : {.055f,.075f,.100f,.109f}) {
        auto map=world;
        Gameplay game(map);
        View view{item->x,item->y,cell.floor+world.eyeHeight,0,0};
        game.playFrame(map,view,{},first,240,false);
        if (game.active[index] || game.health!=std::max(0,100+item->value) || !game.damageFlash())
            throw std::runtime_error("Missed pickup damage during long frame");
        game.playFrame(map,view,{},.109f-first,240,false);
        if (!game.damageFlash()) throw std::runtime_error("Pickup flash ended before 54 ms");
        game.playFrame(map,view,{},.001f,240,false);
        if (game.damageFlash()) throw std::runtime_error("Pickup flash exceeded 55 ms");
    }
    std::cout << "Harmful pickup on level " << level << ", threshold " << limit << " verified\n";
    return true;
}

static void checkActorDirections(World &world) {
    Gameplay game(world);
    const auto &set = *world.objects;
    const auto found = std::find_if(game.actors.begin(),game.actors.end(),[&](const auto &actor) {
        return actor.kind == 9 && set.clips[actor.clip].angleStep == 45;
    });
    if (found == game.actors.end()) throw std::runtime_error("Missing directional actor");
    const auto index = std::size_t(found-game.actors.begin());
    game.active[index] = true;
    const auto &clip = set.clips[found->clip];
    found->x = 30.5f;
    found->y = 30.5f;
    struct Sample { int dx, dy, heading, direction; };
    for (auto sample : {Sample{213,512,0,0}, {216,512,0,1}, {-216,512,0,7},
                        {216,-512,0,3}, {-216,-512,0,5}, {512,213,0,2},
                        {512,216,0,1}, {213,512,45,1}, {0,0,90,0}}) {
        found->yawDegrees = sample.heading;
        View view{found->x - sample.dx/world.cellSide,found->y - sample.dy/world.cellSide,1,0,0};
        game.update(world,view,{},0);
        if (game.spriteFrame[index] != clip.firstFrame + sample.direction * clip.framesPerDirection)
            throw std::runtime_error("Wrong directional enemy sprite at sector boundary");
    }
}
static void checkEncounter(World &world, bool rd, bool aimDown = false, int fireTick = 80) {
    // These are occupied cells in the supplied Level 1, difficulty 1.
    const float enemyX = rd ? 9.5f : 20.5f, enemyY = 61.5f;
    Gameplay game(world);
    const auto target = std::find_if(game.actors.begin(), game.actors.end(), [&](const LevelObject &a) {
        return a.kind == 9 && a.x == enemyX && a.y == enemyY;
    });
    if (target == game.actors.end())
        throw std::runtime_error("Missing reference enemy");
    const auto index = std::size_t(target - game.actors.begin());
    View view{world.spawnX, world.spawnY, 0, 0, 0};
    InputFrame input;
    for (const auto &a : game.actors) {
        if (a.kind != 3 || (a.action != 51 && a.action != 52))
            continue;
        view.x = a.x;
        view.y = a.y;
        game.update(world, view, input, 0);
        if (game.weapon)
            break;
    }
    if (!game.weapon || game.hudFrame < 0)
        throw std::runtime_error("Weapon pickup failed");
    if (target->hidden) {
        const auto &objects = *world.objects;
        const auto sensor = std::find_if(world.cells.begin(), world.cells.end(), [&](const Cell &c) {
            return c.terrainType == 13 &&
                   objects.encounterGroups[c.symbol].find(char(target->symbol)) != std::string::npos;
        });
        if (sensor == world.cells.end() || game.active[index])
            throw std::runtime_error("Invalid hidden encounter");
        const int cell = int(sensor - world.cells.begin());
        view.x = cell % world.width + .5f;
        view.y = cell / world.width + .5f;
        game.update(world, view, input, 0);
        if (!game.active[index])
            throw std::runtime_error("Encounter sensor did not place the enemy");
    }
    // After the approach step the low RD target can be below the 30-degree
    // correction limit. Test both a longer approach and manual downward aim.
    view.x = enemyX + (rd && !aimDown ? 1.2f : 1.f);
    view.y = enemyY;
    view.z = world.cells[int(view.y) * world.width + int(view.x)].floor + world.eyeHeight;
    bool moved = false, fired = false;
    for (int tick = 0; tick < 500; ++tick) {
        const auto &enemy = game.actors[index];
        view.yaw = std::atan2(enemy.y - view.y, enemy.x - view.x);
        input.fire = tick >= fireTick;
        if (input.fire && aimDown) view.setHorizon(-96,480);
        game.update(world, view, input, .041f);
        for (const auto &shot : game.shotEvents)
            if (!shot.hostile)
                fired = true;
        for (std::size_t i = 0; i < world.objects->items.size(); ++i) {
            const auto &original = world.objects->items[i];
            const auto &now = game.actors[i];
            moved |= std::hypot(now.x - original.x, now.y - original.y) > .05f;
        }
        if (game.enemyHealth[index] == 0 && game.health > 0 && game.health < 100 && fired) {
            std::cout << (rd ? "RD" : "Smuta") << " encounter tick " << tick << ", enemy HP "
                      << target->health << " -> 0, other movement " << moved << ", player HP 100 -> "
                      << game.health << '\n';
            const auto &drop = world.objects->drops[enemy.drop];
            const int deathClip = enemy.deathClip;
            const auto &clip = world.objects->clips[deathClip];
            const double atHit = double(.041f) * 1000 * (tick + 1);
            const auto deathTick = int(atHit / 55);
            if (game.spriteFrame[index] != clip.firstFrame)
                throw std::runtime_error("Lethal hit did not select the first death frame");
            for (int step = 1; step <= 880; ++step) {
                game.update(world, view, InputFrame{}, .005f);
                int age = int((atHit + step * double(.005f) * 1000) / 55) - deathTick + 1;
                // At input 80 the fifth flight expires before the tail of
                // the ring on visit 12. See trace-enemy-order.py --death-tail.
                if (rd && aimDown && fireTick == 80 && age >= 12) --age;
                int expected = -1;
                for (int n = 0; n + 1 < clip.framesPerDirection; ++n) {
                    const int duration = 1 + world.objects->durationMs[clip.firstFrame + n] * 24 / 1000;
                    if (age < duration) {
                        expected = clip.firstFrame + n;
                        break;
                    }
                    age -= duration;
                }
                if (game.spriteFrame[index] != expected || game.active[index] != (expected >= 0))
                    throw std::runtime_error("Enemy death frame at step "+std::to_string(step)+" expected "+std::to_string(expected)+" got "+std::to_string(game.spriteFrame[index]));
            }
            auto placed = std::find_if(game.actors.begin() + world.objects->items.size(), game.actors.end(),
                                       [&](const LevelObject &item) {
                                           return item.clip == drop.clip && item.action == drop.action;
                                       });
            if (drop.clip < 0 || placed == game.actors.end() || game.active[index])
                throw std::runtime_error("Death animation or original item drop failed");
            std::cout << "Death animation and drop action " << drop.action << " verified\n";
            return;
        }
        if (!game.health)
            break;
    }
    throw std::runtime_error("Reference encounter did not complete");
}

static bool checkRepeatedEncounter(World &world, int level) {
    const auto &objects = *world.objects;
    for (std::size_t n = 0; n < objects.items.size(); ++n) {
        const auto &enemy = objects.items[n];
        if (!enemy.hidden)
            continue;
        int first = -1, second = -1;
        for (std::size_t cell = 0; cell < world.cells.size(); ++cell) {
            const auto &floor = world.cells[cell];
            if (floor.terrainType != 13 ||
                objects.encounterGroups[floor.symbol].find(char(enemy.symbol)) == std::string::npos)
                continue;
            if (first < 0)
                first = int(cell);
            else if (floor.symbol != world.cells[first].symbol) {
                second = int(cell);
                break;
            }
        }
        if (second < 0)
            continue;
        Gameplay game(world);
        auto trigger = [&](int cell) {
            View view{cell % world.width + .5f, cell / world.width + .5f, world.eyeHeight, 0, 0};
            game.update(world, view, InputFrame{}, 0);
        };
        trigger(first);
        if (!game.active[n])
            continue;
        int type = 0;
        for (int id = 1; id < 10; ++id)
            if (objects.projectiles[id].clip >= 0 && !objects.projectiles[id].singleStep &&
                objects.projectiles[id].damage > 0) {
                type = id;
                break;
            }
        if (!type)
            continue;
        const int repeats = 1 + enemy.health / objects.projectiles[type].damage;
        for (int i = 0; i < repeats; ++i)
            game.shots.push_back({enemy.x, enemy.y, enemy.baseZ + .01f, 0, 0, 0, type, 0, false});
        View away{world.spawnX, world.spawnY, world.eyeHeight, 0, 0};
        game.update(world, away, InputFrame{}, .0551f);
        if (game.enemyHealth[n] > 0)
            continue;
        const int beforeDeathAnimation = game.kills;
        for (int tick = 0; tick < 60; ++tick)
            game.update(world, away, InputFrame{}, .055f);
        if (game.kills <= beforeDeathAnimation && enemy.moveStep > 0)
            throw std::runtime_error("Missing kill after death animation");
        trigger(first);
        if (game.active[n])
            throw std::runtime_error("Spent trigger revived an enemy");
        const auto placements = game.actors.size();
        trigger(second);
        if (!game.active[n] || game.enemyHealth[n] != enemy.health || game.actors.size() != placements)
            throw std::runtime_error("Second trigger failed to restore original enemy");
        std::cout << "Repeated encounter on level " << level << ", symbol " << int(enemy.symbol)
                  << " verified\n";
        return true;
    }
    return false;
}

// Replay each death shot separately against the same moving player. Retain the
// map geometry, excluding other actors so that each contact has a unique cause.
static void checkPlateCrossing(World room, const LevelObject &target) {
    room.objects = std::make_shared<ObjectSet>(*room.objects);
    room.objects->items.clear();
    room.objects->initialEnemyAliases.clear();
    room.objects->encounterGroups.fill({});
    const auto units = [&](float v) { return std::lround(v * room.cellSide); };
    for (int y = 5; y <= 9; ++y)
        for (int x = 20; x <= 24; ++x) {
            const auto &cell = room.cells[y * room.width + x];
            std::cout << "surface " << x << ' ' << y << ' ' << units(cell.floor) << ' '
                      << units(cell.ceiling-cell.floor) << ' ' << cell.solid << ' ' << cell.sightFlags << '\n';
        }
    // The final player sample is in row 9, so its Use probe reaches row 10.
    const auto &ahead = room.cells[10 * room.width + 23];
    std::cout << "ahead " << ahead.solid << ' ' << ahead.sightFlags << ' ' << ahead.wallTexture << '\n';
    for (int heading = 0; heading < 360; heading += 30) {
        const float radians = (heading + 90) * 3.14159265359f / 180.f;
        View player{23.5f,6.25f,room.cells[6*room.width+23].floor + room.eyeHeight,1.57079633f,0};
        auto world = room;
        Gameplay walk(world);
        for (int i = 0; i <= 16; ++i) {
            if (i < 16) {
                InputFrame command{};
                command.forward = 1;
                walk.playFrame(world,player,command,.055f,768,false);
            } else {
                // Keep the original wall probe after the stride correction.
                player.y = 4712.f/room.cellSide;
            }
            auto copy = world;
            auto view = player;
            Gameplay probe(copy);
            const auto z = target.baseZ + target.muzzleHeight;
            probe.shots.push_back({target.x,target.y,z,std::cos(radians),std::sin(radians),0,target.shotType,0,true});
            probe.update(copy,view,{},.055f);
            std::cout << "cross " << heading << ' ' << units(z) << ' ' << units(player.x) << ' '
                      << units(player.y) << ' ' << units(player.z) << ' ' << standingEye(world,player)
                      << ' ' << probe.health << '\n';
        }
    }
}

static bool checkDeathBurst(World &world, int level, bool plate = false) {
    Gameplay game(world);
    for (std::size_t cell = 0; cell < world.cells.size(); ++cell) {
        if (world.cells[cell].terrainType == 13) {
            View sensor{float(cell % world.width) + .5f, float(cell / world.width) + .5f, 0, 0, 0};
            game.update(world, sensor, {}, 0);
        }
    }
    const auto &objects = *world.objects;
    for (std::size_t n = 0; n < game.actors.size(); ++n) {
        const auto target = game.actors[n];
        if (plate && (target.x != 22.5f || target.y != 7.5f || target.symbol != 143)) continue;
        if (target.kind != 9 || !game.active[n] || target.moveStep || !target.shotType ||
            objects.projectiles[target.shotType].clip < 0)
            continue;
        auto incoming = std::find_if(objects.projectiles.begin(), objects.projectiles.end(),
            [](const ProjectileType &p) { return p.clip >= 0 && p.damage && !p.singleStep; });
        if (incoming == objects.projectiles.end())
            continue;
        const int id = int(incoming - objects.projectiles.begin());
        game.enemyHealth[n] = 1;
        game.shots.push_back({target.x, target.y, target.baseZ + .01f, 0, 0, 0, id, 0});
        View away{world.spawnX, world.spawnY, world.eyeHeight, 0, 0};
        game.update(world, away, {}, .0551f);
        if (game.enemyHealth[n] != 0)
            continue;
        if (plate && objects.projectiles[target.shotType].damage != 50)
            throw std::runtime_error("Wrong damage for the stationary enemy on 7-1");
        if (plate)
            std::cout << "Plate actor " << n << " at " << target.x << ',' << target.y
                      << " damage " << int(objects.projectiles[target.shotType].damage) << '\n';
        if (plate) checkPlateCrossing(world,target);
        // Creation is immediate, but the live queue can defer some flights.
        auto next = game;
        for (int tick = 0; tick < 5; ++tick) next.update(world,away,{},.055f);
        if (std::any_of(next.shots.begin(),next.shots.end(),[&](const auto &p){return p.owner == int(n);}))
            throw std::runtime_error("Death burst failed to drain");
        // Follow the burst in a one-cell room with the same level's projectile definitions.
        World room = world;
        room.objects = std::make_shared<ObjectSet>(objects);
        room.objects->items.clear();
        room.objects->initialEnemyAliases.clear();
        room.doors = {};
        for (auto &cell : room.cells) {
            cell = {};
            cell.ceiling = 0;
        }
        room.cells[20 * room.width + 20].ceiling = 2;
        auto isolated = target;
        isolated.x = isolated.y = 20.5f;
        isolated.baseZ = 0;
        isolated.muzzleHeight = 401.f / world.cellSide;
        isolated.hidden = false;
        isolated.health = 1;
        if (isolated.deathClip < 0) throw std::runtime_error("Missing death clip in burst fixture");
        room.objects->items = {isolated};
        room.objects->encounterGroups.fill({});
        auto &parent = room.objects->projectiles[id];
        parent.wallImpact = objects.projectiles[target.shotType].wallImpact;
        const auto &parentClip = objects.clips[parent.clip];
        room.objects->durationMs[parentClip.firstFrame + 1 % parentClip.framesPerDirection] = 1000;
        Gameplay flight(room);
        flight.shots.push_back({20.5f,20.5f,.01f,0,0,0,id});
        int launches = 0;
        const int speed = int(std::lround(objects.projectiles[target.shotType].step * world.cellSide));
        std::array<bool, 12> directions{};
        for (const auto &shot : game.shotEvents) {
            if (shot.owner != int(n)) continue;
            const float units = std::atan2(shot.dy,shot.dx) * 6.f / 3.14159265359f;
            const int direction = int(std::lround(units));
            auto &seen = directions[(direction + 12) % 12];
            if (seen || std::abs(units-direction) > .0001f || !shot.hostile || shot.type != target.shotType ||
                shot.x != target.x || shot.y != target.y || shot.z != target.baseZ + target.muzzleHeight || shot.dz != 0)
                throw std::runtime_error("Incorrect radial shot");
            const int heading = (direction + 9) % 12;
            if (heading != launches++ || shot.displayed < 0 ||
                shot.delayMs != objects.durationMs.at(shot.displayed))
                throw std::runtime_error("Incorrect burst order or initial frame delay");
            seen = true;
        }
        if (!std::all_of(directions.begin(), directions.end(), [](bool found) { return found; }))
            throw std::runtime_error("Incomplete death burst");
        flight.update(room, away, {}, .041f);
        if (!flight.impacts.empty() || flight.shots.size() != 1)
            throw std::runtime_error("Burst moved before first tick");
        Gameplay open = flight;
        for (int capacity : {1,2,6,12,13}) {
            auto limited = flight;
            const auto saved = room.objects->reservedSymbols;
            room.objects->reservedSymbols.set();
            for (int j=0; j<capacity; ++j) room.objects->reservedSymbols.reset(2*j);
            limited.update(room,away,{},.0141f);
            room.objects->reservedSymbols = saved;
            if (int(limited.shotEvents.size()) != capacity || int(limited.flightSlots().size()) != capacity)
                throw std::runtime_error("Death burst exceeded available symbols");
        }
        flight.update(room, away, {}, .0141f);
        if (!flight.shots.empty() || flight.impacts.size() != 13) throw std::runtime_error("Missing radial impacts");
        for (std::size_t i = 1; i < flight.impacts.size(); ++i) {
            const auto &shot = flight.impacts[i];
            std::cout << (plate ? "plate " : "burst ") << objects.raisingDead << ' ' << world.cellSide << ' ' << speed << ' '
                      << std::lround(shot.x * world.cellSide) << ' ' << std::lround(shot.y * world.cellSide)
                      << ' ' << std::lround(shot.z * world.cellSide) << ' ' << shot.delayMs << '\n';
        }
        for (auto &cell : room.cells) cell.ceiling = 2;
        for (bool retained : {true,false}) {
            if (!retained) parent.wallImpact = -1;
            auto empty = open;
            for (int tick = 1; tick <= 5; ++tick) {
                empty.update(room,away,{},tick == 1 ? .0141f : .055f);
                if (empty.impacts.size() != std::size_t(retained) ||
                    empty.shotEvents.size() != (tick == 1 ? 13u : 0u))
                    throw std::runtime_error("Bad burst registration or parent contact");
                std::cout << (plate ? "plate-drain " : "drain ") << int(objects.raisingDead) << ' ' << int(retained) << ' '
                          << tick << ' ' << empty.shots.size() << '\n';
                for (std::size_t j = 0; j < empty.shots.size(); ++j) {
                    const auto &shot = empty.shots[j];
                    if (shot.x != isolated.x || shot.y != isolated.y ||
                        shot.flightId != 14 - empty.shots.size() + j)
                        throw std::runtime_error("Wrong deferred burst order");
                }
            }
            if (!empty.shots.empty()) throw std::runtime_error("Burst did not finish in empty space");
        }
        std::cout << "Twelve radial shots verified on level " << level << ", symbol " << int(target.symbol) << '\n';
        return true;
    }
    return false;
}

static void checkKeyCarrier(const char *dir) {
    for (int difficulty = 1; difficulty <= 3; ++difficulty) {
        auto world = World::load(dir, false, 10, difficulty);
        const auto &group = world.objects->encounterGroups['@'];
        if (std::count(group.begin(),group.end(),char(0xe9)) != 1)
            throw std::runtime_error("Expected one yellow key carrier on the level 10 plate");
        Gameplay game(world);
        auto actor = std::find_if(game.actors.begin(),game.actors.end(),
            [](const LevelObject &a) { return a.kind == 9 && a.symbol == 0xe9; });
        auto tile = std::find_if(world.cells.begin(),world.cells.end(),
            [](const Cell &c) { return c.terrainType == 13 && c.symbol == '@'; });
        if (actor == game.actors.end() || tile == world.cells.end()) throw std::runtime_error("Missing level 10 encounter");
        auto index = std::size_t(actor-game.actors.begin());
        int cell = int(tile-world.cells.begin());
        View v{float(cell%world.width)+.5f,float(cell/world.width)+.5f,0,0,0};
        game.update(world,v,{},0);
        if (!game.active[index] || game.enemyHealth[index]!=actor->health || world.objects->drops[actor->drop].value!=1)
            throw std::runtime_error("Missing yellow key carrier");
        game.enemyHealth[index] = 1;
        game.update(world,v,{},0);
        if (game.enemyHealth[index]!=1) throw std::runtime_error("Carrier triggered repeatedly");
    }
    std::cout << "Automatic level 10 key encounter verified on all difficulties\n";
}

int main(int argc, char **argv) {
    if (argc != 3) {
        std::cerr << "usage: check-gameplay <smuta install> <rd install>\n";
        return 2;
    }
    try {
        checkKeyCarrier(argv[1]);
        for (int game = 0; game < 2; ++game) {
            const bool rd = game != 0;
            bool repeated = false, burst = false, hazard = false;
            const int levels = rd ? 11 : 10, difficulties = rd ? 1 : 3;
            for (int d = 1; d <= difficulties; ++d)
                for (int n = 1; n <= levels; ++n) {
                    auto world = World::load(argv[game + 1], rd, n, d);
                    int breakable = 0;
                    for (const auto &panel : world.doors.panels) {
                        if (panel.mode != 10) continue;
                        ++breakable;
                        auto doors = world.doors;
                        const float x = panel.x + .5f, y = panel.y + .5f;
                        if (panel.type != 7 || panel.objectFlags != 72 || !doors.blocks(x,y,0) ||
                            !doors.hit(x,y) || doors.blocks(x,y,0) || doors.hit(x,y))
                            throw std::runtime_error("Wrong response to repeated panel hit");
                    }
                    const int expected = rd ? 0 : (n == 7 || n == 10) ? 7 : n == 9 ? 2 : 0;
                    if (breakable != expected)
                        throw std::runtime_error("Unexpected number of breakable cells");
                    if (!hazard)
                        hazard = checkHazard(world,n);
                    if (!burst)
                        burst = checkDeathBurst(world, n);
                    if (!rd && d == 1 && n == 7 && !checkDeathBurst(world, n, true))
                        throw std::runtime_error("No stationary enemy near the last plate on 7-1");
                    if (!repeated)
                        repeated = checkRepeatedEncounter(world, n);
                    const auto &set = *world.objects;
                    if (!rd && n == 7 && d == 1) {
                        checkSharedSpawn(world,198,11*64+28,20*64+43);
                        checkSharedSpawn(world,211,19*64+35,50*64+21);
                    }
                    const auto exit = std::find(set.exits.begin(), set.exits.end(), 1);
                    if (set.items.empty() || exit == set.exits.end())
                        throw std::runtime_error("Incomplete level");
                    const int cell = int(exit - set.exits.begin());
                    Gameplay play(world);
                    View view{cell % world.width + .5f, cell / world.width + .5f,
                              world.cells[cell].floor + world.eyeHeight, 0, 0};
                    play.update(world, view, InputFrame{}, 0);
                    if (play.exitReached)
                        throw std::runtime_error("Exit activated above the floor");
                    const auto &exitSound = set.exitSounds[world.cells[cell].symbol];
                    if (exitSound.empty() || !exitSoundEvent(play) ||
                        exitSoundEvent(play)->name != exitSound)
                        throw std::runtime_error("Missing exit sound during descent");
                    view.z -= world.eyeHeight / 4;
                    play.update(world, view, InputFrame{}, 0);
                    if (play.exitReached != rd)
                        throw std::runtime_error("Wrong exit threshold during descent");
                    view.z = world.cells[cell].floor +
                             (int(std::lround(world.eyeHeight * world.cellSide)) / 4) / world.cellSide;
                    play.update(world, view, InputFrame{}, 0);
                    if (!play.exitReached || play.active.size() != set.items.size())
                        throw std::runtime_error("Invalid object state");
                    {
                        auto map = world;
                        Gameplay step(map);
                        auto camera = view;
                        step.playFrame(map,camera,{},.054f,480,false);
                        if (step.exitReached || exitSoundEvent(step))
                            throw std::runtime_error("Exit before player tick");
                        step.playFrame(map,camera,{},.001f,480,false);
                        if (!step.exitReached || !exitSoundEvent(step) ||
                            exitSoundEvent(step)->name != exitSound)
                            throw std::runtime_error("Exit missed player tick");
                    }
                    if (n == 1 && d == 1) {
                        if (!rd &&
                            world.frontend->difficulty(0).pixels == world.frontend->difficulty(2).pixels)
                            throw std::runtime_error("Difficulty selection does not move");
                        checkActorDirections(world);
                        checkEncounter(world, rd);
                        if (rd) {
                            checkEncounter(world, rd, true);
                            checkEncounter(world, rd, true, 85);
                        }
                    }
                }
            if (!hazard) throw std::runtime_error("No harmful pickup verified");
            if (!burst) throw std::runtime_error("No stationary enemy death verified");
            if (!repeated)
                throw std::runtime_error("Missing repeated encounter coverage");
            std::cout << (rd ? "RD" : "Smuta") << ": loaded " << levels * difficulties
                      << " level variants and activated every tested exit\n";
        }
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
