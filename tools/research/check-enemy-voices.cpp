#include "gameplay.hpp"
#include "input.hpp"
#include "scene.hpp"
#include <iostream>
#include <stdexcept>
using namespace smutard;

int main(int argc, char **argv) {
    if (argc!=3) return 2;
    for (int rd=0;rd<2;++rd) for (int d=1;d<=(rd?1:3);++d)
        for (int l=1;l<=10+rd;++l) {
            auto w=World::load(argv[rd+1],rd,l,d);
            auto &set=*w.objects;
            const auto items=set.items;
            set.initialEnemyAliases.clear();
            const auto shot=std::find_if(set.projectiles.begin(),set.projectiles.end(),
                [](const auto &p){ return p.clip>=0 && p.damage>0 && !p.singleStep; });
            if (shot==set.projectiles.end()) throw std::runtime_error("Missing projectile");
            w.doors.panels.clear();
            w.floors={};
            for (auto &c:w.cells) {
                c={};
                c.ceiling=8;
            }
            set.exits.assign(w.cells.size(),false);
            for (auto a:items) if (a.kind==9) {
                // Use the installed clips, sounds and symbol in a controlled
                // encounter. Activate hidden actors without their map trigger.
                a.hidden=false;
                a.x=a.y=20.5f;
                a.baseZ=0;
                a.health=1;
                set.items={a};
                Gameplay g(w);
                View v{19.5f,20.5f,w.eyeHeight,0};
                g.shots.push_back({a.x,a.y,.01f,0,0,0,int(shot-set.projectiles.begin())});
                g.update(w,v,{},.055f);
                if (g.enemyHealth[0]) throw std::runtime_error("Missing damage");
                std::cout<<rd<<" "<<l<<" "<<d<<" "<<int(a.symbol)<<" "<<a.sound<<" "<<a.attackSound<<" "<<a.deathSound;
                for (auto &e:g.soundEvents) {
                    if (e.source.role!=SoundSource::Wake && e.source.role!=SoundSource::Attack &&
                        e.source.role!=SoundSource::Death) continue;
                    if (e.source.id!=a.symbol) throw std::runtime_error("Wrong voice owner");
                    std::cout<<" "<<int(e.source.role)<<":"<<int(e.action)<<":"<<e.name;
                }
                std::cout<<"\n";
            }
        }
}
