#include "gameplay.hpp"
#include "scene.hpp"
#include "input.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace smutard;

static void checkCrossing(bool rd) {
    World w;
    w.width=w.height=64;
    w.cells.resize(4096);
    for (auto &cell:w.cells) cell.ceiling=4;
    w.cellSide=512;
    w.eyeHeight=501.f/512;
    w.moveSpeed=150*.75f/(.055f*512);
    w.doors.playerRadius=238.f/512;
    w.objects=std::make_shared<ObjectSet>();
    auto &set=*w.objects;
    set.raisingDead=rd;
    set.cellSide=512;
    set.traceLength=12;
    set.exits.resize(4096);
    set.sightBoundary.resize(4096);
    set.clips={{0,3,0,3}};
    set.durationMs={5000,5000,5000};
    set.frames.resize(3);
    for (auto &f:set.frames) {
        f.width=64;
        f.height=235;
    }
    set.items.resize(1);
    auto &enemy=set.items.front();
    enemy.kind=9;
    enemy.clip=0;
    enemy.sightFlags=8;
    enemy.sightHeight=470;
    enemy.health=10;
    enemy.unitsPerPixel=2.f/512;
    enemy.moveStep=40.f/512;
    enemy.wakeDistance=8;
    enemy.patrolTicks=200;
    Door door;
    door.x=door.y=10;
    door.symbol=66;
    door.type=7;
    door.mode=1;
    w.doors.panels={door};
    int steps=0, crossings=0;
    for (int h=0;h<360;h+=45) for (int dx=300;dx<=900;dx+=100)
        for (int dy=-750;dy<=750;dy+=25) for (int strafe:{-1,0,1}) {
            enemy.x=20.5f+dx/512.f;
            enemy.y=20.5f+dy/512.f;
            enemy.yawDegrees=h;
            w.floors={};
            w.doors.states[66]={};
            w.doors.useAt(10,10,0);
            View view{20.5f,20.5f,501.f/512,0};
            Gameplay game(w);
            InputFrame in;
            in.keyboardMovement=true;
            in.forward=1;
            in.run=true;
            in.right=strafe;
            for (int tick=0;tick<11;++tick) {
                // Expire a distant timer to put the actor ahead of the player
                // in the native ring without changing the walking surface.
                if (tick==1) {
                    auto &d=w.doors.states[66];
                    d.phase=DoorState::Closing;
                    d.frame=d.closeCountdown=0;
                    d.closeScheduled=true;
                }
                auto floors=w.floors;
                auto doors=w.doors;
                auto split=game;
                auto preview=view;
                auto cell=[](const LevelObject &a){ return int(a.y)*64+int(a.x); };
                const int old=cell(game.actors[0]);
                game.playFrame(w,view,in,.055f,480,false);
                std::swap(doors,w.doors);
                std::swap(floors,w.floors);
                for (int part=0;part<3;++part)
                    split.playFrame(w,preview,in,.055f/3,480,false);
                std::swap(doors,w.doors);
                std::swap(floors,w.floors);
                const auto &a=game.actors[0], &b=split.actors[0];
                if (view.x!=preview.x || view.y!=preview.y || view.z!=preview.z ||
                    a.x!=b.x || a.y!=b.y || a.yawDegrees!=b.yawDegrees ||
                    game.enemyAtCell(old)!=split.enemyAtCell(old) ||
                    game.enemyAtCell(cell(a))!=split.enemyAtCell(cell(a))) {
                    std::cerr<<rd<<" heading "<<h<<" offsets "<<dx<<","<<dy
                             <<" strafe "<<strafe<<" tick "<<tick<<"\n";
                    throw std::runtime_error("Split movement disagrees with full tick");
                }
                crossings+=old!=cell(a);
                ++steps;
            }
        }
    if (!crossings) throw std::runtime_error("No moving enemies");
    std::cout<<(rd?"RD":"Smuta")<<" "<<steps<<" ticks, "<<crossings<<" cell crossings\n";
}

int main() {
    checkCrossing(false);
    checkCrossing(true);
}
