#include "gameplay.hpp"
#include "audio.hpp"
#include "scene.hpp"
#include "sound_bank.hpp"
#include "input.hpp"
#include <SDL.h>
#include <array>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>

using namespace smutard;

static void overlap(World &w, const View &view, int id, Audio &audio) {
    const auto &type=w.objects->projectiles[id];
    const auto &bank=*w.soundBank;
    const auto &wav=bank.find(type.impactSound)->bytes;
    const bool audible=wav.compare(36,8,"data\0\0\0\0",8)!=0;
    for (bool body : {false,true}) for (int gap : {0,1}) {
        Gameplay g(w);
        std::array<bool,3> started{}, retired{};
        bool overlapped=false;
        for (int tick=0; tick<100; ++tick) {
            for (int which : {0,1}) {
                if (tick!=which*gap) continue;
                Shot p{};
                p.type=id;
                p.hostile=body && !which;
                p.x=p.y=20.5f;
                p.z=p.hostile ? .5f : 0.f;
                p.dx=1;
                p.delayMs=which ? w.objects->durationMs[w.objects->clips[type.clip].firstFrame] : 0;
                p.displayed=w.objects->clips[type.clip].firstFrame;
                g.shots.push_back(p);
            }
            g.update(w,view,{},.055f);
            for (const auto &event : g.soundEvents) {
                auto s=event.source;
                if (s.role!=SoundSource::Impact || !s.id || retired.at(s.id) || event.name!=type.impactSound)
                    throw std::runtime_error("Wrong impact source");
                if (event.action==SoundEvent::Stop) {
                    retired.at(s.id)=true;
                    audio.dispatch(bank,event);
                    if (audible) {
                        if (!audio.sound(bank,event.name,-1,s))
                            throw std::runtime_error("Retired impact still playing");
                        audio.stopEffect(bank,event.name,s);
                    }
                } else {
                    if (started.at(s.id) || event.action!=SoundEvent::Play ||
                        audio.sound(bank,event.name,-1,s)!=audible)
                        throw std::runtime_error("Overlapping impact rejected");
                    started.at(s.id)=true;
                }
            }
            if (g.impacts.size()==2) overlapped=true;
            for (const auto &hit : g.impacts) {
                if (retired.at(hit.flightId)) throw std::runtime_error("Live effect already stopped");
            }
            for (std::size_t i : {1,2}) {
                if (!started[i] || retired[i]) continue;
                if (audio.sound(bank,type.impactSound,-1,{SoundSource::Impact,i}))
                    throw std::runtime_error("Other impact silenced");
            }
            if (retired[1] && retired[2]) break;
        }
        if ((!gap && !overlapped) || started[1]==body || !started[2] || !retired[1] || !retired[2])
            throw std::runtime_error("Incomplete overlap sequence for projectile "+std::to_string(id));
    }
}

int main(int argc, char **argv) {
    bool pairs=argc==4 && std::string_view(argv[3])=="--overlap";
    if (argc!=3 && !pairs) return 2;
    SDL_setenv("SDL_AUDIODRIVER","dummy",1);
    Audio audio;
    audio.pause(true);
    int counts[2]{};
    std::set<std::string> seen;
    for (int rd : {0,1}) for (int d=1; d<=(rd ? 1 : 3); ++d) for (int l=1; l<=10+rd; ++l) {
        auto w = World::load(argv[1+rd],rd,l,d);
        auto &set = *w.objects;
        set.items.clear();
        set.initialEnemyAliases.clear();
        set.encounterGroups = {};
        w.doors.panels.clear();
        w.playerHurtSound.clear();
        const int center = 20*w.width+20;
        set.exits[center] = 0;
        w.cells[center] = {};
        w.cells[center].ceiling = 2;
        View view{20.5f,20.5f,w.eyeHeight,0};
        for (auto &type : set.projectiles) {
            if (type.clip < 0) continue;
            const int id = int(&type-set.projectiles.data());
            if (type.impactSound.empty() || !w.soundBank->find(type.impactSound))
                throw std::runtime_error("Missing map impact sound");
            if (pairs) {
                overlap(w,view,id,audio);
                counts[rd]+=4;
                continue;
            }
            for (int body : {0,1}) {
                const int clip = body ? type.actorImpact : type.wallImpact;
                std::ostringstream key;
                key << rd << ' ' << id << ' ' << body << ' ' << type.singleStep;
                for (int c : {type.clip,clip}) {
                    const auto &fl = set.clips.at(c);
                    key << ' ' << fl.framesPerDirection;
                    for (int i=0;i<fl.framesPerDirection;++i)
                        key << ' ' << set.durationMs[fl.firstFrame+i];
                }
                if (!seen.insert(key.str()).second) continue;
                const auto &flight = set.clips[type.clip];
                for (int delay = set.durationMs[flight.firstFrame]; ; delay = std::max(0,delay-41)) {
                    Gameplay g(w);
                    Shot p{};
                    p.type = id;
                    p.hostile = body;
                    p.x = p.y = 20.5f;
                    p.z = body ? .5f : 0.f;
                    p.dx = 1;
                    p.delayMs = delay;
                    p.displayed = flight.firstFrame;
                    g.shots.push_back(p);
                    std::cout << key.str() << ' ' << delay;
                    for (int tick=0;;++tick) {
                        if (tick > 100) throw std::runtime_error("Effect failed to retire");
                        g.update(w,view,{},.055f);
                        if (!g.shots.empty() || (tick==0 && g.impacts.empty()))
                            throw std::runtime_error("Contact missed");
                        const bool retired=g.impacts.empty();
                        if (g.soundEvents.size() != std::size_t(retired || (!body && !tick)) ||
                            (!g.soundEvents.empty() && (g.soundEvents.front().name != type.impactSound ||
                             g.soundEvents.front().action != (retired ? SoundEvent::Stop : SoundEvent::Play))))
                            throw std::runtime_error("Unexpected impact sound");
                        if (retired) break;
                        const auto &e = g.impacts.front();
                        if (e.clip!=clip) throw std::runtime_error("Wrong impact clip");
                        const int frame = clip != type.clip && e.frame >= flight.firstFrame && e.frame < flight.firstFrame + flight.count
                            ? e.frame-flight.firstFrame : e.frame-set.clips[clip].firstFrame+100;
                        std::cout << ' ' << frame << ' ' << e.phase << ' ' << e.delayMs;
                    }
                    std::cout << '\n';
                    if (!delay) break;
                }
            }
        }
    }
    if (pairs) {
        if (!counts[0] || !counts[1]) return 1;
        std::cout << "Paired impacts Smuta " << counts[0] << " RD " << counts[1] << '\n';
    }
}
