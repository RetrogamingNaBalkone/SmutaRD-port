#include "audio.hpp"
#include "gameplay.hpp"
#include "input.hpp"
#include "scene.hpp"
#include <SDL.h>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <tuple>
#include <set>
#include <sstream>

using namespace smutard;
namespace fs=std::filesystem;
static void audit(const char *dir) {
    const std::set<std::string> placeholders{
        "0.WAV","B1_001.WAV","MASO2.WAV","POPALSA.WAV","PREBU.WAV","R1_005.WAV"
    };
    SDL_setenv("SDL_AUDIODRIVER","dummy",1);
    Audio audio;
    if (!audio.available()) throw std::runtime_error("Need SDL dummy driver");
    audio.pause(true);
    int decoded=0;
    for (int level=1;level<=11;++level) {
        auto w=World::load(dir,true,level,1);
        auto &bank=*w.soundBank;
        std::set<std::string> empty;
        for (auto &[name,file]:bank.waves) {
            if (audio.sound(bank,name)) {
                ++decoded;
                audio.stopEffect(bank,name);
            } else {
                if (file.bytes.size()!=148 || file.bytes.compare(36,8,"data\0\0\0\0",8))
                    throw std::runtime_error("Failed to decode "+name);
                empty.insert(name);
            }
        }
        if (empty!=placeholders) throw std::runtime_error("Unexpected empty records");
    }
    std::cout<<decoded<<" RD waves decoded, 66 empty data chunks\n";
}

static void capture(const char *dir,bool rd,bool jitter,const fs::path &route={}, int attemptMs=0) {
    auto w=World::load(dir,rd,1,1);
    View camera=spawnView(w);
    Gameplay g(w);
    const auto &bank=*w.soundBank;
    const auto prefix=std::string("build/windows/voice-trace/")+
        (attemptMs ? std::string(rd?"rd-entry-":"smuta-entry-")+std::to_string(attemptMs) : route.empty() ? std::string(rd?"rd":"smuta")+(jitter?"-variable":"-steady") : "rd-route-"+route.string());
    const auto path=prefix+".pcm";
    SDL_setenv("SDL_DISKAUDIOFILE",path.c_str(),1);
    std::ofstream log(prefix+".txt");
    Audio audio;
    if (!audio.available() || std::string(SDL_GetCurrentAudioDriver())!="disk")
        throw std::runtime_error("Need SDL disk driver");
    auto cursor=[&] { return fs::exists(path)?int(fs::file_size(path)/4):0; };
    auto wait=[&](int position) {
        auto start=SDL_GetTicks();
        while (cursor()<position) {
            if (SDL_GetTicks()-start>20000) throw std::runtime_error("Audio device stalled "+std::to_string(cursor())+"/"+std::to_string(position));
            SDL_Delay(1);
        }
    };
    std::map<std::tuple<const WaveFile*,int,size_t>,int> ids;
    const int durations[]={7,113,16,150,22,58,8,90,11,45};
    int now=0,frames=0;
    auto dispatch=[&](const SoundEvent &e) {
        auto f=bank.find(e.name);
        if (!f) throw std::runtime_error("Missing voice "+e.name);
        auto [it,added]=ids.emplace(std::make_tuple(f,e.source.role,e.source.id),int(ids.size()));
        int pos=cursor();
        audio.dispatch(bank,e);
        if (pos!=cursor()) throw std::runtime_error("Dispatch crossed a device boundary");
        log<<pos<<" "<<it->second<<" "<<int(e.action)<<" -2 "<<e.source.id<<" "
           <<int(e.source.role)<<" "<<now<<" "<<e.name<<"\n";
    };
    if (attemptMs) {
        // Five clock edges before the prompt. After confirmation three ticks
        // run together, without directional input or replaying elapsed audio.
        auto step=[&](InputFrame in,int elapsed,int simulated) {
            now+=elapsed;
            ++frames;
            g.playFrame(w,camera,in,simulated*.001f,rd?480:768,false);
            if (!g.soundEvents.empty()) {
                wait(now*441/10);
                for (const auto &event:g.soundEvents) dispatch(event);
            }
        };
        for (int i=0;i<5;++i) step({},55,55);
        step({},attemptMs,165);
        for (int tick=0;tick<=(rd?75:92);++tick) {
            InputFrame in;
            in.keyboardMovement=true;
            if (tick<(rd?8:11)) in.right=1;
            else if (tick<(rd?32:44)) in.forward=1;
            step(in,55,55);
            // Follow the live encounter across the 768-unit drop, including
            // the closed door during descent and the run-out after landing.
            if (!rd && (tick==31 || tick==34 || tick==35 || tick==43)) {
                const int y=tick==31?28070:tick==34?27728:tick==35?27614:26702;
                const int z=tick==31?2137:tick==34?1632:tick==35?1409:1289;
                if (std::lround(camera.y*512)!=y || std::lround(camera.z*512)!=z)
                    throw std::runtime_error("Drop at tick "+std::to_string(tick)+" y="+
                        std::to_string(camera.y*512)+" z="+std::to_string(camera.z*512));
            }
            int hits=rd?(tick>=46)+(tick>=55)+(tick>=65)+(tick>=75):
                        (tick>=58)+(tick>=75)+(tick>=92);
            if (g.health!=100-hits*(rd?6:10))
                throw std::runtime_error("Unexpected impact at tick "+std::to_string(tick));
        }
    } else if (!route.empty()) {
        std::ifstream input(fs::path(SDL_getenv("SMUTARD_ROUTE_ROOT"))/("rd-"+route.string())/
                            "campaign-qa/user-data/rd/poses.txt");
        if (!input) throw std::runtime_error("Missing RD pose log");
        for (std::string line;std::getline(input,line);) {
            std::istringstream row(line);
            int tick,role,action;
            size_t id;
            std::string kind,name;
            if (!(row>>tick>>kind) || kind!="sound") continue;
            if (!(row>>id>>role>>action) || !std::getline(row>>std::ws,name))
                throw std::runtime_error("Bad route event");
            now=tick*41;
            wait(now*441/10);
            dispatch({name,{SoundSource::Role(role),id},SoundEvent::Action(action)});
            ++frames;
        }
    } else for (int end:{77,77+(rd?8:11),77+(rd?32:44),77+(rd?90:120)}) {
        InputFrame in;
        in.keyboardMovement=true;
        if (now==77*55) in.right=1;
        if (now==55*(77+(rd?8:11))) in.forward=1;
        while (now<end*55) {
            int dt=std::min(end*55-now,jitter?durations[frames%10]:16);
            ++frames;
            now+=dt;
            g.playFrame(w,camera,in,dt*.001f,rd?480:768,false);
            if (g.soundEvents.empty()) continue;
            wait(now*441/10);
            for (const auto &e:g.soundEvents) dispatch(e);
        }
    }
    wait(now*441/10+44100);
    for (auto &[key,id]:ids) {
        const auto *f=std::get<0>(key);
        auto stem=prefix+"-"+std::to_string(id);
        std::ofstream(stem+".wav",std::ios::binary)<<f->bytes;
        if (rd && f->stereo44100) {
            const auto &pcm=*f->stereo44100;
            std::ofstream(stem+".raw",std::ios::binary).write(reinterpret_cast<const char*>(pcm.data()),pcm.size()*2);
        }
    }
    std::cout<<prefix<<" frames "<<frames<<" hp "<<g.health<<" sources "<<ids.size()<<"\n";
}
int main(int argc,char **argv) {
    if (argc!=3) return 2;
    fs::create_directories("build/windows/voice-trace");
    if (SDL_getenv("SDL_DISKAUDIODELAY")) return 3;
    SDL_setenv("SDL_AUDIODRIVER","disk",1);
    if (SDL_getenv("SMUTARD_ENTRY_AUDIO")) {
        for (bool rd:{false,true}) for (int ms:{165,2200})
            capture(argv[1+rd],rd,false,{},ms);
        return 0;
    }
    if (SDL_getenv("SMUTARD_ROUTE_ROOT")) {
        capture(argv[2],true,false,"keyboard");
        capture(argv[2],true,false,"twin");
        return 0;
    }
    audit(argv[2]);
    SDL_setenv("SDL_AUDIODRIVER","disk",1);
    for (bool rd:{false,true}) for (bool jitter:{false,true}) capture(argv[1+rd],rd,jitter);
}
