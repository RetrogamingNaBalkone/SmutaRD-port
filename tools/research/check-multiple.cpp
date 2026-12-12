#include "audio.hpp"
#include "gameplay.hpp"
#include "input.hpp"
#include "scene.hpp"
#include <SDL.h>
#include <filesystem>
#include <iostream>
#include <set>
#include <stdexcept>
using namespace smutard;
namespace fs=std::filesystem;

static void record(const World &w, const std::vector<SoundEvent> &events, int count) {
    auto root=fs::path("build/windows/multiple");
    fs::create_directories(root);
    auto path=root/((w.soundBank->raisingDead ? "rd" : "smuta")+std::to_string(count)+".pcm");
    SDL_setenv("SDL_DISKAUDIOFILE",path.string().c_str(),1);
    Audio audio;
    audio.pause(true);
    if (!audio.available() || std::string(SDL_GetCurrentAudioDriver())!="disk")
        throw std::runtime_error("Need SDL disk driver");
    for (int i=0;i<count;++i) audio.dispatch(*w.soundBank,events.at(i));
    audio.pause(false);
    auto start=SDL_GetTicks();
    while (!fs::exists(path) || fs::file_size(path)<4096*16) {
        if (SDL_GetTicks()-start>3000) throw std::runtime_error("No audio");
        SDL_Delay(2);
    }
}

static void test(World &w, bool rd, bool player, int hp, int parts) {
    auto &set=*w.objects;
    const auto type=std::find_if(set.projectiles.begin(),set.projectiles.end(),
        [](const auto &p){return p.clip>=0 && p.actorImpact>=0 && !p.singleStep && p.step>0;});
    if (type==set.projectiles.end()) throw std::runtime_error("Missing projectile");
    auto found=std::find_if(set.items.begin(),set.items.end(),[](const auto &a) {
        return a.kind==9 && a.moveStep!=0 && !a.deathSound.empty() && !a.sound.empty() && !a.attackSound.empty();
    });
    if (found==set.items.end()) throw std::runtime_error("Missing enemy");
    auto actor=*found;
    actor.hidden=false;
    actor.x=actor.y=20.5f;
    actor.baseZ=0;
    actor.health=hp;
    set.items.clear();
    if (!player) set.items.push_back(actor);
    set.initialEnemyAliases.clear();
    set.exits.assign(w.cells.size(),false);
    w.doors.panels.clear();
    w.floors={};
    for (auto &c:w.cells) { c={}; c.ceiling=8; }
    Gameplay g(w);
    View view{player ? 20.5f : 19.5f,20.5f,w.eyeHeight,0};
    if (player) g.health=hp;
    for (int i=0;i<3;++i) {
        Shot p{20.5f,20.5f,.01f,0,0,0,int(type-set.projectiles.begin())};
        p.hostile=player;
        p.damage=7;
        g.shots.push_back(p);
    }
    if (parts==1) {
        // Compare one slow frame with 2, 5 and 15 frames of the same duration.
        // A flash wholly inside the slow frame is presented once, so compare
        // persistent state, launch identities and the ordered sound requests.
        std::vector<std::string> expected;
        for (int frames:{1,2,5,15}) {
            auto map=w;
            auto run=g;
            auto camera=view;
            std::vector<std::string> log;
            for (int step=0;step<frames;++step) {
                run.playFrame(map,camera,{},.150f/frames,240,false);
                for (auto &e:run.soundEvents)
                    log.push_back(e.name+"/"+std::to_string(e.source.role)+"/"+
                                  std::to_string(e.source.id)+"/"+std::to_string(e.action));
                for (auto &p:run.shotEvents) {
                    if (!p.flightId) throw std::runtime_error("Missing launch id");
                    log.push_back("launch/"+std::to_string(p.flightId));
                }
            }
            log.push_back("hp/"+std::to_string(player ? run.health : run.enemyHealth[0]));
            for (auto &p:run.shots) log.push_back("flight/"+std::to_string(p.flightId));
            for (auto &h:run.impacts)
                log.push_back("impact/"+std::to_string(h.flightId)+"/"+std::to_string(h.frame));
            if (frames==1) expected=log;
            if (log!=expected) {
                std::cerr<<rd<<" "<<player<<" "<<hp<<" "<<frames<<"\n";
                for (auto &e:expected) std::cerr<<e<<" ";
                std::cerr<<"\n";
                for (auto &e:log) std::cerr<<e<<" ";
                throw std::runtime_error("Frame duration changed multiple contacts");
            }
        }
    }
    std::vector<SoundEvent> events;
    std::set<size_t> ids;
    for (int i=0;i<parts;++i) {
        g.playFrame(w,view,{},.055f/parts,240,false);
        for (auto &p:g.shotEvents) ids.insert(p.flightId);
        events.insert(events.end(),g.soundEvents.begin(),g.soundEvents.end());
    }
    if (ids.size()!=3 || ids.count(0)) throw std::runtime_error("Missing flight identifiers");
    for (auto &p:g.shots) if (!ids.erase(p.flightId)) throw std::runtime_error("Unknown survivor");
    for (auto &h:g.impacts) if (!ids.erase(h.flightId)) throw std::runtime_error("Unknown impact");
    if (!ids.empty()) throw std::runtime_error("Lost flight");
    int hurt=0,wake=0,death=0,stop=0;
    for (const auto &e:events) {
        if (e.action==SoundEvent::Play && e.name==w.playerHurtSound) ++hurt;
        else if (e.source==SoundSource{SoundSource::Wake,actor.symbol} && e.action==SoundEvent::Play) ++wake;
        else if (e.source==SoundSource{SoundSource::Death,actor.symbol} && e.action==SoundEvent::Play) ++death;
        else if (e.source==SoundSource{SoundSource::Attack,actor.symbol} && e.action==SoundEvent::Stop) ++stop;
        else throw std::runtime_error("Unexpected event "+e.name);
    }
    if (player && hp==100 && parts==1) {
        record(w,events,1);
        record(w,events,3);
    }
    std::cout<<rd<<" "<<player<<" "<<hp<<" "<<parts<<" "<<(player?g.health:g.enemyHealth[0])<<" "
             <<g.impacts.size()<<" "<<hurt<<" "<<wake<<" "<<death<<" "<<stop<<" "<<g.damageFlash()<<"\n";
}

int main(int argc,char **argv) {
    if (argc!=3) return 2;
    SDL_setenv("SDL_AUDIODRIVER","disk",1);
    for (bool rd:{false,true}) for (bool player:{false,true})
        for (int hp:{1,7,8,14,15,21,22,100}) for (int parts:{1,3,7}) {
            auto w=World::load(argv[1+rd],rd,1,1);
            test(w,rd,player,hp,parts);
        }
}
