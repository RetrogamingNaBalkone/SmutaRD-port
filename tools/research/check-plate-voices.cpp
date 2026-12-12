#include "gameplay.hpp"
#include "scene.hpp"
#include "input.hpp"
#include <iostream>
#include <stdexcept>
using namespace smutard;

static bool checkKey(World &w, Gameplay &g, View &v, int parts) {
    auto tick=[&] {
        for (int i=0;i<parts;++i) g.playFrame(w,v,{},.055f/parts,240,false);
    };
    const auto original=w.objects->items.size();
    size_t index=original;
    for (int t=0;t<100;++t) {
        while (index<g.actors.size() && (g.actors[index].action!=10 || g.actors[index].value!=1)) ++index;
        if (index<g.actors.size()) break;
        tick();
    }
    if (index>=g.actors.size() || !g.active[index] || (g.keys&1))
        throw std::runtime_error("Missing yellow key drop");
    auto &key=g.actors[index];
    v={key.x,key.y,w.cells[int(key.y)*w.width+int(key.x)].floor+w.eyeHeight,0};
    const auto at=int(key.y)*w.width+int(key.x);
    tick();
    // A retiring callback can defer the player until the next ring pass.
    const bool deferred=w.floors.pickupCell<0;
    if (deferred) {
        if (!g.active[index] || (g.keys&1)) throw std::runtime_error("Premature key pickup");
        tick();
    }
    if (w.floors.pickupCell!=at) throw std::runtime_error("Player missed key cell");
    if (!(g.keys&1) || g.active[index]) throw std::runtime_error("Key not picked up");
    for (auto &panel:w.doors.panels) if (panel.mask==1 && panel.type==7 && panel.mode!=10 &&
            w.doors.states[panel.symbol].phase==DoorState::Closed) {
        if (w.doors.useAt(panel.x,panel.y,0)!=1 || w.doors.useAt(panel.x,panel.y,g.keys)!=0 ||
            w.doors.states[panel.symbol].phase!=DoorState::Opening)
            throw std::runtime_error("Yellow key did not unlock door");
        return deferred;
    }
    throw std::runtime_error("No locked door");
}

int main(int argc,char **argv) {
    if (argc!=3) return 2;
    for (bool rd:{false,true}) {
        int cells=0, signals=0, fixed=0, stationary=0, deferred=0;
        for (int d=1;d<=(rd?1:3);++d) for (int l=1;l<=(rd?11:10);++l) {
            auto map=World::load(argv[rd+1],rd,l,d);
            auto &set=*map.objects;
            auto type=std::find_if(set.projectiles.begin(),set.projectiles.end(),[](auto &p){
                return p.clip>=0 && p.actorImpact>=0 && p.wallImpact>=0 && !p.singleStep &&
                       p.step>0 && !p.impactSound.empty();
            });
            if (type==set.projectiles.end()) throw std::runtime_error("No projectile");
            // Keep the probe inside the spawn cell through both scheduler visits.
            type->step=12.f/map.cellSide;
            for (int k=0;k<int(map.cells.size());++k) {
                auto &c=map.cells[k];
                if (c.terrainType!=13 || c.value<0) continue;
                auto &group=set.encounterGroups[c.symbol];
                if (group.empty()) continue;
                const bool key=!rd && l==10 && c.symbol=='@';
                auto item=std::find_if(set.items.begin(),set.items.end(),[&](auto &a){
                    return a.kind==9 && a.hidden && group.find(char(a.symbol))!=std::string::npos &&
                           (!key || a.symbol==0xe9);
                });
                if (item==set.items.end()) throw std::runtime_error("No hidden actor");
                auto n=item-set.items.begin();
                ++cells;
                signals+=c.value>0;
                stationary+=item->moveStep==0;
                for (bool first:{false,true}) for (int parts:{1,3,7}) {
                    auto w=map;
                    Gameplay g(w);
                    View v{k%w.width+.5f,k/w.width+.5f,c.floor+w.eyeHeight,0};
                    Shot shot{item->x-16.f/w.cellSide,item->y,item->baseZ+.02f,1,0,0,int(type-set.projectiles.begin())};
                    shot.damage=1000;
                    g.shots.push_back(shot);
                    if (first) {
                        // Register flight before player, keeping the plate dormant on the setup tick.
                        w.cells[k].terrainType=0;
                        g.update(w,v,{},.055f);
                        w.cells[k]=c;
                        if (g.active[n] || g.shots.empty()) throw std::runtime_error("Early contact");
                    }
                    std::vector<SoundEvent> events;
                    auto tick=[&] {
                        for (int i=0;i<parts;++i) {
                            g.playFrame(w,v,{},.055f/parts,240,false);
                            events.insert(events.end(),g.soundEvents.begin(),g.soundEvents.end());
                        }
                    };
                    tick();
                    for (size_t j=0;j<set.items.size();++j) {
                        auto &a=set.items[j];
                        if (a.kind!=9 || !a.hidden || group.find(char(a.symbol))==std::string::npos) continue;
                        if (!g.active[j]) throw std::runtime_error("Missing group member "+std::to_string(l)+"/"+std::to_string(k)+"/"+std::to_string(a.symbol));
                    }
                    if (!g.active[n] || g.enemyHealth[n]!=(first ? 0 : item->health))
                        throw std::runtime_error("Wrong activation order");
                    if (!first) {
                        if (std::none_of(g.shots.begin(),g.shots.end(),[](auto &s){return s.flightId==1;}))
                            throw std::runtime_error("Flight lost before placement");
                        tick();
                    }
                    auto impact=std::find_if(g.impacts.begin(),g.impacts.end(),[](auto &h){return h.flightId==1;});
                    const bool wall=item->moveStep==0;
                    if (g.enemyHealth[n] || impact==g.impacts.end() ||
                        impact->clip!=(wall ? type->wallImpact : type->actorImpact))
                        throw std::runtime_error("Wrong impact");
                    if (c.value>0) {
                        auto sensor=std::find_if(w.doors.sensors.begin(),w.doors.sensors.end(),
                            [&](const auto &s){return s.symbol==c.symbol;});
                        if (sensor==w.doors.sensors.end()) throw std::runtime_error("Missing plate");
                        auto signal=std::find_if(events.begin(),events.end(),[&](const auto &e){
                            return e.source==SoundSource{SoundSource::Plate,size_t(c.symbol)} &&
                                   e.action==SoundEvent::Play && e.name==sensor->sound;
                        });
                        auto door=std::find_if(events.begin(),events.end(),[&](const auto &e){
                            return e.source==SoundSource{SoundSource::Door,size_t(sensor->target)} &&
                                   e.action==SoundEvent::Continue;
                        });
                        if (signal>=door || door==events.end() ||
                            w.doors.states[sensor->target].phase!=DoorState::Opening)
                            throw std::runtime_error("Door event "+std::to_string(l)+"/"+std::to_string(k));
                    }
                    std::string order;
                    for (auto &e:events) {
                        if (e.source==SoundSource{SoundSource::Plate,size_t(c.symbol)} && e.action==SoundEvent::Play) order+='P';
                        if (e.source==SoundSource{SoundSource::Wake,item->symbol} && e.name==item->sound && e.action==SoundEvent::Play) order+='W';
                        if (e.source==SoundSource{SoundSource::Death,item->symbol} && e.name==item->deathSound && e.action==SoundEvent::Play) order+='D';
                        if (e.source==SoundSource{SoundSource::Attack,item->symbol} && e.name==item->attackSound && e.action==SoundEvent::Stop) order+='S';
                        if (e.source==SoundSource{SoundSource::Impact,1} && e.name==type->impactSound && e.action==SoundEvent::Play) order+='I';
                    }
                    if (order!=std::string(c.value>0 ? "P" : "")+"WDS"+(wall ? "I" : ""))
                        throw std::runtime_error("Wrong audio order "+order);
                    if (key) {
                        deferred+=checkKey(w,g,v,parts);
                        ++fixed;
                    }
                }
            }
        }
        std::cout<<rd<<" cells "<<cells<<" signals "<<signals<<" stationary "<<stationary<<" key "<<fixed<<" deferred "<<deferred<<"\n";
        if (cells!=(rd?763:87) || signals!=(rd?0:59) || fixed!=(rd?0:72) || deferred!=(rd?0:36) || stationary!=(rd?9:18))
            throw std::runtime_error("Map coverage changed");
    }
}
