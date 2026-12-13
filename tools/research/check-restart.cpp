// Exercise main.cpp through pause, restart, return to menu and disk continue.
// All paths are under the disposable data root prepared by run-restart.ps1.
#include "../../src/automap.hpp"
#include "../../src/audio.hpp"
#include "../../src/checkpoint.hpp"
#include "../../src/input.hpp"
#include "../../src/scene.hpp"
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
int visits, route, cursor, failures;
Uint32 windowId;
bool done, frozen;
int pauses, resumes;
std::vector<int> events;
std::vector<int> baseline, firstHit;
std::filesystem::path checkpointFile;
enum { focus=1000, mouseDown, mouseUp };
int pollRestart(SDL_Event *e) {
    *e={};
    if (done) { e->type=SDL_QUIT; return 1; }
    if (cursor>=int(events.size())) {
        if (++cursor > int(events.size())+30) throw std::runtime_error("Restart did not consume input on path "+std::to_string(route));
        return 0;
    }
    int code=events[cursor++];
    if (!code) return 0;
    if (code==focus) {
        e->type=SDL_WINDOWEVENT;
        e->window.windowID=windowId;
        e->window.event=SDL_WINDOWEVENT_FOCUS_GAINED;
    } else if (code==mouseDown || code==mouseUp) {
        e->type=code==mouseDown?SDL_MOUSEBUTTONDOWN:SDL_MOUSEBUTTONUP;
        e->button.windowID=windowId;
        e->button.button=SDL_BUTTON_LEFT;
    } else {
        e->type=code>0?SDL_KEYDOWN:SDL_KEYUP;
        e->key.windowID=windowId;
        e->key.keysym.scancode=SDL_Scancode(std::abs(code));
        e->key.keysym.sym=SDL_GetKeyFromScancode(e->key.keysym.scancode);
    }
    return 1;
}
auto restartBackend(SDL_Window *w,int width,int height) {
    windowId=SDL_GetWindowID(w);
    return software(w,width,height);
}
}
namespace smutard {
struct RestartAudio : Audio {
    void setEffectsPaused(bool on) {
        if (frozen==on) throw std::runtime_error("Repeated pause transition");
        frozen=on;
        if (on) ++pauses; else ++resumes;
        Audio::setEffectsPaused(on);
    }
    bool music(const std::filesystem::path &dir,bool rd,int level) {
        frozen=false;
        return Audio::music(dir,rd,level);
    }
};
struct RestartGame : Gameplay {
    using Gameplay::Gameplay;
    int introTicks = 0;
    bool playFrame(World &w,View &v,InputFrame in,float,int,bool) {
        // Disk Continue now starts with the five automatic steps. The
        // artificial plate below requires an untouched spawn for its setup.
        if ((route == 2 || route == 4 || route == 8) && introTicks++ < 5) {
            if (in.fire || in.use || in.forward) throw std::runtime_error("Input during attempt setup");
            return false;
        }
        if (frozen) throw std::runtime_error("Game running with effects paused");
        const auto &set=*w.objects;
        const bool rd=set.raisingDead;
        if (route>=5) {
            // The first two hits use the unmodified map and enemy definitions.
            const int contact=rd?46:82, second=rd?55:99, damage=rd?6:10;
            const bool resumed=route==5 && visits;
            if (++visits>2) throw std::runtime_error("Combat menu loop");
            if (!resumed && (v.x!=w.spawnX || v.y!=w.spawnY || health!=100 || damageFlash() ||
                             kills || keys || !shots.empty() || !impacts.empty() || !soundEvents.empty()))
                throw std::runtime_error("Checkpoint kept transient combat state");
            if (resumed && (health!=100-damage || !damageFlash()))
                throw std::runtime_error("Pause lost damage");
            int actor=0;
            while (actors.at(actor).kind!=9 || actors.at(actor).symbol!=(rd?63:218)) ++actor;
            for (int t=resumed?contact+1:-77;t<=(resumed?second:contact);++t) {
                InputFrame cmd{};
                cmd.right=t>=0 && t<(rd?8:11);
                cmd.forward=t>=(rd?8:11) && t<(rd?32:44);
                cmd.keyboardMovement=t>=0;
                cmd.aimHalfDegrees=0;
                Gameplay::playFrame(w,v,cmd,.055f,rd?480:768,false);
                const int hits=(t>=contact)+(t>=second);
                if (health!=100-hits*damage || ((t==contact || t==second) && !damageFlash()))
                    throw std::runtime_error("Unexpected combat state at "+std::to_string(t)+" hp "+std::to_string(health));
            }
            auto cp=readCheckpoint(checkpointFile,rd?11:10);
            if (!cp || cp->level!=1 || cp->health!=100 || cp->lives!=5)
                throw std::runtime_error("Combat overwrote level checkpoint");
            if (!resumed) {
                std::vector<int> state{health,enemyHealth[actor],spriteFrame[actor],int(shots.size()),
                    int(impacts.size()),int(v.x*512),int(v.y*512),int(actors[actor].x*512),
                    int(actors[actor].y*512),int(soundEvents.size()),int(cellPoses.size())};
                if (route==5) firstHit=state;
                else if (firstHit!=state) throw std::runtime_error("First contact changed on restart");
            }
            done=visits==2 || route==8;
            return false;
        }
        const bool pressed=!visits && route!=2 && route!=4;
        if (pressed && (!in.forward || !in.fire || !in.use))
            throw std::runtime_error("Missing input before pause");
        if (!pressed && (in.forward || in.fire || in.use || in.keyboardMovement || in.yawDelta || in.horizon)) {
            std::cerr<<rd<<" route "<<route<<" retained input "<<in.forward<<" "<<in.fire<<" "<<in.use<<"\n";
            ++failures;
        }
        if (++visits>2) throw std::runtime_error("Restart did not finish");
        if (route==4 && (!owned[1] || ammo[1]!=17 || capacity[1]!=500 || maxHealth!=125))
            throw std::runtime_error("Disk inventory lost");
        if (health!=(route==4 && !rd?73:100) || lives!=(route==4?3:5) || keys || kills || weapon || !shots.empty() || !impacts.empty() ||
            !soundEvents.empty() || actors.size()!=set.items.size() || v.x!=w.spawnX || v.y!=w.spawnY)
            throw std::runtime_error("State leaked through checkpoint");
        const int symbol=rd?76:232;
        int n=-1;
        for(int i=0;i<int(actors.size());++i)
            if(actors[i].kind==9 && actors[i].symbol==symbol) n=i;
        if(n<0 || active[n]) throw std::runtime_error("Expected hidden actor");
        std::vector<int> plates;
        for(int i=0;i<int(w.cells.size());++i) {
            const auto &c=w.cells[i];
            if(c.terrainType!=13 || c.value<0 || set.encounterGroups[c.symbol].find(char(symbol))==std::string::npos) continue;
            if(plates.empty() || w.cells[plates.front()].symbol!=c.symbol) plates.push_back(i);
            if(plates.size()==2) break;
        }
        if(plates.size()!=2) throw std::runtime_error("Missing two plates");
        std::vector<int> trace;
        for (int tick=0;tick<24;++tick) {
            const int cell=plates[tick>=2];
            View eye{cell%64+.5f,cell/64+.5f,w.cells[cell].floor+w.eyeHeight,0};
            if (tick==1 || tick==3) {
                const auto &a=actors[n];
                if (!active[n] || !enemyHealth[n]) throw std::runtime_error("Failed to summon");
                auto &hit=w.objects->projectiles[2];
                hit.damage=enemyHealth[n];
                hit.singleStep=false;
                hit.step=12.f/w.cellSide;
                shots.push_back({a.x,a.y,a.baseZ+.01f,0,0,0,2});
            }
            update(w,eye,{},tick?.055f:0);
            // The first RD plate also holds an apple. The checkpoint
            // with a higher capacity makes this pickup eligible at 100 HP.
            int pickup=0;
            if(rd && route==4 && !tick) {
                for (const auto &event:soundEvents)
                    if (event.name=="SEKRET2.WAV") ++pickup;
                if (pickup!=1 || health!=110) throw std::runtime_error("Missed apple on plate");
            }
            int deaths=0;
            for(const auto &event:soundEvents)
                if (event.source.id==symbol && event.source.role==SoundSource::Death) ++deaths;
            if (deaths!=int(tick==1 || tick==3)) throw std::runtime_error("Wrong death count "+std::to_string(tick));
            trace.insert(trace.end(),{int(active[n]),enemyHealth[n],spriteFrame[n],kills,int(actors.size()),
                          int(shots.size()),int(impacts.size()),int(soundEvents.size())-pickup,deaths});
        }
        if (baseline.empty()) baseline=trace;
        if (baseline!=trace) {
            const auto offset=std::mismatch(trace.begin(),trace.end(),baseline.begin()).first-trace.begin();
            std::cerr<<rd<<" route "<<route<<" visit "<<visits<<" tick "<<offset/9<<" field "<<offset%9
                     <<" expected "<<baseline[offset]<<" got "<<trace[offset]<<"\n";
            throw std::runtime_error("Plate replay changed after load");
        }
        if (!pressed) done=true;
        health=37;
        keys=2;
        lives=route==3 && pressed?0:2;
        return false;
    }
};
}
#define Audio RestartAudio
#define Gameplay RestartGame
#define SDL_PollEvent(e) (mode == Mode::AttemptStart ? 0 : pollRestart(e))
#define software restartBackend
#define main restartEntry
#include "../../src/main.cpp"
#undef main
#undef software
#undef SDL_PollEvent
#undef Gameplay
#undef Audio

int main(int argc,char **argv) {
    if (argc!=2 || std::filesystem::path(argv[1]).filename()!="restart-qa" ||
        std::filesystem::exists(std::filesystem::path(argv[1])/"user-data")) return 2;
    SDL_setenv("SDL_VIDEODRIVER","dummy",1);
    SDL_setenv("SDL_AUDIODRIVER","dummy",1);
    try {
        for (bool rd:{false,true}) {
            baseline.clear();
            for(route=0;route<9;++route) {
                visits=cursor=pauses=resumes=0;
                frozen=false;
                done=false;
                const int enter=SDL_SCANCODE_RETURN, down=SDL_SCANCODE_DOWN;
                events={focus,SDL_SCANCODE_W,SDL_SCANCODE_E,mouseDown,0,SDL_SCANCODE_ESCAPE,
                        -SDL_SCANCODE_W,-SDL_SCANCODE_E,mouseUp,down};
                if(route==0) events.push_back(enter);
                if(route==1) events.insert(events.end(),{down,down,enter,down,down,enter});
                if(route==3) events={focus,SDL_SCANCODE_W,SDL_SCANCODE_E,mouseDown,0,
                                    -SDL_SCANCODE_W,-SDL_SCANCODE_E,mouseUp,enter,0,enter}; // Statistics, then Continue.
                if(route>=5) {
                    events={focus,0,SDL_SCANCODE_ESCAPE,0};
                    if(route==5) {
                        // Enter settings and sound while frozen, return through both menus.
                        const int esc=SDL_SCANCODE_ESCAPE;
                        events.insert(events.end(),{down,down,enter,0,down,enter,0,esc,0,esc,0,esc});
                    }
                    if(route==6) events.insert(events.end(),{down,enter});
                    if(route==7) events.insert(events.end(),{down,down,down,enter,down,down,enter});
                }
                const bool disk=route==2 || route==4 || route==8;
                if(disk) events={focus,down,down,enter,0,enter};
                Options o;
                o.game=rd?"rd":"smuta";
                o.data=std::filesystem::absolute(argv[1]);
                checkpointFile=o.data/"user-data"/o.game/"checkpoint.txt";
                o.level=(disk || route>=5)?1:rd?11:3;
                o.direct=!disk;
                if(route==4) {
                    const auto w=smutard::World::load(o.data/o.game,rd,rd?11:3,1);
                    smutard::Gameplay start(w);
                    start.health=73;
                    start.maxHealth=125;
                    start.lives=3;
                    start.owned[1]=true;
                    start.ammo[1]=17;
                    start.capacity[1]=500;
                    saveCheckpoint(o.data/"user-data"/o.game/"checkpoint.txt",rd?11:3,1,start);
                }
                o.choseRenderer=true;
                o.renderer="software";
                if (run(o) || !done || visits!=(disk?1:2)) throw std::runtime_error("Menu route failed");
                if (pauses!=int(route==0 || route==1 || (route>=5 && route<=7)) ||
                    resumes!=int(route==5)) throw std::runtime_error("Audio menu transition failed");
                auto cp=readCheckpoint(o.data/"user-data"/o.game/"checkpoint.txt",rd?11:10);
                if (!cp || cp->level!=(route>=5?1:rd?11:3) || cp->health!=(route==4 && !rd?73:100) || cp->lives!=(route==4?3:5))
                    throw std::runtime_error("Invalid disk checkpoint");
            }
        }
        std::cout<<"18 menu paths, 384 plate ticks, 12 first hits and 2 resumed hits, retained input "<<failures<<"\n";
        return failures!=0;
    } catch (const std::exception &e) { std::cerr<<e.what()<<"\n"; return 1; }
}