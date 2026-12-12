// Exercise the audio boundary used by main.cpp on restart and menu entry.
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
namespace fs=std::filesystem;

// Compare a fall without a hit to the same fall with the hurt voice
// already playing. Keep the device paused during same-frame dispatch.
static std::string fallVoice(const char *dir,bool rd,bool hit) {
    auto w=World::load(dir,rd,2,1);
    Gameplay g(w);
    View view=spawnView(w);
    g.health=0;
    g.playFrame(w,view,{},.055f,480,false);
    const auto path=std::string("build/windows/voice-trace/")+(rd?"rd":"smuta")+
        (hit?"-fall-hit.pcm":"-fall-entry.pcm");
    SDL_setenv("SDL_DISKAUDIOFILE",path.c_str(),1);
    {
        Audio audio;
        if(!audio.available() || std::string(SDL_GetCurrentAudioDriver())!="disk")
            throw std::runtime_error("Expected SDL disk output");
        audio.pause(true);
        if(hit && !audio.sound(*w.soundBank,w.playerHurtSound))
            throw std::runtime_error("Missing hurt voice");
        int voices=0;
        for(const auto &event:g.soundEvents) {
            if(event.name!=w.playerHurtSound) continue;
            if(event.action!=SoundEvent::Play) throw std::runtime_error("Early fall voice stop");
            audio.dispatch(*w.soundBank,event);
            ++voices;
        }
        if(voices!=1) throw std::runtime_error("Wrong fall voice count");
        const auto start=fs::file_size(path);
        audio.pause(false);
        const auto time=SDL_GetTicks();
        while(fs::file_size(path)<start+16*4096) {
            if(SDL_GetTicks()-time>3000) throw std::runtime_error("Stalled fall audio");
            SDL_Delay(1);
        }
    }
    std::ifstream in(path,std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(in)),{});
    const auto first=bytes.find_first_not_of(char(0));
    if(first==std::string::npos || first+8192>bytes.size())
        throw std::runtime_error("Silent fall voice");
    return bytes.substr(first/4*4,8192);
}

static void check(const char *dir,bool rd,int level) {
    auto w=World::load(dir,rd,1,1);
    const auto path=std::string("build/windows/voice-trace/")+(rd?"rd":"smuta")+"-reset-"+std::to_string(level)+".pcm";
    SDL_setenv("SDL_DISKAUDIOFILE",path.c_str(),1);
    auto cursor=[&] { return int(fs::file_size(path)/4); };
    auto wait=[&](int end) {
        Uint32 start=SDL_GetTicks();
        while(cursor()<end) {
            if(SDL_GetTicks()-start>3000) throw std::runtime_error("Disk audio stalled");
            SDL_Delay(1);
        }
    };
    int first,cut,quiet,replay;
    {
        Audio audio;
        if(!audio.available() || std::string(SDL_GetCurrentAudioDriver())!="disk")
            throw std::runtime_error("Expected SDL disk output");
        audio.setMusicEnabled(false);
        auto attack=[&] {
            audio.pause(true);
            if(!audio.sound(*w.soundBank,rd?"AMAM.WAV":"s2_005.wav",-1,
                            {SoundSource::Attack,rd?63u:218u}))
                throw std::runtime_error("Missing first enemy voice");
            int pos=cursor();
            audio.pause(false);
            return pos;
        };
        first=attack();
        wait(first+4096);
        audio.pause(true);
        cut=cursor();
        audio.setEffectsPaused(true);
        audio.music(dir,rd,level);
        audio.pause(false);
        quiet=cursor();
        wait(quiet+8192);
        replay=attack();
        wait(replay+(cut-first)+8192);
    }
    std::ifstream in(path,std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(in)),{});
    auto audible=[&](int from,int to) {
        return data.substr(from*4,(to-from)*4).find_first_not_of(char(0))!=std::string::npos;
    };
    if(int(data.size()/4)<replay+cut-first+8192 || !audible(first,cut) ||
       audible(quiet,replay) || !audible(replay+cut-first,replay+cut-first+8192) ||
       data.compare(first*4,(cut-first)*4,data,replay*4,(cut-first)*4))
        throw std::runtime_error("Voice leaked, did not restart, or was too short for test");
    std::cout<<path<<" matched "<<cut-first<<" silent "<<replay-quiet<<" frames\n";
}
// Compare the resumed waveform with one uninterrupted run of the same door.
static std::string recordDoor(const World &w,const DoorSound &event,int gapBlocks,bool closing) {
    const auto &bank=*w.soundBank;
    const auto path=std::string("build/windows/voice-trace/")+(bank.raisingDead?"rd":"smuta")+
        (closing?"-close-":"-open-")+std::to_string(gapBlocks)+".pcm";
    SDL_setenv("SDL_DISKAUDIOFILE",path.c_str(),1);
    auto cursor=[&] { return int(fs::file_size(path)/4096); };
    auto wait=[&](int end) {
        Uint32 start=SDL_GetTicks();
        while(cursor()<end) {
            if(SDL_GetTicks()-start>3000) throw std::runtime_error("Disk audio stalled");
            SDL_Delay(1);
        }
    };
    int begin,cut,resume;
    {
        Audio audio;
        if(!audio.available() || std::string(SDL_GetCurrentAudioDriver())!="disk")
            throw std::runtime_error("Expected SDL disk output");
        audio.pause(true);
        SoundEvent movement{event.name,{SoundSource::Door,std::size_t(event.symbol)},SoundEvent::Continue};
        audio.dispatch(bank,movement);
        begin=cursor();
        audio.pause(false);
        wait(begin+5);
        audio.pause(true);
        cut=resume=cursor();
        if(gapBlocks) {
            audio.setEffectsPaused(true);
            audio.pause(false);
            wait(cut+gapBlocks);
            audio.pause(true);
            resume=cursor();
            audio.setEffectsPaused(false);
            audio.dispatch(bank,movement);
        }
        audio.pause(false);
        wait(resume+27-(cut-begin));
    }
    std::ifstream in(path,std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(in)),{});
    // The disk driver can finish writing an initial silent block after pause().
    begin=int(data.find_first_not_of(char(0))/4096);
    if(begin<0 || begin>3 || cut-begin>=23 || data.substr(cut*4096,(resume-cut)*4096).find_first_not_of(char(0))!=std::string::npos)
        throw std::runtime_error("Door audible in pause or device stalled");
    data.erase(cut*4096,(resume-cut)*4096);
    auto result=data.substr(begin*4096,24*4096);
    if(result.size()!=24*4096 || result.substr(0,5*4096).find_first_not_of(char(0))==std::string::npos ||
       result.find_first_not_of(char(0),(cut-begin)*4096)==std::string::npos)
        throw std::runtime_error("Missing door before or after pause");
    return result;
}

static void checkDoorPause(const char *dir,bool rd) {
    auto w=World::load(dir,rd,rd?3:1,1);
    auto &doors=w.doors;
    for(const auto &d:doors.panels) {
        if(d.type!=7 || d.mode!=1 || d.sound.empty()) continue;
        doors.useAt(d.x,d.y,d.mask);
        auto &state=doors.states[d.symbol];
        for(bool closing:{false,true}) {
            bool tested=false;
            for(int t=0;t<1000 && !tested;++t) {
                doors.update(.055f,-1,-1);
                for(const auto &e:doors.takeSounds()) {
                    if(e.symbol!=d.symbol || e.action!=DoorSound::Continue ||
                       state.phase!=(closing?DoorState::Closing:DoorState::Opening)) continue;
                    const int frame=state.frame;
                    auto control=recordDoor(w,e,0,closing);
                    if(recordDoor(w,e,12,closing)!=control || state.frame!=frame)
                        throw std::runtime_error("Door changed during pause or restarted its waveform");
                    std::cout<<"rd "<<rd<<" door "<<d.symbol<<" closing "<<closing<<" frame "<<frame
                             <<" 24576 matched frames, 12288+ silent\n";
                    tested=true;
                }
            }
            if(!tested) throw std::runtime_error("Missing door movement");
        }
        return;
    }
    throw std::runtime_error("Missing timed door");
}

static std::string menuMusic(const char *dir,bool frozen) {
    auto w=World::load(dir,false,1,1);
    const auto path=std::string("build/windows/voice-trace/music-")+(frozen?"paused":"control")+".pcm";
    SDL_setenv("SDL_DISKAUDIOFILE",path.c_str(),1);
    std::uintmax_t start;
    {
        Audio audio;
        if(!audio.available() || std::string(SDL_GetCurrentAudioDriver())!="disk")
            throw std::runtime_error("Expected SDL disk output");
        audio.pause(true);
        if(!audio.music(dir,false,1)) throw std::runtime_error("Need Smuta level music");
        if(frozen) {
            if(!audio.sound(*w.soundBank,"s2_005.wav")) throw std::runtime_error("Missing voice");
            audio.setEffectsPaused(true);
        }
        start=fs::file_size(path);
        audio.pause(false);
        Uint32 time=SDL_GetTicks();
        while(fs::file_size(path)<start+67*4096) {
            if(SDL_GetTicks()-time>5000) throw std::runtime_error("Disk audio stalled");
            SDL_Delay(1);
        }
    }
    std::ifstream in(path,std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(in)),{});
    auto first=data.find_first_not_of(char(0));
    if(first>3*4096) throw std::runtime_error("Missing music onset");
    auto song=data.substr(first/4096*4096,64*4096);
    if(song.find_first_not_of(char(0))==std::string::npos) throw std::runtime_error("Silent music");
    return song;
}

int main(int argc,char **argv) {
    if(argc!=3 || SDL_getenv("SDL_DISKAUDIODELAY")) return 2;
    SDL_setenv("SDL_AUDIODRIVER","disk",1);
    fs::create_directories("build/windows/voice-trace");
    for(bool rd:{false,true}) {
        if(fallVoice(argv[1+rd],rd,false)!=fallVoice(argv[1+rd],rd,true))
            throw std::runtime_error("Duplicate fall voice");
        std::cout<<(rd?"RD":"Smuta")<<" fall voice matched 2048 frames\n";
    }
    if(menuMusic(argv[1],true)!=menuMusic(argv[1],false))
        throw std::runtime_error("Pausing effects affected music");
    std::cout<<"Smuta music matched 65536 frames during pause\n";
    for(bool rd:{false,true}) checkDoorPause(argv[1+rd],rd);
    for(bool rd:{false,true}) for(int level:{0,1}) check(argv[1+rd],rd,level);
}
