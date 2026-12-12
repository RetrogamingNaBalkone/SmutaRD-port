#include "gameplay.hpp"
#include "input.hpp"
#include "scene.hpp"
#include <cmath>
#include <iostream>
#include <iterator>
#include <set>
#include <stdexcept>
using namespace smutard;

static void run(World &w, LevelObject a, int first, int next, int repeat, int delay, bool visible, int third, int gap) {
    auto &set=*w.objects;
    auto &plate=w.cells[20*64+20];
    plate.terrainType=13;
    plate.value=0;
    plate.symbol=first;
    // Preserve the installed animation, drop, voices and symbols. Use one
    // isolated mobile actor without a pursuit path or a working attack.
    a.x=24.5f;
    a.y=20.5f;
    a.baseZ=0;
    a.health=40;
    a.hidden=true;
    a.moveStep=.00001f;
    a.wakeDistance=0;
    a.attackClip=-1;
    a.yawDegrees=0;
    if (a.sightFlags!=8) throw std::runtime_error("Unexpected summon flags");
    set.items={a};
    Gameplay g(w);
    View view{20.5f,20.5f,.5f,visible?0.f:3.14159265f};
    g.update(w,view,{},0);
    if (!g.active[0]) throw std::runtime_error("Missing initial placement");
    const int limit=repeat==2 && delay==1 && gap==0 ? 512 : 48;
    for (int tick=1;tick<=limit;++tick) {
        if (tick==repeat) plate.symbol=next;
        if (gap && tick==repeat+delay+gap) plate.symbol=third;
        if (tick==1 || tick==repeat+delay || (gap && tick==repeat+delay+gap+2))
            g.shots.push_back({a.x,a.y,.3f,0,0,0,2});
        g.update(w,view,{},.055f);
        int frame=-1;
        if (g.active[0] && !g.enemyHealth[0]) frame=g.spriteFrame[0]-set.clips[a.deathClip].firstFrame;
        int wake=0,death=0,stop=0;
        for (auto &e:g.soundEvents) {
            if (e.source.id!=a.symbol) continue;
            if (e.source.role==SoundSource::Wake && e.name==a.sound) ++wake;
            if (e.source.role==SoundSource::Death && e.name==a.deathSound) ++death;
            if (e.source.role==SoundSource::Attack && e.name==a.attackSound && e.action==SoundEvent::Stop) ++stop;
        }
        bool drop=false;
        for(size_t i=1;i<g.actors.size();++i) if(g.active[i] && g.actors[i].kind!=9) {
            const auto &item=set.drops[a.drop];
            const auto &found=g.actors[i];
            if (found.clip!=item.clip || found.action!=item.action || found.value!=item.value ||
                found.x!=a.x || found.y!=a.y || drop)
                throw std::runtime_error("Incorrect or duplicate drop");
            drop=true;
        }
        std::cout<<tick<<" "<<g.kills<<" "<<g.enemyHealth[0]<<" "<<(g.enemyAtCell(20*64+24)>=0)
                 <<" "<<frame<<" "<<drop<<" "<<wake<<" "<<death<<" "<<stop;
        if (limit==512 && (tick<=3 || tick==8 || tick==16 || tick==24 || tick==128 || tick==512)) {
            for (int h:{501,int(a.sightHeight),a.sightHeight+1})
                std::cout<<" "<<g.movingLayerAllows(20*64+24,h)<<" "<<g.movingLayerAllows(20*64+24,h,true);
        }
        std::cout<<"\n";
    }
}

// Start on the first of three adjacent RD 11 plates and cross them
// with normal movement. Only the incoming contacts are injected.
static void corridor(const char *dir) {
    auto base=World::load(dir,true,11,1);
    auto &set=*base.objects;
    auto actor=std::find_if(set.items.begin(),set.items.end(),[](auto &a){return a.kind==9 && a.symbol==76;});
    auto shot=std::find_if(set.projectiles.begin(),set.projectiles.end(),
        [](auto &p){return !p.singleStep && p.damage>=4 && p.clip>=0;});
    if (actor==set.items.end() || shot==set.projectiles.end()) throw std::runtime_error("Missing RD 11 assets");
    const auto n=actor-set.items.begin();
    const int id=int(shot-set.projectiles.begin());
    for (bool third:{false,true}) for (int parts:{1,3,5}) {
        auto w=base;
        Gameplay g(w);
        View v{48.5f,12.5f,w.cells[12*64+48].floor+w.eyeHeight,0};
        for (int tick=1;tick<=(third?32:512);++tick) {
            InputFrame in{};
            in.keyboardMovement=true;
            in.forward=tick<(third?12:7);
            const bool hit=tick==(third?2:3) || tick==7 || (third && tick==12);
            if (hit) {
                const auto &a=g.actors[n];
                g.shots.push_back({a.x,a.y,a.baseZ+.01f,0,0,0,id});
            }
            int deaths=0;
            for (int part=0;part<parts;++part) {
                g.playFrame(w,v,in,.055f/parts,480,false);
                for (auto &e:g.soundEvents)
                    if (e.source.id==76 && e.source.role==SoundSource::Death) ++deaths;
            }
            if (tick==20 || tick==512) {
                View probe{47.5f,15.5f,w.cells[15*64+47].floor+w.eyeHeight,1.57079633f};
                View control=probe;
                for (int i=0;i<20;++i) {
                    movePlayer(w,probe,.1f,0,.055f,&g);
                    movePlayer(w,control,.1f,0,.055f);
                }
                if (std::abs(control.y*512-8960)>.05f || std::abs(probe.y*512-(third?8960:7953))>.05f)
                    throw std::runtime_error("RD 11 passage changed");
            }
            const bool dropped=third && tick>=17;
            const int kills=(tick>=6?8:0)+(third && tick>=11?8:0)+int(dropped);
            const bool revived=tick<(third?2:3) || tick==6 || (third && tick==11);
            if (deaths!=int(hit) || g.kills!=kills || g.active[n]==dropped ||
                g.enemyHealth[n]!=(revived?4:0) || g.actors.size()!=set.items.size()+int(dropped))
                throw std::runtime_error("RD 11 plate sequence changed at tick "+std::to_string(tick));
            if (!third && tick>=8 && g.spriteFrame[n]!=set.clips[actor->deathClip].firstFrame+(tick/2-3)*2%8)
                throw std::runtime_error("RD 11 duplicate animation timers changed");
            if (dropped && (g.actors.back().action!=0 || g.actors.back().value!=-5))
                throw std::runtime_error("RD 11 incorrect hazard");
        }
    }
}

int main(int argc,char **argv) {
    if (argc!=3) return 2;
    corridor(argv[2]);
    for (int rd=0;rd<=1;++rd) for (int d=1;d<=(rd?1:3);++d) for (int l=1;l<=10+rd;++l) {
        auto w=World::load(argv[rd+1],rd,l,d);
        auto &set=*w.objects;
        const auto items=set.items;
        const auto cells=w.cells;
        set.initialEnemyAliases.clear();
        set.sightBoundary.assign(w.cells.size(),0);
        set.traceLength=16;
        set.exits.assign(w.cells.size(),false);
        w.cells.assign(w.cells.size(),Cell{});
        w.doors={};
        auto &parent=set.projectiles[2];
        parent.singleStep=false;
        parent.step=12.f/w.cellSide;
        parent.damage=40;
        parent.actorImpact=parent.clip;
        for (auto &a:items) if (a.kind==9) {
            std::set<int> sensors;
            for (auto &c:cells)
                if (c.terrainType==13 && set.encounterGroups[c.symbol].find(char(a.symbol))!=std::string::npos)
                    sensors.insert(c.symbol);
            if (sensors.size()<2) continue;
            if (!a.hidden || a.moveStep<=0 || set.drops[a.drop].clip<0 || set.drops[a.drop].action==10) throw std::runtime_error("Unexpected actor");
            const auto &death=set.clips.at(a.deathClip);
            auto &flight=set.clips.at(parent.clip);
            for (int i=0;i<flight.count;++i) set.durationMs[flight.firstFrame+i]=30000;
            std::cout<<"actor "<<rd<<" "<<l<<" "<<d<<" "<<int(a.symbol)<<" "<<int(a.drop)<<" "<<sensors.size()<<" "<<a.sightHeight;
            for(int i=0;i<death.framesPerDirection;++i) std::cout<<" "<<set.durationMs[death.firstFrame+i];
            std::cout<<"\n";
            for(int visible:{0,1}) for(int repeat=2;repeat<=20;++repeat) for(int delay:{1,3,7}) {
                for (int gap:{0,1,6,16}) {
                    if (gap && (sensors.size()!=3 || (repeat!=2 && repeat!=8 && repeat!=16))) continue;
                    std::cout<<"case "<<visible<<" "<<repeat<<" "<<delay<<" "<<gap<<"\n";
                    run(w,a,*sensors.begin(),*sensors.rbegin(),repeat,delay,visible,*std::next(sensors.begin()),gap);
                }
            }
        }
    }
}