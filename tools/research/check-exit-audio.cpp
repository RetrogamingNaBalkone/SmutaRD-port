#include "audio.hpp"
#include "gameplay.hpp"
#include "input.hpp"
#include "scene.hpp"
#include <SDL.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace smutard;
namespace fs = std::filesystem;

// Wait for whole SDL blocks rather than assuming a wall-clock device latency.
static void waitBlocks(const fs::path &path, int blocks) {
    auto start = SDL_GetTicks();
    while (!fs::exists(path) || fs::file_size(path) < 4096u*blocks) {
        if (SDL_GetTicks()-start > 5000) throw std::runtime_error("Missing SDL recording");
        SDL_Delay(2);
    }
}

static void record(const World &w, const std::vector<SoundEvent> &events, const std::string &stem) {
    const auto &bank=*w.soundBank;
    const auto path=fs::path("build/windows/exit-audio")/(stem+".pcm");
    SDL_setenv("SDL_DISKAUDIOFILE",path.string().c_str(),1);
    Audio audio;
    audio.pause(true);
    if (!audio.available() || std::string(SDL_GetCurrentAudioDriver())!="disk")
        throw std::runtime_error("Missing SDL disk driver");
    const auto &name=events.front().name;
    // RD's other voice shares the exit WAV but owns a separate buffer.
    if (!audio.sound(bank,bank.raisingDead?name:"s2_005.wav",-1,{SoundSource::Attack,218}))
        throw std::runtime_error("Missing attack");
    if (bank.raisingDead) {
        if (!audio.sound(bank,name,66)) throw std::runtime_error("Missing door voice");
        const auto &pcm=*bank.find(name)->stereo44100;
        std::ofstream(path.string()+".ref",std::ios::binary).write(
            reinterpret_cast<const char*>(pcm.data()),pcm.size()*sizeof(pcm[0]));
    } else {
        for (auto sample:{"s2_005.wav","DOOR.WAV","endtxt.wav"})
            std::ofstream(path.parent_path()/sample,std::ios::binary)<<bank.find(sample)->bytes;
        audio.dispatch(bank,{"DOOR.WAV",{SoundSource::Door,66},SoundEvent::Continue});
    }
    audio.pause(false);
    waitBlocks(path,14);
    int target=14;
    for (const auto &event : events) {
        audio.dispatch(bank,event);
        target+=3;
        waitBlocks(path,target);
    }
    audio.stopDoorLoops();
    waitBlocks(path,target+18);
    // As in the main loop, a level change clears outstanding effects.
    audio.music(path.parent_path(),bank.raisingDead,0);
    waitBlocks(path,target+23);
}

// Fill the mixer from the first RD map, then leave just the oldest voice.
static void recordCrowd(const World &w) {
    const auto &bank=*w.soundBank;
    const auto root=fs::path("build/windows/exit-audio");
    const auto path=root/"crowd.pcm";
    SDL_setenv("SDL_DISKAUDIOFILE",path.string().c_str(),1);
    Audio audio;
    audio.pause(true);
    if (!audio.available() || std::string(SDL_GetCurrentAudioDriver())!="disk")
        throw std::runtime_error("Missing SDL disk driver");
    std::vector<SoundEvent> events;
    std::vector<int> mixed(2*1024*12);
    for (const auto &actor:w.objects->items) {
        if (actor.kind!=9) continue;
        SoundSource src{SoundSource::Attack,actor.symbol};
        if (!audio.sound(bank,actor.attackSound,-1,src)) continue;
        auto &pcm=*bank.find(actor.attackSound)->stereo44100;
        if (events.empty())
            std::ofstream(root/"oldest.ref",std::ios::binary).write(
                reinterpret_cast<const char*>(pcm.data()),pcm.size()*sizeof(pcm[0]));
        for (size_t i=0;i<std::min(mixed.size(),pcm.size());++i)
            mixed[i]=std::clamp(mixed[i]+pcm[i],-32768,32767);
        events.push_back({actor.attackSound,src,SoundEvent::Stop});
    }
    if (events.size()<=16) throw std::runtime_error("Missing crowd");
    std::vector<std::int16_t> ref(mixed.begin(),mixed.end());
    std::ofstream(root/"crowd.ref",std::ios::binary).write(
        reinterpret_cast<const char*>(ref.data()),ref.size()*sizeof(ref[0]));
    audio.pause(false);
    waitBlocks(path,9);
    audio.pause(true);
    for (size_t i=1;i<events.size();++i) audio.dispatch(bank,events[i]);
    audio.pause(false);
    waitBlocks(path,18);
    std::cout<<events.size()<<" RD voices, retained oldest\n";
}

int main(int argc, char **argv) {
    if (argc!=3) return 2;
    if (SDL_getenv("SDL_DISKAUDIODELAY")) return 3;
    fs::create_directories("build/windows/exit-audio");
    SDL_setenv("SDL_AUDIODRIVER","disk",1);
    for (int rd=0;rd<2;++rd) {
        int cells=0, contacts=0;
        for (int d=1;d<=(rd?1:3);++d) for (int l=1;l<=(rd?11:10);++l) {
            auto base=World::load(argv[rd+1],rd,l,d);
            if (rd && l==1) recordCrowd(base);
            bool first=true;
            for (int j=0;j<int(base.cells.size());++j) {
                if (!base.objects->exits[j]) continue;
                ++cells;
                for (int parts : {1,3,5}) {
                    auto w=base;
                    Gameplay g(w);
                    View v{float(j%w.width)+.5f,float(j/w.width)+.5f,w.cells[j].floor+w.eyeHeight,0};
                    std::vector<SoundEvent> events;
                    int updates=0;
                    while (!g.exitReached && updates<parts*10) {
                        ++updates;
                        g.playFrame(w,v,{},.055f/parts,480,false);
                        for (auto &e:g.soundEvents) if (e.action==SoundEvent::RestartExit) {
                            if (updates%parts || e.name!=(rd?"SEKRET1.WAV":l==10?"endtxt.wav":"0.WAV"))
                                throw std::runtime_error("Wrong surface trigger");
                            events.push_back(e);
                            ++contacts;
                        }
                    }
                    if (!g.exitReached || updates!=(rd?2:3)*parts || int(events.size())!=updates/parts)
                        throw std::runtime_error("Unexpected exit timing");
                    if (first && d==1 && (l==1 || (!rd && l==10)))
                        record(w,events,rd?"rd":l==10?"ending":"silent");
                    first=false;
                }
            }
            if (first) throw std::runtime_error("No exit");
        }
        std::cout<<rd<<" exit cells "<<cells<<" contacts "<<contacts<<"\n";
    }
}
