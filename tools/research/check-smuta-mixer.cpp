#include "audio.hpp"
#include "gameplay.hpp"
#include "input.hpp"
#include "scene.hpp"
#include "smuta_mixer.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <tuple>
#include <sstream>

using namespace smutard;
namespace fs = std::filesystem;

// Replay every request, including stops, door continuations and exit resets.
// Route samples are spaced by 41 ms. Preserve fractions of an output frame.
static void replay(const SoundBank &bank,const fs::path &poses,const std::string &prefix) {
    std::ifstream input(poses);
    if (!input) throw std::runtime_error("Missing "+poses.string());
    std::ofstream log(prefix+".txt"), pcm(prefix+".pcm",std::ios::binary);
    std::map<std::tuple<const WaveFile*,int,size_t>,int> ids;
    SmutaMixer mixer;
    int position=0;
    auto advance=[&](int limit) {
        while (position<limit) {
            const int count=std::min(1024,limit-position);
            std::int16_t frames[2048]{};
            mixer.mix(frames,count);
            pcm.write(reinterpret_cast<const char*>(frames),count*4);
            position+=count;
        }
    };
    int last=0;
    for (std::string line;std::getline(input,line);) {
        int tick,role,action;
        size_t id;
        std::string kind,name;
        std::istringstream row(line);
        if (!(row>>tick>>kind) || kind!="sound") continue;
        if (!(row>>id>>role>>action) || !std::getline(row>>std::ws,name) || tick<last)
            throw std::runtime_error("Bad route event");
        last=tick;
        advance(tick*41*441/10);
        auto file=bank.find(name);
        if (!file) throw std::runtime_error("Missing voice "+name);
        const auto [it,added]=ids.emplace(std::make_tuple(file,role,id),int(ids.size()));
        if (added) std::ofstream(prefix+"-"+std::to_string(it->second)+".wav",std::ios::binary)<<file->bytes;
        SoundSource source{SoundSource::Role(role),id};
        int result=-1;
        if (action==SoundEvent::Stop) {
            if (role==SoundSource::Door) mixer.stopDoors(int(id));
            else mixer.stop(*file,source);
        } else {
            if (action==SoundEvent::RestartExit) mixer.reset();
            result=mixer.play(*file,source,action==SoundEvent::Continue ? int(id) : -1);
        }
        log<<position<<" "<<it->second<<" "<<action<<" "<<result<<" "<<id<<" "<<role<<" "<<tick<<" "<<name<<"\n";
    }
    advance(position+44100);
    if (!log || !pcm || !last) throw std::runtime_error("Invalid route recording");
    std::cout<<prefix<<" "<<ids.size()<<" voices "<<position<<" frames\n";
}

int main(int argc, char **argv) {
    if (argc != 3 && argc != 4) return 2;
    fs::path root = "build/windows/voice-trace";
    fs::create_directories(root);
    if (argc==4) {
        const auto w=World::load(argv[1],false,1,1);
        for (std::string device:{"keyboard","twin"})
            replay(*w.soundBank,fs::path(argv[3])/("smuta-"+device)/"campaign-qa/user-data/smuta/poses.txt",
                   (root/("route-"+device)).string());
        return 0;
    }
    int waves=0, empty=0;
    for (int d=1; d<=3; ++d) for (int level=1; level<=10; ++level) {
        auto w = World::load(argv[1],false,level,d);
        for (const auto &[name,file] : w.soundBank->waves) {
            ++waves;
            if (!file.smuta) ++empty;
            if (!file.smuta && file.bytes.compare(36,8,"data\0\0\0\0",8))
                throw std::runtime_error("Unexpected Smuta format " + name);
        }
    }
    std::cout<<waves<<" waves, "<<empty<<" empty on 30 maps\n";
    auto w = World::load(argv[1],false,1,1);
    auto &bank=*w.soundBank;
    // Send the opening voice through the actual SDL callback, without speakers.
    if (SDL_getenv("SDL_DISKAUDIODELAY"))
        throw std::runtime_error("Unset SDL_DISKAUDIODELAY before the disk test");
    SDL_setenv("SDL_AUDIODRIVER","disk",1);
    SDL_setenv("SDL_DISKAUDIOFILE",(root/"sdl.pcm").string().c_str(),1);
    {
        Audio audio;
        audio.pause(true);
        if (!audio.available() || std::string(SDL_GetCurrentAudioDriver())!="disk")
            throw std::runtime_error(std::string("Disk driver unavailable: ")+SDL_GetError());
        if (!audio.sound(bank,"s1_008.wav",-1,{SoundSource::Wake,218}))
            throw std::runtime_error("Opening voice did not start");
        audio.pause(false);
        auto start=SDL_GetTicks();
        while (!fs::exists(root/"sdl.pcm") || fs::file_size(root/"sdl.pcm")<44100*4*2) {
            if (SDL_GetTicks()-start>5000) throw std::runtime_error("Missing SDL recording");
            SDL_Delay(10);
        }
    }
    for (int test=0; test<6; ++test) {
        if (test>=4) w=World::load(argv[1],false,test==4?1:10,1);
        const auto &sounds=*w.soundBank;
        Gameplay g(w);
        View camera=spawnView(w);
        if (test>=4) {
            auto &exits=w.objects->exits;
            auto at=std::find(exits.begin(),exits.end(),true);
            if (at==exits.end()) throw std::runtime_error("Missing exit");
            int j=int(at-exits.begin());
            camera=View{float(j%w.width)+.5f,float(j/w.width)+.5f,w.cells[j].floor+w.eyeHeight,0};
        }
        SmutaMixer mixer;
        std::map<std::tuple<const WaveFile*,int,size_t>,int> ids;
        auto prefix=(root/std::to_string(test)).string();
        std::ofstream log(prefix+".txt"), pcm(prefix+".pcm",std::ios::binary);
        int played=0;
        auto request=[&](const SoundEvent &e) {
            auto f=sounds.find(e.name);
            if (!f || (!f->smuta && e.action!=SoundEvent::RestartExit)) throw std::runtime_error("Missing voice " + e.name);
            auto [it,added]=ids.emplace(std::make_tuple(f,e.source.role,e.source.id),int(ids.size()));
            if (added) std::ofstream(prefix+"-"+std::to_string(it->second)+".wav",std::ios::binary)<<f->bytes;
            int result=-1;
            if (e.action==SoundEvent::Stop) {
                if (e.source.role==SoundSource::Door) mixer.stopDoors(int(e.source.id));
                else mixer.stop(*f,e.source);
            } else {
                if (e.action==SoundEvent::RestartExit) mixer.reset();
                result=mixer.play(*f,e.source,e.action==SoundEvent::Continue ? int(e.source.id) : -1);
            }
            log<<played<<" "<<it->second<<" "<<int(e.action)<<" "<<result<<" "<<e.source.id<<" "<<e.name<<"\n";
        };
        int restarts=0;
        for (int t=-77; t<(test>=4?260:170); ++t) {
            if (!test) {
                InputFrame in{};
                in.keyboardMovement=true;
                if (t>=0 && t<11) in.right=1;
                if (t>=11 && t<44) in.forward=1;
                g.playFrame(w,camera,in,.055f,768,false);
                for (auto &e:g.soundEvents) request(e);
            } else if (test==1 && t>=0 && t<65) {
                request({"s2_005.wav",{SoundSource::Attack,218}});
            } else if (test==2) {
                if (t==0 || t==1 || t==2) request({"SENSOR1.WAV"});
                if (t==12) request({"VZATKEY"});
                if (t==14) request({"s1_008.wav",{SoundSource::Wake,218}});
                if (t==16) request({"DOOR.WAV",{SoundSource::Door,66},SoundEvent::Continue});
                if (t==41) request({"DOOR.WAV",{SoundSource::Door,66},SoundEvent::Stop});
            } else if (test>=4) {
                if (t==-6) request({"s2_005.wav",{SoundSource::Attack,218}});
                if (t==-5) request({"DOOR.WAV",{SoundSource::Door,66},SoundEvent::Continue});
                if (t>=0 && !g.exitReached) {
                    g.playFrame(w,camera,{},.055f,480,false);
                    for (auto &e:g.soundEvents) {
                        if (e.action==SoundEvent::RestartExit) ++restarts;
                        request(e);
                    }
                    if (g.exitReached) mixer.stopDoors();
                }
            } else if (test==3 && t==0) {
                for (size_t i=0;i<5;++i) request({"s2_005.wav",{SoundSource::Attack,i}});
            }
            const int end=(t+78)*44100*55/1000;
            while (played<end) {
                std::int16_t data[2048]{};
                int frames=std::min(end-played,1024);
                mixer.mix(data,frames);
                pcm.write(reinterpret_cast<char*>(data),frames*4);
                played+=frames;
            }
        }
        if (test>=4 && (!g.exitReached || restarts!=3))
            throw std::runtime_error("Exit did not restart on each contact");
        std::cout<<"Smuta mixer "<<test<<" sources "<<ids.size()<<" frames "<<played<<"\n";
    }
}
