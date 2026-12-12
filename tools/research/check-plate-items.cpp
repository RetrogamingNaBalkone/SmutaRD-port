#include "gameplay.hpp"
#include "input.hpp"
#include "scene.hpp"
#include <iostream>
#include <stdexcept>
using namespace smutard;

int main(int argc,char **argv) {
    if (argc!=3) return 2;
    for (int rd:{0,1}) for (int d=1;d<=(rd?1:3);++d) for (int l=1;l<=10+rd;++l) {
        const auto map=World::load(argv[1+rd],rd,l,d);
        const auto &set=*map.objects;
        for (size_t n=0;n<set.items.size();++n) {
            const auto &a=set.items[n];
            if (a.kind==9 || a.hidden) continue;
            const int cell=int(a.y)*map.width+int(a.x);
            const auto &c=map.cells[cell];
            if (c.terrainType!=13 || c.value<0) continue;
            const auto &group=set.encounterGroups[c.symbol];
            for (int hp:{0,1,10,30,99,100}) for (int parts:{1,3,5}) {
                auto w=map;
                Gameplay g(w);
                g.health=hp;
                // Exercise full supply slots independently of hand selection.
                for (int id=1;id<10;++id) {
                    g.owned[id]=true;
                    g.ammo[id]=g.capacity[id]=a.action>=50?a.value:20;
                }
                View view{a.x,a.y,c.floor+w.eyeHeight,0};
                for(int i=0;i<parts;++i) {
                    g.playFrame(w,view,{},.055f/parts,480,false);
                    if (i+1<parts && (!g.active[n] || g.keys || g.health!=hp))
                        throw std::runtime_error("Contact before scheduled tick");
                    for(size_t j=0;j<set.items.size();++j) {
                        const auto &b=set.items[j];
                        if (b.kind!=9 || !b.hidden || group.find(char(b.symbol))==std::string::npos) continue;
                        if (g.active[j]!=(i+1==parts))
                            throw std::runtime_error("Incorrect plate placement "+std::to_string(l)+" "+std::to_string(b.symbol));
                    }
                }
                int sounds=0;
                for (const auto &s:g.soundEvents) if(s.name==a.sound && s.source.role==SoundSource::Effect) ++sounds;
                std::cout<<rd<<" "<<l<<" "<<d<<" "<<cell<<" "<<hp<<" "<<parts<<" "
                         <<a.kind<<" "<<a.action<<" "<<a.value<<" "<<int(c.symbol)<<" "<<c.value<<" "
                         <<group.size()<<" "<<g.health<<" "<<g.keys<<" "<<!g.active[n]<<" "<<g.damageFlash()
                         <<" "<<sounds<<"\n";
            }
        }
    }
}