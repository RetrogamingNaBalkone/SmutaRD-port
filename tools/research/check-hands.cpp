#include "sound-check.hpp"
#include "../../src/gameplay.hpp"
#include "../../src/frontend.hpp"
#include "../../src/input.hpp"
#include "../../src/scene.hpp"
#include <algorithm>
#include <cassert>
#include <fstream>
#include <iostream>

using namespace smutard;

static LevelObject pickupAt(const ObjectSet &set, const View &view) {
    auto it = std::find_if(set.items.begin(),set.items.end(),[](const auto &a){ return a.kind == 3; });
    if (it == set.items.end()) throw std::runtime_error("Missing supply fixture");
    auto item = *it;
    item.x = view.x;
    item.y = view.y;
    return item;
}

static void inventory(World world, const View &view) {
    world.objects = std::make_shared<ObjectSet>(*world.objects);
    auto &set = *world.objects;
    const bool rd = set.raisingDead;
    const auto first = set.clips[set.weaponClips[1]].firstFrame;
    set.clips[set.weaponClips[1]].count = 4;
    for (int i = 0; i < 4; ++i) set.durationMs.at(first+i) = 55;
    set.fireFrame[1] = 2;
    set.weaponCapacity[2] = 20;
    set.items = {pickupAt(set,view)};
    set.initialEnemyAliases.clear();
    for (int reserve : {0, 1, 23}) {
        Gameplay g(world);
        g.rules.poleaxeCharge = false;
        g.active[0] = false;
        assert(!g.selectWeapon(1));
        g.owned[1] = true;
        g.ammo[1] = reserve;
        g.cycleWeapon(1);
        assert(g.weapon == 1 && g.displayedAmmo() < 0);
        int strikes = 0;
        for (int tick = 0; tick < 50; ++tick) {
            InputFrame in;
            in.fire = true;
            g.update(world, view, in, .055f);
            for (const auto &shot : g.shotEvents) if (!shot.hostile) ++strikes;
            assert(g.weapon == 1 && g.ammo[1] == reserve);
        }
        assert(strikes >= 2);
        g.rules.poleaxeCharge = true;
        assert(g.displayedAmmo() == reserve);
    }
    {
        const int w = rd ? 640 : 320, h = rd ? 480 : 200;
        const auto hidden = world.frontend->hud(100, -1, w, h);
        const auto visible = world.frontend->hud(100, 23, w, h);
        assert(hidden.pixels != visible.pixels);
        for (int y=0; y<h; ++y) for (int x=0; x<w; ++x) {
            const int i=y*w+x;
            if (x < w/2) assert(hidden.pixels[i] == visible.pixels[i]);
            else assert(!hidden.pixels[i]);
        }
    }
    // Repeat pickup with the same capacity, reserve and health as trace-pickup.py.
    for (auto [kind,action] : {std::pair{10,52}, {3,52}, {3,62}, {3,0}}) {
        Gameplay g(world);
        g.owned[2] = true;
        g.capacity[2] = g.ammo[2] = 20;
        g.selectWeapon(2);
        auto &item = g.actors.at(0);
        item.kind = kind;
        item.action = action;
        item.value = 20;
        item.sound = "test-pickup";
        g.active[0] = true;
        const bool consumed = kind == 10 || (!rd && action == 52);
        for (int tick = 0; tick < 2; ++tick) {
            g.update(world,view,{},.055f);
            assert(g.active[0] == !consumed);
            assert(g.ammo[2] == 20 && g.capacity[2] == 20 && g.health == 100);
            assert(soundCount(g, "test-pickup") ==
                   int(consumed && tick == 0));
        }
    }
    // A simultaneous change and fire in Smuta can leave a registered
    // target after the last round. A fresh bumper press must still work.
    if (!rd) for (int direction : {-1,0,1}) {
        Gameplay g(world);
        g.active[0] = false;
        g.owned[1] = g.owned[2] = true;
        g.ammo[1] = 1;
        g.ammo[2] = 7;
        g.selectWeapon(1);
        for (int tick=0; tick<40; ++tick) {
            InputFrame in;
            in.fire = tick==5;
            if (tick==5) g.selectWeapon(2);
            if (tick==24) {
                assert(g.weapon==1 && g.ammo[1]==0 && g.ammo[2]==7);
                assert(!g.selectWeapon(2));
                if (direction) g.cycleWeapon(direction);
                else g.selectWeaponFromInput(2);
            }
            g.update(world,view,in,tick ? .055f : 0.f);
        }
        assert(g.weapon==2 && g.ammo[2]==7);
    }
    for (int reserve : {7,4,0}) {
        Gameplay g(world);
        g.active[0] = false;
        g.owned[1] = g.owned[2] = true;
        g.ammo[1] = reserve == 7 ? 10 : 1;
        g.ammo[2] = reserve;
        g.selectWeapon(1);
        for (int tick = 0; tick < 16; ++tick) {
            InputFrame input;
            input.fire = tick == 4;
            if (tick == 6 && reserve == 7) g.selectWeapon(2);
            g.update(world,view,input,tick ? .055f : 0.f);
            if (reserve == 7) {
                assert(g.weapon == 1 + (tick >= (rd ? 10 : 6)));
                assert(g.ammo[1] == 10 && g.ammo[2] == 7 - int(!rd && tick >= 7));
            } else {
                assert(g.ammo[1] == 1 - int(tick >= 7) && g.ammo[2] == reserve);
                if (reserve && !rd) {
                    assert(g.weapon == 1 + (tick >= 7));
                    if (tick == 7) assert(g.hudShift == 1);
                } else {
                    assert(g.weapon == (tick < 12 ? 1 : (reserve ? 2 : 0)));
                    if (tick >= 7 && tick < 12) assert(g.hudShift == std::max(0,tick-8));
                }
            }
        }
    }
    for (int kind : {3,10}) for (int reserve : {0,3}) {
        Gameplay g(world);
        g.active[0] = false;
        g.owned[1] = true;
        g.owned[2] = reserve > 0;
        g.ammo[1] = 10;
        g.ammo[2] = reserve;
        g.capacity[2] = 20;
        g.selectWeapon(1);
        for (int tick = 1; tick <= 15; ++tick) {
            if (tick == 3) {
                auto &item = g.actors.at(0);
                item.kind = kind;
                item.action = 52;
                item.value = 10;
                g.active[0] = true;
            }
            g.update(world,view,{},.055f);
        }
        assert(!g.active[0] && g.owned[2]);
        assert(g.weapon == (!reserve || (rd && kind == 3) ? 2 : 1));
        assert(g.ammo[2] == (rd ? reserve+10 : 10));
    }
}

static void duringAction(World &world, const View &view, bool repeat, bool combined, int parts, bool revive) {
    auto &set = *world.objects;
    auto item = pickupAt(set,view);
    item.value = 10;
    set.initialEnemyAliases.clear();
    // The PE fixture leaves its flight registered for the rest of the trace.
    set.projectiles[1].step = 12.f/world.cellSide;
    set.projectiles[1].singleStep = false;
    world.cells.assign(world.cells.size(),Cell{});
    for (auto &cell : world.cells) cell.ceiling = 16;
    world.doors = {};
    for (int slot : {1,2,3}) {
        auto &clip = set.clips.at(set.weaponClips[slot]);
        clip.count = 4;
        for (int i=0;i<4;++i) set.durationMs.at(clip.firstFrame+i) = 55;
        set.fireFrame[slot] = 2;
        set.weaponCapacity[slot] = 20;
    }
    if (repeat) {
        set.items.clear();
        for (int duration : {55,100}) for (int at : {1,2,3,4,5,6,7,9,12})
        for (int next : {1,3}) for (int gap=1;gap<=7;++gap) {
            for (int id : {1,2,3}) {
                const int start = set.clips.at(set.weaponClips[id]).firstFrame;
                for (int i=0;i<4;++i) set.durationMs.at(start+i) = duration;
            }
            Gameplay g(world);
            for (int id : {1,2,3}) {
                g.owned[id] = true;
                g.ammo[id] = 10;
            }
            g.selectWeapon(1);
            for (int tick=1;tick<=52;++tick) {
                InputFrame input;
                input.fire = at>4 && tick==4;
                if (tick==at) g.selectWeapon(2);
                if (tick==at+gap) g.selectWeapon(next);
                if (tick==27 || tick==32 || tick==39) g.selectWeapon(1);
                if (tick==28 || tick==38) g.selectWeapon(2);
                if (tick==30 || tick==37 || tick==40) g.selectWeapon(3);
                g.update(world,view,input,.055f);
                std::cout << "repeat " << set.raisingDead << ' ' << duration << ' ' << at << ' ' << next << ' ' << gap
                          << ' ' << tick << ' ' << g.weapon << ' ' << g.hudShift << ' ' << g.hudOffsets
                          << ' ' << g.hudFrame-set.clips.at(set.weaponClips[g.weapon]).firstFrame
                          << ' ' << g.ammo[1] << ' ' << g.ammo[2] << ' ' << g.ammo[3] << '\n';
            }
        }
        return;
    }
    if (combined || revive) set.projectiles[2] = set.projectiles[1];
    if (revive) {
        set.items.clear();
        world.spawnX=view.x+1024.f/world.cellSide;
        for (auto [initial,reserve] : {std::pair{10,7},{1,7},{1,0}})
        for (int death=1;death<=12;++death) for (int wait : {1,4,12}) for (int swap : {0,3,5,8}) {
            if (swap>=death || (!reserve && swap)) continue;
            world.floors={};
            auto camera=view;
            Gameplay g(world);
            g.owned[1]=true;
            g.owned[2]=reserve!=0;
            g.ammo[1]=initial;
            g.ammo[2]=reserve;
            g.selectWeapon(1);
            int launched=0;
            for (int tick=1;tick<=32;++tick) {
                if (tick==death) g.health=0;
                if (tick==swap) g.selectWeapon(2);
                InputFrame input;
                input.fire=tick==4 || tick>death+wait;
                for (int sub=1;sub<=parts;++sub) {
                    input.use=tick==death+wait && sub==parts;
                    g.playFrame(world,camera,input,.055f/parts,480,false);
                    launched+=int(g.shotEvents.size());
                }
                std::cout << "revive " << set.raisingDead << ' ' << initial << ' ' << reserve << ' '
                          << death << ' ' << wait << ' ' << swap << ' ' << tick << ' ' << g.weapon << ' '
                          << g.ammo[1] << ' ' << g.ammo[2] << ' ' << g.hudShift << ' '
                          << (g.hudFrame<0 ? -1 : g.hudFrame-set.clips[set.weaponClips[g.weapon]].firstFrame)
                          << ' ' << launched << ' ' << g.health << ' ' << g.lives << ' '
                          << (g.shotEvents.empty() ? -1 : std::lround((g.shotEvents.back().x-view.x)*world.cellSide)) << '\n';
            }
        }
        return;
    }
    // -1 represents a registered slot with no ammunition.
    for (int initial : {10,1}) for (auto [kind,action] : {std::pair{3,52},{3,62},{10,52}})
    for (int reserve : {-1,0,3,20}) for (int at=combined ? 4 : 5;at<=10;++at)
    for (int delay=0;delay<=(combined ? 2 : 0);++delay) {
        item.kind = kind;
        item.action = action;
        item.value = combined && kind==10 ? set.weaponCapacity[2] : 10;
        set.items = {item};
        Gameplay g(world);
        g.active[0] = false;
        g.owned[1] = true;
        g.owned[2] = reserve != 0;
        g.ammo[1] = initial;
        g.ammo[2] = std::max(0,reserve);
        g.capacity[2] = 20;
        g.selectWeapon(1);
        auto camera=view;
        world.floors={};
        int launched=0;
        for (int tick=1;tick<=(combined ? 20 : 15);++tick) {
            if (tick==at) g.active[0] = true;
            InputFrame input;
            if (combined) {
                if (tick==at) g.selectWeapon(2);
                input.fire = tick>=(delay ? at+delay : 4);
                for (int sub=0;sub<parts;++sub) {
                    g.playFrame(world,camera,input,.055f/parts,480,false);
                    launched+=int(g.shotEvents.size());
                }
            } else {
                input.fire = tick==4;
                g.update(world,view,input,.055f);
            }
            std::cout << (combined ? "combined " : "pickup ") << set.raisingDead << ' ' << initial << ' ' << kind << ' ' << action << ' ' << reserve << ' ' << at;
            if (combined) std::cout << ' ' << delay;
            std::cout << ' ' << tick << ' ' << g.weapon << ' ' << g.ammo[1] << ' ' << g.ammo[2]
                      << ' ' << g.hudShift << ' '
                      << (g.weapon ? g.hudFrame-set.clips[set.weaponClips[g.weapon]].firstFrame : -1);
            if (combined) std::cout << ' ' << launched << ' ' << g.active[0];
            std::cout << '\n';
        }
    }
}

static void overlappingActions(World world) {
    world.objects = std::make_shared<ObjectSet>(*world.objects);
    auto &set = *world.objects;
    set.items.clear();
    set.initialEnemyAliases.clear();
    world.doors = {};
    for (auto &cell : world.cells) {
        cell = {};
        cell.ceiling = 4;
    }
    // Slow the flight to keep three generations of the same hand in view.
    set.projectiles[2].step = 80.f / world.cellSide;
    Gameplay game(world);
    game.owned[2] = true;
    game.ammo[2] = 100;
    game.selectWeapon(2);
    View view{20.5f,20.5f,1,0};
    for (int tick = 1; tick <= 50; ++tick) {
        InputFrame input{};
        input.fire = tick >= 4;
        game.update(world,view,input,.055f);
        if (game.shots.size() != 3) continue;
        assert(game.shots[0].x < game.shots[1].x && game.shots[1].x < game.shots[2].x);
        // All three contacts in one tick must also emit effects in callback order.
        for (auto &cell : world.cells) {
            cell.solid = true;
            cell.sightFlags = 0;
        }
        game.update(world,view,{},.055f);
        assert(game.impacts.size() == 3 && game.impacts[0].x < game.impacts[1].x &&
               game.impacts[1].x < game.impacts[2].x);
        return;
    }
    throw std::runtime_error("No overlapping actions");
}

static void handQueue(World world, bool full) {
    world.objects = std::make_shared<ObjectSet>(*world.objects);
    auto &set = *world.objects;
    auto enemy = *std::find_if(set.items.begin(),set.items.end(),[](const auto &a) { return a.kind == 9; });
    enemy.x = 19.5f;
    enemy.y = 20.5f;
    enemy.wakeDistance = 5;
    enemy.attackClip = -1;
    enemy.moveStep = 0;
    enemy.hidden = false;
    set.initialEnemyAliases.clear();
    set.sightBoundary.assign(world.cells.size(),0);
    set.traceLength = 16;
    world.cells.assign(world.cells.size(),Cell{});
    world.doors = {};
    const auto first = set.clips[set.weaponClips[1]].firstFrame;
    set.clips[set.weaponClips[1]].count = 4;
    for (int i = 0; i < 4; ++i) set.durationMs.at(first+i) = 55;
    if (full) set.reservedSymbols.set();
    set.fireFrame[1] = 2;
    set.projectiles[1].step = 12.f / world.cellSide;
    set.projectiles[1].singleStep = false;
    const View view{20.5f,20.5f,.8f,0};
    for (int reserve : {7,4,0}) for (int nodes : {0,2}) {
        set.items.assign(nodes/2,enemy);
        Gameplay game(world);
        game.owned[1] = game.owned[2] = true;
        game.ammo[1] = reserve == 7 ? 10 : 1;
        game.ammo[2] = reserve;
        game.selectWeapon(1);
        int moves = 0;
        float previous = view.x;
        for (int tick = 1; tick <= 15; ++tick) {
            InputFrame input;
            input.fire = tick == 4;
            if (tick == 6 && reserve == 7) game.selectWeapon(2);
            game.update(world,view,input,.055f);
            if (full && (!game.shotEvents.empty() || !game.shots.empty() || !game.impacts.empty()))
                throw std::runtime_error("Launch with no free symbol");
            if (!game.shots.empty() && game.shots.front().x != previous) {
                ++moves;
                previous = game.shots.front().x;
            }
            std::cout << "queue " << int(set.raisingDead) << " " << reserve << " " << nodes << " "
                      << tick << " " << game.weapon << " " << game.ammo[1] << " " << game.ammo[2]
                      << " " << moves << "\n";
        }
    }
}

int main(int argc, char **argv) {
    assert(argc == 3 || argc == 4 || argc == 5);
    for (int rd : {0, 1}) {
        auto world = World::load(argv[rd+1], rd != 0);
        auto &set = *world.objects;
        const View view{world.spawnX, world.spawnY, world.eyeHeight, 0};
        if (argc >= 4 && (std::string(argv[3]) == "--revive" || std::string(argv[3]) == "--combined" || std::string(argv[3]) == "--pickup" || std::string(argv[3]) == "--repeat")) {
            duringAction(world,view,std::string(argv[3]) == "--repeat",std::string(argv[3]) == "--combined", argc==5 ? std::stoi(argv[4]) : 1, std::string(argv[3]) == "--revive");
            continue;
        }
        if (argc == 4 && std::string(argv[3]) == "--queue") {
            handQueue(world,false);
            handQueue(world,true);
            continue;
        }
        inventory(world,view);
        overlappingActions(world);
        const int first = set.clips.at(set.weaponClips[1]).firstFrame;
        const int second = set.clips.at(set.weaponClips[2]).firstFrame;
        for (int duration : {0,20,41,42,55,83,100,150}) {
            set.durationMs[first] = duration;
            for (int request = 3; request <= 8; ++request) {
                Gameplay g(world);
                g.owned[1] = g.owned[2] = true;
                g.ammo[1] = g.ammo[2] = 100;
                g.selectWeapon(1);
                const int period = 1 + duration*24/1000;
                const int start = 3 + ((request-3+period-1)/period)*period;
                for (int tick = 0; tick <= start+6; ++tick) {
                    if (tick == request) g.selectWeapon(2);
                    g.update(world, view, {}, tick ? .055f : 0.f);
                    const int shifts[] = {1,2,3,2,1,0,0};
                    assert(g.hudShift == (tick < start ? std::max(0,2-tick) : shifts[tick-start]));
                    assert(g.hudOffsets == ((request > 3 && tick >= 3 && tick < start+3) || tick >= start+6));
                    assert(g.hudFrame == (tick < start+3 ? first : second));
                }
            }
        }
        for (int request : {1,2,7,30}) {
            Gameplay g(world);
            g.owned[1] = g.owned[2] = true;
            g.ammo[1] = g.ammo[2] = 100;
            g.selectWeapon(2);
            for (int tick = 0; tick < 23; ++tick) {
                InputFrame input;
                input.fire = tick == 4 && request > 2;
                if (tick == request) g.selectWeapon(1);
                g.update(world, view, input, tick ? .055f : 0.f);
                if (tick < request) {
                    const int smuta[] = {6,11,16,19};
                    const int raisingDead[] = {5,7,9,11,13,14,15};
                    int phase = 0;
                    for (int t = 0; t < (rd ? 7 : 4); ++t)
                        phase += tick >= (rd ? raisingDead[t] : smuta[t]);
                    assert(g.hudFrame == second + phase % (rd ? 7 : 4));
                } else {
                    assert(g.weapon == (tick >= request + (rd ? 3 : 0) ? 1 : 2));
                    const int shifts[] = {1,2,3,2,1};
                    const int elapsed = tick-request;
                    assert(g.hudShift == (elapsed < (rd ? 5 : 1) ? shifts[elapsed] : 0));
                }
                const bool event = tick >= (rd ? 7 : 11) && (request == 30 || (request == 7 && !rd));
                assert(g.ammo[2] == 100 - int(event && request == 30));
                assert(g.ammo[1] == 100 - int(event && request == 7));
            }
        }
        // A held input may start a second action only after returning to idle.
        const auto sound = set.weaponSounds[2];
        assert(!sound.empty());
        for (int parts : {1, 5}) {
            Gameplay g(world);
            g.owned[2] = true;
            g.ammo[2] = 100;
            g.selectWeapon(2);
            for (int tick = 1; tick <= 35; ++tick) {
                InputFrame input;
                input.fire = tick >= 4;
                int calls = 0;
                for (int part = 0; part < parts; ++part) {
                    g.update(world, view, input, .055f / parts);
                    calls += soundCount(g, sound);
                }
                const int period = rd ? 12 : 16;
                assert(calls == int(tick >= 4 && (tick - 4) % period == 0));
                const int start = rd ? 7 : 11;
                const int count = tick < start ? 0 : 1 + (tick - start) / period;
                assert(g.ammo[2] == 100 - count);
            }
        }
        Scene scene;
        scene.scale = rd ? 26.f/32 : 1.f;
        if (argc == 4) {
            const auto &clip = set.clips[set.weaponClips[2]];
            for (int i = 0; i < clip.count; ++i) {
                std::cout << "frame " << i << " duration " << set.durationMs[second+i] << " event " << set.fireFrame[2] << std::endl;
                updateHand(scene,set,rd ? 480 : 768,second+i,0,true);
                const auto r = scene.handRect;
                std::ofstream out(std::string(argv[3]) + std::to_string(rd*100+i) + ".bin", std::ios::binary);
                out.write(reinterpret_cast<const char*>(&r),sizeof(r));
                out.write(reinterpret_cast<const char*>(scene.hand.pixels.data()),4*r.w*r.h);
            }
        }
        for (int h : {240,480,600,720,768,1080}) {
            for (int shift = 0; shift <= 3; ++shift) {
                updateHand(scene,set,h,first,shift,true);
                auto r = scene.handRect;
                assert(!scene.hand.pixels.empty());
                assert(r.x >= 0 && r.y >= 0 && r.x+r.w <= h*4/3 && r.y+r.h <= h);
                if (h == 480) std::cout << r.x << "," << r.y << " " << r.w << "x" << r.h << std::endl;
            }
        }
        std::cout << (rd ? "RD" : "Smuta") << " 48 transitions, 4 actions and 11 inventory scenarios"
                  << (rd ? "" : ", 3 empty-slot input checks") << " OK" << std::endl;
    }
}
