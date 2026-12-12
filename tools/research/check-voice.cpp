#include "audio.hpp"
#include "objects.hpp"
#include <SDL.h>
#include <iostream>
#include <stdexcept>

using namespace smutard;

// Match trace-voice.py, where an already submitted waveOut block prevents
// synchronous mixing of the first short request during the slot tests.
static void prime(Audio &audio, const SoundBank &bank) {
    if (bank.raisingDead) return;
    if (!audio.sound(bank,"DOOR.WAV")) throw std::runtime_error("Missing priming sound");
    audio.stopEffect(bank,"DOOR.WAV");
}

static void sharedAttacks(const char *dir, bool rd) {
    Audio audio;
    audio.pause(true);
    int maps=0, pairs=0, silent=0, peak=0;
    for (int difficulty=1; difficulty<=(rd?1:3); ++difficulty)
        for (int level=1; level<=(rd?11:10); ++level) {
            auto world = World::load(dir,rd,level,difficulty);
            const auto &bank = *world.soundBank;
            prime(audio,bank);
            std::map<const WaveFile *,unsigned char> first;
            int tested=0;
            for (const auto &actor : world.objects->items) {
                if (actor.kind!=9) continue;
                auto file = bank.find(actor.attackSound);
                if (!file) continue;
                auto [it,inserted] = first.emplace(file,actor.symbol);
                if (inserted || it->second==actor.symbol) continue;
                SoundSource a{SoundSource::Attack,it->second}, b{SoundSource::Attack,actor.symbol};
                auto play = [&](SoundSource s) { return audio.sound(bank,actor.attackSound,-1,s); };
                if (file->bytes.compare(36,8,"data\0\0\0\0",8)==0) {
                    if (play(a) || play(b)) throw std::runtime_error("Empty WAV took a slot");
                    ++silent;
                    continue;
                }
                if (!play(a) || !play(b) || play(a) || play(b))
                    throw std::runtime_error("Shared attack collision: "+actor.attackSound);
                audio.stopEffect(bank,actor.attackSound,a);
                if (play(b) || !play(a)) throw std::runtime_error("Other attack interrupted");
                audio.stopEffect(bank,actor.attackSound,a);
                audio.stopEffect(bank,actor.attackSound,b);
                ++tested;
            }
            if (rd) {
                // All installed enemy voices requested before the next audio callback.
                std::vector<SoundEvent> voices;
                for (const auto &actor:world.objects->items) {
                    if (actor.kind!=9) continue;
                    auto *file=bank.find(actor.attackSound);
                    if (!file || file->bytes.compare(36,8,"data\0\0\0\0",8)==0) continue;
                    SoundSource source{SoundSource::Attack,actor.symbol};
                    if (!audio.sound(bank,actor.attackSound,-1,source))
                        throw std::runtime_error("Missing RD attack voice");
                    voices.push_back({actor.attackSound,source});
                }
                peak=std::max(peak,int(voices.size()));
                for (auto &v:voices)
                    if (audio.sound(bank,v.name,-1,v.source))
                        throw std::runtime_error("Evicted active voice on RD "+std::to_string(level)+
                            " after "+std::to_string(voices.size())+" requests");
                for (size_t j=0;j<voices.size();j+=2)
                    audio.stopEffect(bank,voices[j].name,voices[j].source);
                for (size_t j=0;j<voices.size();++j)
                    if (audio.sound(bank,voices[j].name,-1,voices[j].source)!=(j%2==0))
                        throw std::runtime_error("Stopped a different actor");
                for (auto &v:voices) audio.stopEffect(bank,v.name,v.source);
            }
            maps += tested>0;
            pairs += tested;
        }
    if (rd) {
        if (peak<=16) throw std::runtime_error("Insufficient saturation coverage");
        std::cout<<"RD peak simultaneous voices "<<peak<<"\n";
    }
    if (!pairs) throw std::runtime_error("No shared attacks found");
    std::cout << (rd?"RD":"Smuta") << " shared attack pairs " << pairs << " on " << maps << " maps, silent " << silent << " pairs\n";
}

static void lastSlot(const SoundBank &bank, bool late) {
    Audio audio;
    audio.pause(true);
    prime(audio,bank);
    const char *wav="SENSOR1.WAV";
    const SoundEvent door{wav,{SoundSource::Door,66},SoundEvent::Continue};
    const SoundEvent hit{wav,{SoundSource::Impact,1}};
    for (std::size_t i=0;i<3+std::size_t(late);++i)
        if (!audio.sound(bank,wav,-1,{SoundSource::Attack,i}))
            throw std::runtime_error("Unable to prime mixer");
    audio.dispatch(bank,door);
    if (late) audio.stopEffect(bank,wav,{SoundSource::Attack,3});
    audio.dispatch(bank,hit);
    audio.dispatch(bank,door);
    // Stopping the shot only frees a slot if it won the race.
    audio.dispatch(bank,{wav,hit.source,SoundEvent::Stop});
    if (audio.sound(bank,wav)!=late) throw std::runtime_error("Wrong fourth voice");
    audio.stopEffect(bank,wav);
    audio.dispatch(bank,door);
    if (audio.sound(bank,wav)) throw std::runtime_error("Door failed to claim released slot");
    audio.dispatch(bank,{wav,door.source,SoundEvent::Stop});
    if (!audio.sound(bank,wav)) throw std::runtime_error("Door stop missed its slot");
}

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
    {
        auto world = World::load(argv[1], false, 3, 1);
        const auto &bank = *world.soundBank;
        lastSlot(bank,false);
        lastSlot(bank,true);
        Audio audio;
        audio.pause(true);
        prime(audio,bank);
        const char *sample = "SENSOR1.WAV";
        if (!audio.sound(bank,sample) || !audio.sound(bank,sample,66) ||
            !audio.sound(bank,sample,67) || !audio.sound(bank,sample,68) ||
            audio.sound(bank,sample,69) || !audio.sound(bank,sample,66))
            throw std::runtime_error("Plate and three doors must fill four slots");
        audio.stopDoorSound(66);
        if (audio.sound(bank,sample) || !audio.sound(bank,sample,69))
            throw std::runtime_error("Door stop freed the plate or missed its own slot");
        audio.stopEffect(bank,sample);
        if (!audio.sound(bank,sample,70)) throw std::runtime_error("Plate stop missed its slot");
        audio.pause(false);
        SDL_Delay(100 + bank.find(sample)->smuta->mono.size()*1000/11025);
        audio.pause(true);
        if (audio.sound(bank,sample)) throw std::runtime_error("Door loop expired");
        audio.stopDoorLoops();
        if (!audio.sound(bank,sample)) throw std::runtime_error("Door loops survived menu");
        std::cout << "Smuta 3-1 plate, saturation, door loops and stop passed\n";
    }
    for (int rd = 0; rd < 2; ++rd) {
        sharedAttacks(argv[rd+1],rd!=0);
        auto world = World::load(argv[rd+1], rd != 0);
        const auto &bank = *world.soundBank;
        const char *name = rd ? "AMAM.WAV" : "s2_004.wav";
        Audio audio;
        audio.pause(true);
        const SoundSource wake{SoundSource::Wake, 33}, attack{SoundSource::Attack, 33};
        const SoundSource other{SoundSource::Attack, 34}, death{SoundSource::Death, 33};
        auto play = [&](SoundSource s) { return audio.sound(bank, name, -1, s); };
        if (!play(wake) || !play(attack) || !play(other) || play(wake) || play(attack) || !play(death))
            throw std::runtime_error("Identical WAVs lost independent enemy voices");
        audio.stopEffect(bank, name, attack);
        if (!play(attack) || play(wake) || play(other) || play(death))
            throw std::runtime_error("Wrong enemy voice stopped on death");
        for (auto s : {wake, attack, other, death}) audio.stopEffect(bank, name, s);
        if (!audio.sound(bank, name) || audio.sound(bank, name) ||
            !audio.sound(bank, "DOOR.WAV", 1) || !audio.sound(bank, "DOOR.WAV", 1) ||
            !audio.sound(bank, "DOOR.WAV", 2) || !audio.sound(bank, "DOOR.WAV") ||
            audio.sound(bank, "DOOR.WAV"))
            throw std::runtime_error("Unexpected sample admission");
        if (audio.sound(bank,"DOOR.WAV",3) != bool(rd))
            throw std::runtime_error("Wrong game-specific voice limit");
        audio.stopDoorSound(1);
        if (audio.sound(bank, name) || audio.sound(bank, "door.wav"))
            throw std::runtime_error("Unrelated sample stopped");
        audio.stopEffect(bank,"door.wav");
        if (!audio.sound(bank,"DOOR.WAV") || audio.sound(bank,name))
            throw std::runtime_error("Effect stop missed its sample or stopped another voice");
        audio.dispatch(bank, {"DOOR.WAV",{},SoundEvent::RestartExit});
        if (audio.sound(bank,"DOOR.WAV") || audio.sound(bank,name) == bool(rd))
            throw std::runtime_error("Wrong exit mixer reset scope");
        audio.pause(false);
        const auto duration = rd ? bank.find(name)->stereo44100->size() * 1000 / 88200
                                 : bank.find(name)->smuta->mono.size() * 1000 / 11025;
        const auto start = SDL_GetTicks();
        while (!audio.sound(bank, name)) {
            if (SDL_GetTicks() - start > 2 * duration + 1000)
                throw std::runtime_error("Sample never released");
            SDL_Delay(10);
        }
        std::cout << name << " replayed after " << SDL_GetTicks()-start << " ms\n";
    }
}
