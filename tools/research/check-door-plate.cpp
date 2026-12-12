#include "gameplay.hpp"
#include "input.hpp"
#include "scene.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace smutard;

struct Sample {
    int x,y,z,frame,phase;
    std::vector<int> active;
    bool operator==(const Sample &other) const {
        return x==other.x && y==other.y && z==other.z && frame==other.frame &&
               phase==other.phase && active==other.active;
    }
};

static std::vector<Sample> cross(World w, const Door &panel, bool northSouth, int parts, bool close) {
    const auto &cell=w.cells[panel.y*w.width+panel.x];
    // On the long wait, isolate the timeout from wandering enemies
    // occupying the shared panels. Keep every plate group available.
    if (close) {
        w.objects=std::make_shared<ObjectSet>(*w.objects);
        for (auto &a:w.objects->items) if (a.kind==9) a.hidden=true;
        w.objects->initialEnemyAliases.clear();
    }
    Gameplay game(w);
    const auto &group=w.objects->encounterGroups[cell.symbol];
    game.keys=panel.mask;
    View v{panel.x+.5f-!northSouth,panel.y+.5f-northSouth,0,northSouth?1.570796327f:0.f};
    InputFrame in;
    in.keyboardMovement=true;
    auto &door=w.doors.states[panel.symbol];
    std::vector<Sample> samples;
    if (close) {
        if (northSouth) v.y=panel.y-239.f/512;
        else v.x=panel.x-239.f/512;
    }
    // Place the eye without starting a provisional movement tick.
    movePlayer(w,v,0,0,0);
    const int closing=3+2*(panel.delayMs*24/1000);
    for (int tick=1;tick<=(close?closing+1:16);++tick) {
        in.forward=(!close || tick==closing) ? 1.f : 0.f;
        in.use=tick==1;
        if (close && tick==closing && (door.phase!=DoorState::Open || !door.closeScheduled || door.closeCountdown))
            throw std::runtime_error("Missing close timer at "+std::to_string(tick));
        for (int i=0;i<parts;++i) game.playFrame(w,v,in,.055f/parts,480,false);
        Sample s{int(std::lround(v.x*512)),int(std::lround(v.y*512)),int(std::lround(v.z*512)),
                 door.frame,int(door.phase),{}};
        for (size_t i=0;i<game.actors.size();++i) {
            const auto &a=game.actors[i];
            if (a.kind==9 && game.active[i] && group.find(char(a.symbol))!=std::string::npos)
                s.active.push_back(a.symbol);
        }
        samples.push_back(s);
    }
    const auto &end=samples.back();
    const int progress=northSouth?end.y-panel.y*512:end.x-panel.x*512;
    // Two lanes stop against the next cell after entering the doorway.
    const bool stopInside=panel.symbol==85 && (panel.x==3 || panel.y==61);
    if (close ? (progress!=-239 || end.phase!=DoorState::Closing || !end.active.empty()) :
                ((stopInside ? progress!=273 : progress<512) || end.active.size()!=group.size()))
        throw std::runtime_error("Unexpected crossing "+std::to_string(panel.symbol)+" progress "+
                                 std::to_string(progress)+" active "+std::to_string(end.active.size()));
    return samples;
}

int main(int argc,char **argv) {
    if (argc!=3) return 2;
    int count=0, ticks=0;
    for (int level:{1,4,7,10}) {
        auto w=World::load(argv[1+(level!=1)],level!=1,level,1);
        for (const auto &door:w.doors.panels) {
            const auto &tile=w.cells[door.y*w.width+door.x];
            if (door.type!=7 || door.mode!=1 || (level==1 ? door.symbol!=85 : tile.terrainType!=13)) continue;
            const bool alongY=level==7 || (door.symbol==85 && level==10);
            for (bool close:{false,true}) {
                auto reference=cross(w,door,alongY,1,close);
                ticks+=int(reference.size())*7;
                if (level==4 && !close && (reference[3].x!=8540 || !reference[5].active.empty() ||
                                           reference[6].active.size()!=6))
                    throw std::runtime_error("Plate 107 timing");
                for (int parts:{2,3,4,5,7,11}) {
                    auto actual=cross(w,door,alongY,parts,close);
                    if (actual!=reference) throw std::runtime_error("Split crossing "+std::to_string(door.symbol));
                }
            }
            std::cout<<level<<" door "<<door.symbol<<" at "<<door.x<<","<<door.y<<" passed\n";
            ++count;
        }
    }
    std::cout<<ticks<<" ticks including whole and split frames\n";
    return count!=11;
}
