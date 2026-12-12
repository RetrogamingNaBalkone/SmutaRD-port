#include "gameplay.hpp"
#include "input.hpp"
#include "scene.hpp"
#include <algorithm>
#include <iostream>
#include <cmath>
#include <stdexcept>
using namespace smutard;

static int arrivals(const World &map) {
    int cases=0;
    for (int origin=0;origin<map.width*map.height;++origin) {
        const auto &cell=map.cells[origin];
        if (cell.terrainType!=13 || cell.value>=0) continue;
        int dest=map.floors.destinations.at(cell.action);
        const auto &items=map.objects->items;
        const auto found=std::find_if(items.begin(),items.end(),[&](const auto &a){
            return a.kind==3 && !a.hidden && int(a.y)*64+int(a.x)==dest;
        });
        if (found==items.end() || origin==dest) continue;
        const int n=int(found-items.begin());
        const bool trap=found->value<0;
        for(int hp:{1,10,11,100}) for(int wait:{27,32,57}) for(int parts:{1,3,5}) {
            auto w=map;
            Gameplay g(w);
            g.health=hp;
            View v{origin%64+.5f,origin/64+.5f,cell.floor+w.eyeHeight,0};
            const bool lethal=trap && hp<=10;
            const float turn=(wait==27 ? -.5f : wait==32 ? .5f : 1.f)*3.14159265f;
            int used=0,respawn=0;
            for(int t=1;t<=60;++t) {
                for(int p=1;p<=parts;++p) {
                    InputFrame in{};
                    in.use=lethal && t==wait && p==parts;
                    if (t==50 && !lethal) in.yawDelta=turn/parts;
                    if(g.playFrame(w,v,in,.055f/parts,480,false)) respawn=t;
                    if(!used && !g.active[n]) used=t;
                    if(t==25 && p==parts && (int(v.y)*64+int(v.x)!=dest || !w.floors.rising))
                        throw std::runtime_error("Missed arrival");
                    if(t==26 && g.health!=(p==parts?std::clamp(hp+found->value,0,100):hp))
                        throw std::runtime_error("Pickup before or after arrival tick");
                }
                if (t==50 && !lethal && std::abs(std::remainder(v.yaw+turn,6.28318531f))>.001f)
                    throw std::runtime_error("Could not turn after emergence");
                if (!lethal && (t==48 || t==50) && hp==100) {
                    // Hit the player before the end of protection and
                    // after the turn. Keep the actual adjacent walls.
                    auto trial=w;
                    auto probe=g;
                    auto &shot=probe.shots.emplace_back();
                    shot.x=v.x; shot.y=v.y; shot.z=v.z-10.f/w.cellSide;
                    shot.type=2;
                    shot.hostile=true;
                    shot.damage=7;
                    const auto [x,y]=trial.doors.facingCell(v.x,v.y,v.yaw);
                    bool blocked=trial.cells[y*64+x].wallAbsorbsHit();
                    probe.update(trial,v,{},.055f);
                    if (probe.health!=g.health-(t==50 && !blocked?7:0) ||
                        probe.shieldedDamage!=g.shieldedDamage+(t==50 && blocked?7:0))
                        throw std::runtime_error("Wrong protection at exit "+std::to_string(origin)+" tick "+std::to_string(t));
                }
                if (t==wait+2 && lethal && standingEye(w,v)!=141)
                    throw std::runtime_error("Respawn eye after arrival changed");
                if (t==wait+2 && lethal) {
                    auto probe=g;
                    auto trial=w;
                    auto camera=v;
                    InputFrame step{};
                    step.forward=1;
                    step.keyboardMovement=true;
                    for (int i=0;i<6;++i) probe.playFrame(trial,camera,step,.055f,480,false);
                    if (std::hypot(camera.x-v.x,camera.y-v.y)<.2f)
                        throw std::runtime_error("Cannot leave spawn after arrival");
                }
            }
            if (used!=(!trap && hp==100?0:26) || respawn!=(lethal?wait:0) || w.floors.teleporting())
                throw std::runtime_error("Arrival effects changed at "+std::to_string(origin));
            ++cases;
        }
    }
    return cases;
}

static int installed(const char *dir, bool rd, int d) {
    int cases=0;
    auto map=World::load(dir,rd,rd?11:8,d);
    if(arrivals(map)!=(rd?1:7)*36) throw std::runtime_error("Wrong arrival coverage");
    for(size_t n=0;n<map.objects->items.size();++n) {
        const auto &a=map.objects->items[n];
        if(a.kind!=3 || a.action || a.hidden) continue;
        const int from=int(a.y)*64+int(a.x);
        const auto &c=map.cells[from];
        if(c.terrainType!=13 || c.value!=-1) continue;
        const int dest=map.floors.destinations.at(c.action);
        for(int hp:{1,10,11,100}) for(int wait:{3,16,30}) for(int parts:{1,3,5}) {
            auto w=map;
            Gameplay g(w);
            g.health=hp;
            View v{a.x,a.y,c.floor+w.eyeHeight,0};
            int arrived=0,respawn=0,used=0;
            for(int t=1;t<=60;++t) {
                for(int p=1;p<=parts;++p) {
                    InputFrame in{};
                    in.use=wait==t && !g.health && p==parts;
                    if(g.playFrame(w,v,in,.055f/parts,480,false)) respawn=t;
                    if (t==1 && g.health!=(p==parts?std::clamp(hp+a.value,0,100):hp))
                        throw std::runtime_error("Portal pickup health changed on wrong frame");
                    if(!arrived && w.floors.rising) {
                        if(int(v.y)*64+int(v.x)!=dest) throw std::runtime_error("Portal destination mismatch");
                        arrived=t;
                    }
                    if(!used && !g.active[n]) used=t;
                }
            }
            const bool lethal=hp+a.value<=0;
            const int expected=lethal ? (wait==3 ? 27:13) : 25;
            if(arrived!=expected || respawn!=(lethal?wait:0) || used!=(a.value>0 && hp==100?0:1) ||
               w.floors.teleporting() || g.lives!=5-int(lethal))
                throw std::runtime_error("Portal pickup mismatch at "+std::to_string(from));
            ++cases;
        }
    }
    return cases;
}

int main(int argc, char **argv) {
    if (argc!=3) return 2;
    for (bool rd:{false,true}) {
        int cases=0;
        for(int d=1;d<=(rd?1:3);++d) cases+=installed(argv[1+rd],rd,d);
        if(cases!=(rd?36:432)) throw std::runtime_error("Unexpected portal pickup count");
        auto map=World::load(argv[1+rd],rd,rd?11:8,1);
        auto &set=*map.objects;
        const auto found=std::find_if(set.items.begin(),set.items.end(),[&](const auto &a){
            return a.kind==3 && !a.action && map.cells[int(a.y)*64+int(a.x)].value==-1;
        });
        if (found==set.items.end()) throw std::runtime_error("Missing portal pickup");
        auto item=*found;
        item.x=item.y=20.5f;
        item.value=-10;
        set.items={item};
        set.initialEnemyAliases.clear();
        set.exits.assign(4096,false);
        set.encounterGroups.fill({});
        set.sightBoundary.assign(4096,0);
        map.doors={};
        map.doors.playerRadius=238.f/512;
        map.cells.assign(4096,Cell{});
        for(auto &c:map.cells) c.ceiling=4;
        map.spawnX=map.spawnY=16.5f;
        map.eyeHeight=501.f/512;
        map.floors={};
        for(int i:{20,24}) {
            auto &c=map.cells[i*65];
            c.terrainType=13;
            c.symbol=i==20?35:36;
            c.action=i==20?36:35;
            c.value=-1;
            map.floors.destinations[c.symbol]=i*65;
        }
        for(int contact : {0,1,2}) {
            const auto waits = contact==0 ? std::vector<int>{3,10,12,13,14,16,30}
                             : contact==1 ? std::vector<int>{27,28,32,35,49,57}
                                          : std::vector<int>{2,7,12,13,14,30};
            set.items[0].x=set.items[0].y=contact==1 ? 24.5f : 20.5f;
            set.items[0].hidden=contact==2;
            for(int wait:waits) for(int parts:{1,3,5}) {
                auto w=map;
                Gameplay g(w);
                g.health=10;
                View v{20.5f,20.5f,w.eyeHeight,0};
                if (contact==2) {
                    // A lethal hit in the old cell does not cancel the
                    // queued sideways step. Next tick samples the plate.
                    w.moveSpeed=150.f*.75f/(.055f*512);
                    v.x=10239.f/512;
                    v.yaw=1.570796327f;
                    auto &shot=g.shots.emplace_back();
                    shot.x=19.75f;
                    shot.y=v.y;
                    shot.z=v.z-100.f/512;
                    shot.type=2;
                    shot.hostile=true;
                    shot.damage=100;
                    InputFrame step{};
                    step.right=1;
                    step.keyboardMovement=true;
                    for(int part=0;part<parts;++part)
                        g.playFrame(w,v,step,.055f/parts,480,false);
                    if (g.health || !g.damageFlash() || w.floors.teleporting() || std::lround(v.x*512)!=10257)
                        throw std::runtime_error("Missed fatal entrance step, HP "+std::to_string(g.health)+
                                                 " x "+std::to_string(v.x*512));
                }
                for(int tick=1;tick<=wait+52;++tick) {
                    bool revived=false;
                    for(int part=1;part<=parts;++part) {
                        InputFrame in{};
                        in.use=tick==wait && part==parts;
                        revived|=g.playFrame(w,v,in,.055f/parts,480,false);
                    }
                    if (contact==2 && !g.impacts.empty() != (tick < (rd?17:19)))
                        throw std::runtime_error("Type 2 impact lifetime changed");
                    const int steps=tick+(contact==2);
                    if (w.floors.surfaceFrame != (rd ? steps%30 : (steps/2)%13))
                        throw std::runtime_error("Portal fall changed the current timer");
                    std::cout<<rd<<" "<<parts<<" "<<contact<<" "<<wait<<" "<<tick<<" "<<revived<<" "<<g.health<<" "
                             <<std::lround(v.x*512)<<" "<<std::lround(v.y*512)<<" "<<std::lround(v.z*512)<<" "
                             <<(w.floors.target>=0?-1:w.floors.rising?2:0)<<"\n";
                }
            }
        }
    }
}