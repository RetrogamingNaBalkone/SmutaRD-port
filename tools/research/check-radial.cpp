#include "../../src/gameplay.hpp"
#include "../../src/input.hpp"
#include "../../src/scene.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace smutard;

static void retirePlayer(World world, int parts, int mode, int launch, int walk) {
    world.moveSpeed = 150*.75f/(.055f*512);
    auto &set = *world.objects;
    auto &dest = world.cells[12*64+12];
    dest.symbol = 36;
    dest.terrainType = 13;
    world.floors.destinations[36] = 12*64+12;
    Gameplay game(world);
    View view{4.5f,4.5f,world.eyeHeight,1.57079633f};
    if (walk>=4) view.y = 2555.f/512;
    for (int tick=1; tick<=(mode ? 57 : 10); ++tick) {
        if (tick==(launch>1 ? 1 : 7)) {
            auto &plate = world.cells[4*64+4];
            plate.symbol = 35;
            plate.terrainType = 13;
            plate.value = mode;
            plate.action = 36;
        }
        if (tick==launch) {
            if (walk>=4) {
                const int start = (walk%2 ? 2800 : 2304) - (walk>=6 ? 12 : 0);
                game.shots.push_back({4.5f,start/512.f,100.f/512,0,1,0,2,0,true});
                game.shots.back().damage = 7;
                if (walk>=6) {
                    // Start the flight before the player joins the ring.
                    auto away = view;
                    away.y = 2.5f;
                    game.update(world,away,{},.055f);
                }
            } else game.shots.push_back({20.5f,20.5f,-1.f/512,0,1,0,2});
        }
        InputFrame input{};
        if (walk) {
            input.keyboardMovement = true;
            if (walk==1 ? tick>=7 : tick>=4 && tick<7) input.forward = 1;
            if (walk>=4) input.forward = tick==1;
            if (walk==3 && tick==7) input.forward = -1;
        }
        for (int i=0; i<parts; ++i) game.playFrame(world,view,input,.055f/parts,480,false);
        const auto &floor = world.floors;
        // A new flight is inserted at the ring head, before the next
        // player callback. Keep its effects isolated from the main run.
        auto probe = game;
        probe.health = 100;
        probe.shots.clear(); // Only the injected hit may deal damage.
        auto map = world;
        auto viewCopy = view;
        probe.shots.push_back({view.x,view.y,10.f/512,0,1,0,2,0,true});
        probe.shots.back().damage = 7;
        probe.playFrame(map,viewCopy,{},.055f,480,false);
        std::cout << set.raisingDead << ' ' << parts << ' ' << mode << ' ' << launch << ' ' << walk << ' ' << tick
                  << ' ' << game.impacts.size()+game.shots.size() << ' ' << game.active[0]
                  << ' ' << (floor.target>=0 ? -1 : floor.rising ? 2 : 0)
                  << ' ' << std::lround(view.x*512) << ' ' << std::lround(view.y*512) << ' ' << standingEye(world,view)
                  << ' ' << game.health << ' ' << (!game.shots.empty() ? 0 : game.impacts.empty() ? -1 : 1)
                  << ' ' << probe.health << '\n';
    }
}

static void doorStep(World world, int parts, int direction, int scenario) {
    world.moveSpeed = 150*.75f/(.055f*512);
    const int kind = scenario>=15 ? 1 : scenario<12 ? scenario%4 : 2;
    if (scenario>=15) world.objects->projectiles[2].impactSound="hit";
    const bool closing = scenario>=8 && scenario<12;
    world.doors.playerRadius = 238.f/512;
    for (int i=0; i<2; ++i) {
        Door door;
        door.x=4+i;
        door.y=5;
        door.symbol=37+i;
        if (scenario>=15 || closing) door.sound="door";
        door.type=7;
        door.objectFlags=scenario==14 ? 74 : 66;
        door.mask=scenario>=4 && scenario<8;
        door.mode=closing;
        door.delayMs=2000;
        world.doors.panels.push_back(door);
    }
    Gameplay game(world);
    View view{(2560-5*direction)/512.f,4.5f,world.eyeHeight,1.57079633f};
    if (kind==1 && scenario!=17) game.shots.push_back({20.5f,20.5f,-1.f/512,0,1,0,2});
    if (kind>=2) {
        const float x = 5.f+(kind==3 ? .5f : -.5f)*direction;
        game.shots.push_back({x,4.5f,100.f/512,0,1,0,2,0,true});
    }
    for (int tick=1; tick<=(closing ? 120 : 18); ++tick) {
        InputFrame input{};
        input.keyboardMovement = true;
        input.use = (scenario==12 || scenario>=15) && tick==1;
        if (scenario==17 && tick==2) game.shots.push_back({20.5f,20.5f,-1.f/512,0,1,0,2});
        if (scenario<12 && tick==(kind==1 ? 7 : 1)) input.right = float(direction);
        int events=0;
        for (int i=0; i<parts; ++i) {
            game.playFrame(world,view,input,(scenario==16 ? .110f : .055f)/parts,480,false);
            if (scenario>=15 || closing) for (const auto &event : game.soundEvents) {
                if (!closing && event.source.role==SoundSource::Impact) events=events*10+(event.action==SoundEvent::Stop ? 2 : 1);
                if (event.source.role==SoundSource::Door) events=events*10+(event.action==SoundEvent::Stop ? 4 : 3);
            }
        }
        std::cout << world.objects->raisingDead << ' ' << parts << ' ' << direction << ' ' << scenario
                  << ' ' << tick << ' ' << std::lround(view.x*512) << ' ' << game.health
                  << ' ' << world.doors.states[37].frame << ' ' << world.doors.states[38].frame << ' ' << events;
        if (closing) for (int i=0; i<2; ++i) {
            const auto &state=world.doors.states[37+i];
            const bool blocksHit=world.doors.hit(4.5f+i,5.5f);
            std::cout << ' ' << (16*state.passable()+8*!blocksHit+2*!state.transparent());
        }
        std::cout << '\n';
    }
}

static void check(bool rd, int layout, int capacity, const ProjectileType &radial,
                  int distance = 0, int height = 0, bool playerFirst = false, int parts = 1, bool zeroHp = false) {
    World world;
    world.width = world.height = 64;
    world.cellSide = 512;
    world.eyeHeight = 501.f/512;
    world.cells.resize(4096);
    for (auto &cell : world.cells) cell.ceiling = layout==1 ? 0 : 2;
    world.cells[20*64+20].ceiling = 2;
    world.objects = std::make_shared<ObjectSet>();
    auto &set = *world.objects;
    set.raisingDead = rd;
    set.exits.resize(4096);
    set.sightBoundary.resize(4096);
    set.reservedSymbols.set();
    for (int i=0; i<capacity-1; ++i) set.reservedSymbols.reset(64+2*i);
    set.reservedSymbols.reset(255);
    set.clips = {{0,3,0,3},{3,3,0,3}};
    set.frames.resize(6);
    for (auto &frame : set.frames) { frame.width = 100; frame.height = 300; }
    set.durationMs = {55,82,123,41,82,41};
    set.items.resize(1);
    auto &a = set.items.front();
    a.kind = 9;
    a.clip = a.deathClip = 0;
    a.symbol = 33;
    a.x = a.y = 20.5f;
    a.baseZ = 101.f/512;
    a.muzzleHeight = 300.f/512;
    a.unitsPerPixel = 2.f/512;
    a.health = a.shotType = 1;
    if (layout==2) {
        auto other = a;
        other.symbol = 37;
        other.y += 1;
        set.items.push_back(other);
    }
    for (int i : {1,2}) {
        auto &p = set.projectiles[i];
        p.clip = 0;
        p.wallImpact = p.actorImpact = 1;
        p.damage = i==1 ? radial.damage : 1;
        p.singleStep = i==1 && radial.singleStep;
        p.hitsSameKind = i==1 && radial.hitsSameKind;
        p.step = i==1 ? radial.step : 12.f/512;
    }
    if (distance) {
        a.health = 40;
        a.hidden = true;
        a.shotType = 0;
        set.encounterGroups[35] = "!";
        set.projectiles[2].step = 150.f/512;
        set.projectiles[2].damage = 10;
        if (distance<0) {
            set.projectiles[2].step = 12.f/512;
            set.projectiles[2].damage = 7;
            if (distance==-2) {
                for (int direction : {-1,1})
                    for (int scenario=0; scenario<18; ++scenario)
                        doorStep(world,parts,direction,scenario);
                return;
            }
            for (int mode : {0,-1,-2})
                for (int launch : {1,19,43})
                    if (mode || launch==1)
                        for (int walk=0; walk<=(mode ? 0 : 7); ++walk)
                            retirePlayer(world,parts,mode,launch,walk);
            return;
        }
        Gameplay game(world);
        View view{4.5f,4.5f,world.eyeHeight,3.14159265f};
        game.shots.push_back({20.5f,(10240-150-distance)/512.f,height/512.f,0,1,0,2});
        for (int tick=0; tick<3; ++tick) {
            if (tick==1) {
                auto &plate = world.cells[4*64+4];
                plate.symbol = 35;
                plate.terrainType = 13;
            }
            if (zeroHp && tick==2) {
                if (!game.active[0]) throw std::runtime_error("Missing summoned obstacle");
                game.enemyHealth[0]=0;
            }
            if (playerFirst && tick==0) game.update(world,view,{},.055f);
            else for (int i=0; i<parts; ++i) {
                game.playFrame(world,view,{},.055f/parts,480,false);
                if (i+1<parts && tick==1 && (game.active[0] || !game.impacts.empty()))
                    throw std::runtime_error("Early activation or impact between ticks");
            }
            std::cout << rd << ' ' << parts << ' ' << zeroHp << ' ' << playerFirst << ' ' << distance << ' ' << height << ' '
                      << tick << ' ' << game.enemyHealth[0];
            for (const auto &p : game.shots)
                std::cout << " 0 " << std::lround(p.y*512) << ' ' << p.displayed << ' ' << p.delayMs;
            for (const auto &p : game.impacts)
                std::cout << " 1 " << std::lround(p.y*512) << ' ' << p.frame << ' ' << p.delayMs;
            std::cout << '\n';
        }
        return;
    }
    Gameplay game(world);
    View view{4,4,world.eyeHeight,3.14159265f};
    game.shots.push_back({20.5f,20.5f,10.f/512,0,1,0,2});
    for (int tick=1; tick<=10; ++tick) {
        game.update(world,view,{},.055f);
        if (game.enemyHealth[0] || int(game.shotEvents.size())!=(tick==1 ? capacity : 0))
            throw std::runtime_error("Incorrect death or launch count");
        if (layout==2 && game.enemyHealth[1]!=int(rd))
            throw std::runtime_error("Wrong chain reaction");
        for (int i=1; i<int(game.shotEvents.size()); ++i) {
            const auto &p = game.shotEvents[i];
            const int heading = int(std::lround(std::atan2(p.dy,p.dx)*180/3.14159265359));
            if ((heading+270)%360 != 30*((i-1)%12) || p.owner!=(i-1)/12 || p.z!=401.f/512)
                throw std::runtime_error("Incorrect radial launch");
        }
        std::cout << "radial " << rd << ' ' << layout << ' ' << capacity << ' ' << tick;
        int rank = -1;
        for (auto id : game.flightSlots()) {
            ++rank;
            if (!id) continue;
            if (id!=std::size_t(rank+1)) throw std::runtime_error("Unexpected slot reuse");
            auto emit = [&](bool hit,float x,float y,int frame,int delay) {
                std::cout << ' ' << rank << ' ' << hit << ' ' << std::lround(x*512)
                          << ' ' << std::lround(y*512) << ' ' << frame << ' ' << delay;
            };
            for (const auto &p : game.shots)
                if (p.flightId==id) emit(false,p.x,p.y,p.displayed,p.delayMs);
            for (const auto &p : game.impacts)
                if (p.flightId==id) emit(true,p.x,p.y,p.frame,p.delayMs);
        }
        std::cout << '\n';
    }
}

int main(int argc, char **argv) {
    if (argc==4 && (std::string(argv[3])=="--retire-player" || std::string(argv[3])=="--door-step")) {
        for (bool rd : {false,true}) for (int parts : {1,2,3,4,5,7,11})
            check(rd,0,2,{},std::string(argv[3])=="--door-step" ? -2 : -1,0,false,parts);
        return 0;
    }
    if (argc==4 && std::string(argv[3])=="--plate-flight") {
        for (bool rd : {false,true}) for (int parts : {1,2,3,4,5,7,11})
            for (bool playerFirst : {false,true})
                for (int distance : {1,64,100,150,214,278})
                    for (int height : {100,599,600})
                        for (bool zeroHp : {false,true})
                            check(rd,0,1,{},distance,height,playerFirst,parts,zeroHp);
        return 0;
    }
    if (argc!=3) return 2;
    for (bool rd : {false,true}) {
        // Use the installed type 6 speed, flag and damage. Synthetic clips
        // keep the parent and child retirement ticks separately observable.
        for (int difficulty=1; difficulty<=(rd ? 1 : 3); ++difficulty)
            for (int level=1; level<=(rd ? 11 : 10); ++level) {
                const auto map = World::load(argv[1+rd],rd,level,difficulty);
                const auto &p = map.objects->projectiles[6];
                if (!p.singleStep || p.hitsSameKind==rd || p.step!=(rd ? 1224 : 1024)/512.f ||
                    (rd ? p.damage!=6 : p.damage!=10 && p.damage!=50))
                    throw std::runtime_error("Unexpected type 6 properties");
                for (const auto &a : map.objects->items)
                    if (a.kind==9 && !a.moveStep && a.shotType!=6)
                        throw std::runtime_error("Unexpected stationary shot type");
                if (difficulty!=1 || (level!=1 && (rd || level!=7))) continue;
                std::cout << "damage " << rd << ' ' << level << ' ' << p.damage << '\n';
                for (int layout : {0,1,2}) {
                    const int cap = layout==2 && !rd ? 25 : 13;
                    for (int capacity=layout==2 ? 13 : 1; capacity<=cap; ++capacity)
                        check(rd,layout,capacity,p);
                }
            }
    }
}
