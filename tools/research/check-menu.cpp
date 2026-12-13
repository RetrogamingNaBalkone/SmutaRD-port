// Run the game's actual menu, video replacement, input binding and save paths.
// Hide test windows and supply events. Only --voices uses the real SDL clock.
#include "../../src/checkpoint.hpp"
#include "../../src/preferences.hpp"
#include "../../src/render.hpp"
#include "../../src/frontend.hpp"
#include "../../src/gameplay.hpp"
#include "../../src/world.hpp"
#include <fstream>
#include <cmath>
#include <stdexcept>
#include <iostream>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#include "video-stress.hpp"
#endif

namespace {
using P = smutard::Page;
struct Step { P page; int row; char key; };
std::vector<Step> steps;
size_t cursor = 0;
bool nextFrame = false;
int fullscreenCalls = 0;
static int countFullscreen(SDL_Window *, Uint32) {
    ++fullscreenCalls;
    return 0;
}
int transitions = 0;

bool mapTest=false;
bool lookTest=false, voiceTest=false;
bool saveTest=false,saveRussian=false;
std::filesystem::path pcmPath;
std::string expectedVoice;
bool checkResume=false;
Uint32 attemptTime=0;
std::uintmax_t attemptOffset=0, resumeOffset=0;
// Level 1 snapshots at the fifth and eighth ticks in check-first-fight.
void checkSpawnActors(const smutard::Gameplay &game,bool rd,bool confirmed) {
    auto check=[&](int symbol,int x,int y,int yaw) {
        for (const auto &a:game.actors) {
            if (a.kind!=9 || a.symbol!=symbol) continue;
            if (std::lround(512*a.x)==x && std::lround(512*a.y)==y && a.yawDegrees==yaw) return;
            break;
        }
        throw std::runtime_error("Wrong attempt pose for actor "+std::to_string(symbol));
    };
    if (rd) {
        check(62,4864,31488,180);
        check(63,4864,29440,0);
    } else if (confirmed) check(218,15233,25880,270);
    else check(218,15101,25862,347);
}
void verifyVoice(bool rd) {
    std::ifstream in(pcmPath,std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(in)),{});
    if (data.size()<4*44100 || data.size()%4) throw std::runtime_error("Incomplete disk audio");
    const auto trim=[](const std::string &bytes) {
        auto first=bytes.find_first_not_of(char(0));
        return first==std::string::npos ? std::string{} :
            bytes.substr(first,bytes.find_last_not_of(char(0))-first+1);
    };
    if (rd!=expectedVoice.empty() || (!rd && trim(expectedVoice).empty()) || trim(data)!=trim(expectedVoice))
        throw std::runtime_error("Unexpected voice, interrupted sample or repeated playback");
    std::cout<<(rd?"RD":"Smuta")<<" attempt: "<<data.size()/4
             <<" stereo frames, expected voice "<<expectedVoice.size()/4<<" frames\n";
}
int sign,doorSymbol,initialPitch,initialHeight,fallHorizon;
bool falling;
float lookTime;
void checkLook(SDL_Window *window,smutard::Input &input,View &view,smutard::World &world,
               smutard::Gameplay &game,int height,bool rd) {
    if (!cursor) {
        initialHeight=height;
        SDL_Event focus{};
        focus.type=SDL_WINDOWEVENT;
        focus.window.windowID=SDL_GetWindowID(window);
        focus.window.event=SDL_WINDOWEVENT_FOCUS_GAINED;
        input.handle(focus);
        SDL_Event key{};
        key.type=SDL_KEYDOWN;
        key.key.windowID=focus.window.windowID;
        key.key.keysym.scancode=sign>0 ? input.bindings.lookUp : input.bindings.lookDown;
        input.handle(key);
        auto cmd=input.sample(lookTime,height);
        key.type=SDL_KEYUP;
        input.handle(key);
        view.setHorizon(cmd.horizon,height,cmd.aimHalfDegrees);
        initialPitch=view.pitchHalfDegrees;
        if (initialPitch*sign<=0) throw std::runtime_error("Missing initial look");
        if(falling) {
            game.health=0;
            game.updateDeath(world,view,false,.055f,height);
            initialPitch=view.pitchHalfDegrees;
            fallHorizon=view.horizon;
            if(!game.awaitingUse()) throw std::runtime_error("Expected fall");
            return;
        }
        doorSymbol=rd?41:73;
        for(const auto &d:world.doors.panels) if(d.type==7 && d.symbol==doorSymbol) {
            view.tickStart.reset();
            view.x=d.x-.5f;
            view.y=d.y+.5f;
            view.yaw=0;
            game.keys=d.mask;
            if(world.doors.facingCell(view.x,view.y,view.yaw)==std::make_pair(d.x,d.y)) return;
        }
        throw std::runtime_error("No test door");
    }
    if (height!=(initialHeight==240?960:initialHeight==960?240:720))
        throw std::runtime_error("Video change did not apply");
    if (falling) {
        const int expected=std::lround(double(fallHorizon)*height/initialHeight);
        if(!game.awaitingUse() || view.horizon!=expected || view.pitchHalfDegrees!=initialPitch)
            throw std::runtime_error("Fall changed during video switch");
        game.updateDeath(world,view,false,0,height);
        if(view.horizon!=expected) throw std::runtime_error("Fall rescaled twice");
        return;
    }
    const int expected=sign*std::min(height/3,int(std::round(height*.65*double(lookTime))));
    if(world.doors.states[doorSymbol].phase!=smutard::DoorState::Closed)
        throw std::runtime_error("Changing video opened the door");
    if(view.horizon!=expected || view.pitchHalfDegrees!=initialPitch || view.yaw!=0)
        throw std::runtime_error("Look mismatch "+std::to_string(height)+" "+std::to_string(view.horizon)+
                                 " expected "+std::to_string(expected));
    // A real look change must still request the door.
    smutard::InputFrame cmd;
    cmd.horizon=view.horizon-sign;
    game.playFrame(world,view,cmd,0,height,false);
    if(world.doors.states[doorSymbol].phase!=smutard::DoorState::Opening)
        throw std::runtime_error("Look no longer opens the door");
}

bool pointerTest = false;
size_t hardwareStart = 0;
std::filesystem::path captureRoot;

void exercisePointer(bool rd) {
    const int page = rd ? 10 : 8;
    steps.insert(steps.end(),{{P::Menu,0,'u'},{P::Menu,4,'u'},{P::Menu,3,'a'}});
    for (int pass=0; pass<2; ++pass) {
        if (pass) hardwareStart=steps.size();
        if (pass) steps.insert(steps.end(),{{P::Settings,2,'u'},{P::Settings,1,'u'},{P::Settings,0,'a'},
                                            {P::Graphics,0,'a'},{P::Graphics,0,'b'}});
        steps.insert(steps.end(),{
            {P::Settings,0,'d'},{P::Settings,1,'d'},{P::Settings,2,'a'},{P::Controls,0,'a'},
            {P::Keys,0,'h'},{P::Keys,page-1,'j'},{P::Keys,0,'>'},{P::Keys,page,'<'},{P::Keys,0,'+'},{P::Keys,3,'-'},
        });
        // Both renderers must include both edge pixels in the first row.
        steps.insert(steps.end(),{
            {P::Keys,0,'t'},{P::Keys,0,'x'},{P::Keys,0,'e'},{P::Keys,0,'x'},
            {P::Keys,0,'n'},{P::Keys,1,'x'},{P::Keys,1,'^'}});
        // Verify every binding at its screen position as the list scrolls.
        const int last = int(smutard::actions.size());
        for (int i=0; i<last; ++i) {
            steps.push_back({P::Keys,i,'c'});
            steps.push_back({P::Keys,i,'x'});
            steps.push_back({P::Keys,i,'w'});
        }
        steps.insert(steps.end(),{
            {P::Keys,last,'!'},{P::Keys,last,'k'},{P::Keys,last-1,'x'},{P::Keys,last-1,'z'},
            {P::Controls,0,'b'}});
    }
    steps.push_back({P::Settings,2,'q'});
}

bool pointerEvent(SDL_Event &event, const Step &step, bool rd) {
    if (step.key=='h' || step.key=='j') {
        event.type=SDL_MOUSEMOTION;
        event.motion.x=96;
        event.motion.y=step.key=='h' ? (rd ? 215 : 212) : (rd ? 82 : 87);
        return true;
    }
    if (step.key=='^' || step.key=='w' || step.key=='+' || step.key=='-' || step.key=='!') {
        event.type=SDL_MOUSEWHEEL;
        event.wheel.y=step.key=='^' ? 1 : step.key=='!' ? -30 : step.key=='w' ? -1 : -3;
        event.wheel.direction=step.key=='-' ? SDL_MOUSEWHEEL_FLIPPED : SDL_MOUSEWHEEL_NORMAL;
        return true;
    }
    if (step.key=='x') {
        event.type=SDL_MOUSEBUTTONDOWN;
        event.button.button=SDL_BUTTON_RIGHT;
        return true;
    }
    if (std::string("<>kzcten").find(step.key)==std::string::npos) return false;
    event.type=SDL_MOUSEBUTTONDOWN;
    event.button.button=SDL_BUTTON_LEFT;
    event.button.x=step.key=='<' || step.key=='>' ? 304 : 96;
    if (step.key=='c') {
        const int rows=rd ? 10 : 8;
        const int visible=step.row-std::clamp(step.row-rows/2,0,int(smutard::actions.size())+1-rows);
        event.button.y=rd ? 89+visible*14 : (79+visible*14)*6/5;
    }
    if (step.key=='t') event.button.y=rd ? 82 : 87;
    if (step.key=='e') event.button.y=rd ? 95 : 103;
    if (step.key=='n') event.button.y=rd ? 96 : 104;
    if (step.key=='<') event.button.y=rd ? 70 : 72;
    if (step.key=='>') event.button.y=rd ? 219 : 217;
    if (step.key=='k') event.button.y=rd ? 201 : 195;
    if (step.key=='z') event.button.y=rd ? 215 : 212;
    return true;
}

// Start the first encounter without waiting for keyboard auto-repeat.
// Movement may already be held when the player dismisses the attempt.
bool encounterTest=false, encounterAudio=false, descentTest=false;
Uint64 audioStart=0;
int order=0, waitFrames=0, playTick=-1, attackCount=0;
int encounterEvent(SDL_Event &event,P page,bool rd,SDL_Window *window,
                   const smutard::InputBindings &keys,const View &view,
                   const smutard::Gameplay &game) {
    auto key=[&](SDL_Scancode code,bool down) {
        SDL_Event e{};
        e.type=down?SDL_KEYDOWN:SDL_KEYUP;
        e.key.windowID=SDL_GetWindowID(window);
        e.key.keysym.scancode=code;
        e.key.keysym.sym=SDL_GetKeyFromScancode(code);
        return e;
    };
    static std::vector<SDL_Event> pending;
    if (pending.empty()) {
        if (page==P::AttemptStart) return 0;
        if (page==P::Attempt) {
            checkSpawnActors(game,rd,false);
            if (order==1 && keys.right!=SDL_SCANCODE_J) throw std::runtime_error("Missing remap");
            if (++waitFrames==1) {
                SDL_Event focus{};
                focus.type=SDL_WINDOWEVENT;
                focus.window.windowID=SDL_GetWindowID(window);
                focus.window.event=SDL_WINDOWEVENT_FOCUS_GAINED;
                pending.push_back(focus);
                if (order==0) pending.push_back(key(keys.right,true));
                if (order==2) pending.push_back(key(keys.back,true));
            } else if (waitFrames==3) {
                if (order==1) pending.push_back(key(keys.right,true));
                if (order==2) pending.push_back(key(keys.back,false));
                pending.push_back(key(SDL_SCANCODE_RETURN,true));
                if (order==2) pending.push_back(key(keys.right,true));
            } else if (waitFrames>3) throw std::runtime_error("Attempt failed to close");
        } else {
            const int tick=playTick++;
            if (tick==-1) {
                checkSpawnActors(game,rd,true);
                if (view.x!=(rd?2.5f:31.5f) || view.y!=59.5f+rd)
                    throw std::runtime_error("Movement leaked into startup");
            }
            if (tick==0 && (rd?view.y:view.x)!=(rd?60.5f:31.5f)-18.f/512)
                throw std::runtime_error("Lost first movement at confirmation, order "+std::to_string(order));
            // check-first-fight with 8 idle ticks, side 11/8 and forward 33/24.
            for (const auto &sound:game.soundEvents) {
                if (sound.source.role!=smutard::SoundSource::Attack) continue;
                if (rd ? (sound.name!="AMAM.WAV" || tick!=35+10*attackCount ||
                          sound.source.id!=size_t(63-attackCount))
                       : (sound.name!="s2_005.wav" || tick!=44 || sound.source.id!=218))
                    throw std::runtime_error("Unexpected attack at tick "+std::to_string(tick));
                ++attackCount;
            }
            const int hits=rd?(tick>=46)+(tick>=55)+(tick>=65)+(tick>=75):
                              (tick>=58)+(tick>=75)+(tick>=92);
            if (game.health!=100-hits*(rd?6:10))
                throw std::runtime_error("Unexpected health at tick "+std::to_string(tick));
            if (playTick==(rd?8:11)) {
                pending.push_back(key(keys.right,false));
                pending.push_back(key(keys.forward,true));
            }
            if (playTick==(rd?32:44)) pending.push_back(key(keys.forward,false));
            if (tick==(rd?75:92)) {
                if (encounterAudio) {
                    if (!SDL_GetCurrentAudioDriver() || std::string(SDL_GetCurrentAudioDriver())!="disk")
                        throw std::runtime_error("Expected SDL disk output");
                    // Drain the last hit without running more game ticks.
                    SDL_Delay(1300);
                }
                if (attackCount!=(rd?2:1)) throw std::runtime_error("Missing voice");
                event={};
                event.type=SDL_QUIT;
                return 1;
            }
        }
        if (pending.empty()) return 0;
    }
    event=pending.front();
    pending.erase(pending.begin());
    nextFrame=pending.empty();
    return 1;
}

bool lossTest=false;
int lossLevel, deaths, results, restored, attempts;
int initialHP, initialLives;
bool needFocus;
bool continuing;
int lossEvent(SDL_Event &event,P page,int choice,bool rd,SDL_Window *window,
              const smutard::InputBindings &keys,const Scene &scene,const View &view,
              smutard::World &world,smutard::Gameplay &game) {
    auto press=[&](SDL_Scancode code) {
        event={};
        event.type=SDL_KEYDOWN;
        event.key.windowID=SDL_GetWindowID(window);
        event.key.keysym.scancode=code;
        event.key.keysym.sym=SDL_GetKeyFromScancode(code);
        nextFrame=true;
        return 1;
    };
    if (page==P::Menu && !deaths) return press(choice==2?SDL_SCANCODE_RETURN:SDL_SCANCODE_DOWN);
    if (page==P::AttemptStart) return 0;
    if (page==P::Attempt) {
        const int number=continuing?1:deaths+1;
        if (number==1 && initialHP==0) {
            const int spawn=int(world.spawnY)*world.width+int(world.spawnX);
            const int eye=std::lround((view.z-world.cells.at(spawn).floor)*world.cellSide);
            if (eye!=std::lround(world.eyeHeight*world.cellSide)-5*16)
                throw std::runtime_error("Incorrect falling eye at attempt: "+std::to_string(eye));
        }
        if (number==1 && game.health!=initialHP) throw std::runtime_error("Wrong checkpoint HP");
        auto expected=world.frontend->hud(game.health,game.ammo[game.weapon],rd?640:320,rd?480:200,game.notice);
        world.frontend->drawAttempt(expected,number);
        if (!scene.overlay || expected.pixels!=scene.overlay->pixels || game.lives!=initialLives+1-number)
            throw std::runtime_error("Wrong attempt after death "+std::to_string(deaths));
        ++attempts;
        return press(SDL_SCANCODE_RETURN);
    }
    if (page==P::LevelResult) {
        if (deaths!=initialLives || game.lives || game.exitReached || scene.sight || !scene.overlay)
            throw std::runtime_error("Wrong last-life result");
        auto stats=world.frontend->hud(0,game.ammo[game.weapon],rd?640:320,rd?480:200);
        world.frontend->drawResult(stats,false,game.elapsedMinutes(),3,world.objects->totalEnemies);
        if (stats.pixels!=scene.overlay->pixels) throw std::runtime_error("Missing loss statistics");
        if (++results<3) return 0;
        return press(SDL_SCANCODE_RETURN);
    }
    const auto saved=readCheckpoint(captureRoot/"user-data"/(rd?"rd":"smuta")/"checkpoint.txt",rd?11:10);
    if (!saved || saved->level!=lossLevel || saved->lives!=initialLives || saved->health!=initialHP)
        throw std::runtime_error("Loss changed the checkpoint");
    if (page==P::Menu) {
        if (choice!=2 || results!=3 || continuing) throw std::runtime_error("Expected Continue after loss");
        continuing=true;
        return press(SDL_SCANCODE_RETURN);
    }
    if (page!=P::Play) throw std::runtime_error("Unexpected screen on last life");
    if (continuing) {
        if (game.health!=initialHP || game.lives!=initialLives || game.kills || game.keys || game.awaitingUse()!=(!initialHP))
            throw std::runtime_error("Continue did not restore the level");
        ++restored;
        event={};
        event.type=SDL_QUIT;
        return 1;
    }
    if (attempts!=deaths+1) throw std::runtime_error("Skipped attempt message");
    if (game.health || needFocus) {
        needFocus=false;
        if (game.lives!=initialLives-deaths || deaths>=initialLives) throw std::runtime_error("Wrong respawn count");
        game.health=0;
        game.kills=3;
        game.keys=1;
        event={};
        event.type=SDL_WINDOWEVENT;
        event.window.windowID=SDL_GetWindowID(window);
        event.window.event=SDL_WINDOWEVENT_FOCUS_GAINED;
        nextFrame=true;
        return 1;
    }
    if (!game.awaitingUse()) throw std::runtime_error("Missing death prompt");
    ++deaths;
    return press(keys.use);
}

int menuEvent(SDL_Event *event, P page, int choice, bool rd, bool capturing,
              const smutard::Preferences &prefs, smutard::Input &input, SDL_Window *window,
              Backend &backend, const Scene &scene, View &view,
              smutard::World &world,smutard::Gameplay &game) {
    if (nextFrame) { nextFrame = false; return 0; }
    if (mapTest) {
        if (page!=P::Play) throw std::runtime_error("Map paused the game");
        const int n = int(cursor++);
        if (n > 0) {
            const bool expected = n==3 || n==7;
            const bool opaque = scene.overlay && std::all_of(scene.overlay->pixels.begin(),scene.overlay->pixels.end(),
                [](unsigned pixel){ return (pixel>>24)==255; });
            if (opaque!=expected || scene.opaqueOverlay!=opaque || (expected && scene.sight))
                throw std::runtime_error("Wrong map state at step "+std::to_string(n));
            if (n==3) {
                auto path = captureRoot / ((rd?"rd-":"smuta-")+prefs.renderer+"-map.png");
                std::vector<unsigned char> actual, reference;
                backend.captureRGB = &actual;
                backend.draw(scene,view,path.string());
                Scene full = scene;
                full.opaqueOverlay = false;
                backend.captureRGB = &reference;
                backend.draw(full,view,{});
                backend.captureRGB = nullptr;
                if (actual.empty() || actual != reference)
                    throw std::runtime_error("Map differs with hidden world pass");
            }
        }
        *event={};
        nextFrame=true;
        if (!n) {
            event->type=SDL_WINDOWEVENT;
            event->window.event=SDL_WINDOWEVENT_FOCUS_GAINED;
            event->window.windowID=SDL_GetWindowID(window);
        } else if (n==5 || n==6) {
            event->type=n==5 ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
            event->cbutton.button=SDL_CONTROLLER_BUTTON_BACK;
        } else if (n==8) event->type=SDL_QUIT;
        else {
            event->type=n==2 || n==4 ? SDL_KEYUP : SDL_KEYDOWN;
            event->key.windowID=SDL_GetWindowID(window);
            const auto code = (n==3 || n==4 || n==7) ? SDL_SCANCODE_ESCAPE :
                              (prefs.renderer=="software" ? SDL_SCANCODE_TAB : SDL_SCANCODE_F6);
            event->key.keysym.scancode=code;
            event->key.keysym.sym=SDL_GetKeyFromScancode(code);
        }
        return 1;
    }
    if (saveTest) {
        if (page==P::AttemptStart) return 0;
        if (page==P::Menu && !scene.overlay) return 0;
        if (page==P::Menu || page==P::Pause) {
            const bool pause=page==P::Pause;
            auto rows=smutard::menuRows(page,saveRussian,prefs,input.bindings,pause,false,choice,rd,true);
            const char *title=pause?(saveRussian?"Прогресс не сохранён":"Progress not saved"):
                                    (saveRussian?"Сохранение недоступно":"Cannot load save");
            auto expected=world.frontend->options(title,rows,choice);
            if (!scene.overlay || scene.overlay->pixels!=expected.pixels)
                throw std::runtime_error("Checkpoint warning missing in menu");
        }
        if (page==P::Play) {
            auto expected=world.frontend->hud(game.health,game.ammo[game.weapon],rd?640:320,rd?480:240,"Progress not saved");
            if (!scene.overlay || scene.overlay->pixels!=expected.pixels)
                throw std::runtime_error("Checkpoint warning missing during play");
        }
    }
#ifdef _WIN32
    if (videoStress::cycles)
        return videoStress::poll(event,page,choice,prefs,window,backend,scene,view,world,game);
#endif
    if (lossTest) return lossEvent(*event,page,choice,rd,window,input.bindings,scene,view,world,game);
    if (descentTest && page==P::Play && playTick>=31 && playTick<=43) {
        const int y=int(std::lround(view.y*512)), z=int(std::lround(view.z*512));
        if ((playTick==31 && (y!=28070 || z!=2137)) ||
            (playTick==34 && (y!=27728 || z!=1632)) ||
            (playTick==35 && (y!=27614 || z!=1409)) ||
            (playTick==43 && (y!=26702 || z!=1289)))
            throw std::runtime_error("Wrong ledge position at "+std::to_string(playTick));
        const auto stem="drop-"+std::to_string(order)+"-"+std::to_string(playTick);
        backend.draw(scene,game.renderView(world,view),(captureRoot/(stem+".png")).string());
        std::cout << stem << " y " << y << " z " << z << "\n";
    }
    if (encounterTest && (page==P::AttemptStart || page==P::Attempt || page==P::Play))
        return encounterEvent(*event,page,rd,window,input.bindings,view,game);
    if (voiceTest) {
        if (page==P::AttemptStart) return 0;
        if (page==P::Attempt) {
            if (!attemptTime) {
                if (!SDL_GetCurrentAudioDriver() || std::string(SDL_GetCurrentAudioDriver())!="disk")
                    throw std::runtime_error("Expected SDL disk output");
                checkResume=true;
                attemptTime=SDL_GetTicks();
                attemptOffset=std::filesystem::file_size(pcmPath);
                if (!rd) {
                    const auto *file=world.soundBank->find("s1_008.wav");
                    if (!file || !file->smuta) throw std::runtime_error("Missing wake voice");
                    const auto &wave=*file->smuta;
                    for (int sample:wave.mono) {
                        const int16_t value=(sample-128)*64;
                        for (int i=0;i<2*(44100/wave.rate);++i)
                            expectedVoice.append(reinterpret_cast<const char*>(&value),sizeof(value));
                    }
                }
            }
            if (world.floors.surfaceFrame!=(rd?5:2) || game.health!=100)
                throw std::runtime_error("Attempt ran simulation while waiting");
            if (SDL_GetTicks()-attemptTime>6000) throw std::runtime_error("Stalled disk audio");
            checkSpawnActors(game,rd,false);
            resumeOffset=std::filesystem::file_size(pcmPath);
            if (resumeOffset<attemptOffset+expectedVoice.size()+4*44100) return 0;
        }
        if (page==P::Play) {
            if (checkResume) {
                if (world.floors.surfaceFrame!=(rd?8:4) || world.floors.surfaceHalfTick)
                    throw std::runtime_error("Expected three ticks on confirmation, surface frame "+
                                             std::to_string(world.floors.surfaceFrame));
                checkSpawnActors(game,rd,true);
                checkResume=false;
            }
            if (SDL_GetTicks()-attemptTime>9000) throw std::runtime_error("Stalled gameplay audio");
            if (std::filesystem::file_size(pcmPath)<resumeOffset+8*44100) return 0;
            if (game.health!=100) throw std::runtime_error("Unexpected hit at spawn");
        }
    }
    static int startPolls = 0;
    if (page == P::AttemptStart) {
        if (++startPolls > 25) throw std::runtime_error("Attempt clock stalled");
        if (game.lives == 5) {
            const int tick = (startPolls-1) / 5;
            if (world.floors.surfaceFrame != (rd ? tick : tick/2) ||
                world.floors.surfaceHalfTick != (!rd && tick%2))
                throw std::runtime_error("Startup advanced without a 55 ms tick");
        }
        return 0;
    }
    const auto &step = steps.at(cursor);
    if (page == P::Attempt && step.key == 'd') {
        if (startPolls != 25) throw std::runtime_error("Unexpected attempt start time: "+std::to_string(startPolls));
        startPolls = 0;
    }
    if (page != step.page || choice != step.row || capturing != (step.key=='s' || step.key==';' || step.key=='x'))
        throw std::runtime_error("Unexpected menu or cursor (row " + std::to_string(choice) + ") at step " + std::to_string(cursor));
    if (page == P::Attempt && step.key == 'a') {
        auto expected = world.frontend->hud(game.health, game.ammo[game.weapon], rd?640:320, rd?480:200,
                                            saveTest?"Progress not saved":game.notice);
        const int number = cursor >= 2 && steps[cursor-2].key == 'K' ? 2 : 1;
        world.frontend->drawAttempt(expected,number);
        if (!scene.overlay || scene.sight || scene.overlay->pixels != expected.pixels || game.health != 100 ||
            game.lives != 6-number || (number == 1 && world.floors.surfaceFrame != (rd?5:2)))
            throw std::runtime_error("Attempt screen mismatch");
        const auto path=captureRoot/((rd?"rd-":"smuta-")+std::to_string(number)+".png");
        backend.draw(scene,view,path.string());
    }
    if (step.key == 'J') {
        static int shortcut = 0;
        static SDL_Scancode original;
        SDL_Event focus{};
        focus.type=SDL_WINDOWEVENT;
        focus.window.windowID=SDL_GetWindowID(window);
        focus.window.event=SDL_WINDOWEVENT_FOCUS_GAINED;
        if (shortcut == 0) {
            original=input.bindings.use;
            fullscreenCalls=0;
            input.handle(focus);
        } else {
            const auto commands=input.sample(0,backend.height());
            if (fullscreenCalls!=std::min(shortcut,2) || commands.use!=(shortcut==3 || shortcut==6))
                throw std::runtime_error("Fullscreen shortcut conflict "+std::to_string(shortcut));
        }
        if (prefs.showFps != (shortcut==4))
            throw std::runtime_error("FPS shortcut conflict "+std::to_string(shortcut));
        if (shortcut < 6) {
            input.bindings.use=shortcut==2 ? SDL_SCANCODE_F11 :
                               shortcut==5 ? SDL_SCANCODE_F3 : SDL_SCANCODE_RETURN;
            *event={};
            event->type=SDL_KEYDOWN;
            event->key.windowID=focus.window.windowID;
            event->key.keysym.scancode=shortcut>=3 ? SDL_SCANCODE_F3 : shortcut==1 ? SDL_SCANCODE_RETURN : SDL_SCANCODE_F11;
            event->key.keysym.sym=shortcut>=3 ? SDLK_F3 : shortcut==1 ? SDLK_RETURN : SDLK_F11;
            event->key.keysym.mod=shortcut==1 ? KMOD_LALT : KMOD_NONE;
            ++shortcut;
            return 1;
        }
        shortcut=0;
        input.bindings.use=original;
        checkSpawnActors(game,rd,false);
        game.health = 0;
        input.handle(focus);
        ++cursor;
        return 0;
    }
    if (step.key == 'K') {
        if (!game.awaitingUse()) throw std::runtime_error("Death prompt missing");
        *event={};
        event->type=SDL_KEYDOWN;
        event->key.windowID=SDL_GetWindowID(window);
        event->key.keysym.scancode=input.bindings.use;
        event->key.keysym.sym=SDL_GetKeyFromScancode(input.bindings.use);
        ++cursor;
        nextFrame=true;
        return 1;
    }
    if(lookTest) {
        if (cursor==10 && (prefs.renderer=="software" || !SDL_GL_GetCurrentContext()))
            throw std::runtime_error("Missing hardware renderer");
        if(!cursor || (falling ? cursor==10 : page==P::Play))
            checkLook(window,input,view,world,game,backend.height(),rd);
    } else {
        if (pointerTest && page==P::Keys) {
            int w,h;
            SDL_GetWindowSize(window,&w,&h);
            const bool hardware = cursor>=hardwareStart;
            if (w!=320 || h!=240 || hardware!=(prefs.renderer!="software"))
                throw std::runtime_error("Wrong menu video mode");
            if (step.key=='>' || step.key=='k' || (step.key=='x' && choice+1==int(smutard::actions.size()))) {
                const auto path=captureRoot/(prefs.renderer+"-"+std::to_string(choice)+".png");
                backend.draw(scene,view,path.string());
            }
            *event={};
            if (!pointerEvent(*event,step,rd)) throw std::runtime_error("Unexpected pointer step");
            ++cursor;
            nextFrame=true;
            return 1;
        }
        if (page == P::Graphics && choice == 1) {
            if (prefs.renderer=="software" || !SDL_GL_GetCurrentContext())
                throw std::runtime_error("Hardware renderer did not start");
            ++transitions;
        }
        if (!pointerTest && page==P::Graphics && choice==4) {
            const bool enabled = step.key == 'r';
            if (prefs.showFps != enabled ||
                smutard::Preferences::load(captureRoot/"user-data/settings.ini").showFps != enabled)
                throw std::runtime_error("FPS setting did not persist");
        }
        if (!pointerTest && page==P::Graphics && choice==3) {
            const bool full=step.key=='r';
            if (prefs.fullscreen!=full || smutard::Preferences::load(captureRoot/"user-data/settings.ini").fullscreen!=full)
                throw std::runtime_error("Display mode not synchronized");
            backend.draw(scene,view,(captureRoot/(full?"fullscreen.png":"windowed.png")).string());
        }
        if (!pointerTest && page == P::Graphics && step.key=='b') {
            int w,h;
            SDL_GetWindowSize(window,&w,&h);
            if (prefs.renderer!="software" || prefs.resolution!=2 || w!=800 || h!=600)
                throw std::runtime_error("Resolution or software renderer did not apply");
        }
        if (!encounterTest && !pointerTest && !saveTest && !voiceTest && (page == P::Play || (page==P::Menu && step.key=='q'))) {
            const auto &b=input.bindings;
            if (prefs.music || prefs.volume!=((page==P::Menu ? cursor+1==steps.size() : rd) ? 80 : 90) || prefs.mouse || !prefs.alwaysRun ||
                game.rules.poleaxeCharge != rd ||
                game.rules.verticalAim != (rd ? smutard::VerticalAim::Original : smutard::VerticalAim::Off) ||
                prefs.renderer!="software" || prefs.resolution!=2 || b.forward!=SDL_SCANCODE_S ||
                b.back!=SDL_SCANCODE_W || b.left!=SDL_SCANCODE_SEMICOLON || std::abs(b.mouseSensitivity-1.1f)>.001f)
                throw std::runtime_error("Settings were lost at step "+std::to_string(cursor));
        }
        if (page == P::Gameplay) {
            const auto &active = prefs.rules[rd];
            if (game.rules.poleaxeCharge != active.poleaxeCharge ||
                game.rules.verticalAim != active.verticalAim)
                throw std::runtime_error("Live rules do not match menu");
            const auto hint = smutard::menuHint(page, choice, !rd, active);
            if (hint.empty()) throw std::runtime_error("Missing gameplay hint");
            if (choice == 2 && step.key=='r' && active.verticalAim !=
                (rd ? smutard::VerticalAim::Off : smutard::VerticalAim::Original) &&
                active.verticalAim != smutard::VerticalAim::Unlimited)
                throw std::runtime_error("Unexpected vertical aim selection");
        }
        if (page==P::Gameplay && smutard::menuRows(page,!rd,prefs,input.bindings,false,false,0,true,true).size()!=4)
            throw std::runtime_error("Unexpected gameplay setting");
    }
    *event={};
    const std::string buttons="audlrbp";
    const int codes[]={SDL_CONTROLLER_BUTTON_A,SDL_CONTROLLER_BUTTON_DPAD_UP,
        SDL_CONTROLLER_BUTTON_DPAD_DOWN,SDL_CONTROLLER_BUTTON_DPAD_LEFT,
        SDL_CONTROLLER_BUTTON_DPAD_RIGHT,SDL_CONTROLLER_BUTTON_B,SDL_CONTROLLER_BUTTON_START};
    if (step.key=='v' || step.key=='H') {
        *event={};
        event->type=SDL_CONTROLLERAXISMOTION;
        event->caxis.axis=step.key=='v' ? SDL_CONTROLLER_AXIS_LEFTY : SDL_CONTROLLER_AXIS_LEFTX;
        event->caxis.value=25000;
        ++cursor;
        nextFrame=true;
        return 1;
    }
    auto index=buttons.find(step.key);
    if (index==std::string::npos && step.key!='q' && step.key!='s' && step.key!=';') throw std::runtime_error("Unknown test event");
    if (step.key=='q') event->type=SDL_QUIT;
    else if (index!=std::string::npos && rd) {
        event->type=SDL_CONTROLLERBUTTONDOWN;
        event->cbutton.button=Uint8(codes[index]);
    } else {
        const SDL_Keycode keys[]={SDLK_RETURN,SDLK_UP,SDLK_DOWN,SDLK_LEFT,SDLK_RIGHT,SDLK_ESCAPE,SDLK_ESCAPE};
        event->type=SDL_KEYDOWN;
        event->key.keysym.sym=step.key=='s' ? SDLK_s : step.key==';' ? SDLK_SEMICOLON : keys[index];
        event->key.keysym.scancode=step.key==';' ? SDL_SCANCODE_SEMICOLON :
            step.key=='s' ? SDL_SCANCODE_S : SDL_GetScancodeFromKey(event->key.keysym.sym);
    }
    ++cursor;
    nextFrame=true;
    return 1;
}
void exercise(bool rd) {
    if (rd) {
        // RD must inherit Smuta's keys, graphics and toggles. Change only the volume.
        steps.insert(steps.end(),{{P::Menu,0,'u'},{P::Menu,4,'u'},{P::Menu,3,'a'},
            {P::Settings,0,'d'},{P::Settings,1,'a'},{P::Sound,0,'d'},{P::Sound,1,'l'},
            {P::Sound,1,'b'},{P::Settings,1,'b'}});
    } else {
        steps.insert(steps.end(),{
            {P::Menu,0,'u'},{P::Menu,4,'u'},{P::Menu,3,'a'},
            {P::Settings,0,'a'},{P::Graphics,0,'a'},{P::Graphics,0,'d'},
            {P::Graphics,1,'l'},{P::Graphics,1,'u'},{P::Graphics,0,'a'},{P::Graphics,0,'u'},
            {P::Graphics,5,'u'},{P::Graphics,4,'a'},{P::Graphics,4,'r'},{P::Graphics,4,'u'},
            {P::Graphics,3,'a'},{P::Graphics,3,'r'},{P::Graphics,3,'b'},
            {P::Settings,0,'d'},{P::Settings,1,'a'},{P::Sound,0,'a'},{P::Sound,0,'d'},{P::Sound,1,'l'},
            {P::Sound,1,'b'},{P::Settings,1,'d'},{P::Settings,2,'a'},
            {P::Controls,0,'a'},{P::Keys,0,'a'},{P::Keys,0,'s'},{P::Keys,0,'d'},{P::Keys,1,'d'},
            {P::Keys,2,'a'},{P::Keys,2,';'},{P::Keys,2,'b'},
            {P::Controls,0,'d'},{P::Controls,1,'r'},{P::Controls,1,'d'},{P::Controls,2,'a'},
            {P::Controls,2,'b'},{P::Settings,2,'d'},{P::Settings,3,'a'},
            {P::Gameplay,0,'a'},{P::Gameplay,0,'d'},{P::Gameplay,1,'a'},{P::Gameplay,1,'d'},
            {P::Gameplay,2,'r'},{P::Gameplay,2,'a'},{P::Gameplay,2,'b'},{P::Settings,3,'b'}});
    }
    steps.insert(steps.end(),{{P::Menu,3,'d'},{P::Menu,4,'d'},{P::Menu,0,'v'},{P::Menu,1,'a'}});
    if (!rd) steps.push_back({P::Difficulty,0,'a'});
    steps.insert(steps.end(),{{P::Attempt,0,'d'},{P::Attempt,0,'a'},{P::Play,0,'J'},{P::Play,0,'K'},
                              {P::Attempt,0,'d'},{P::Attempt,0,'a'}});
    steps.insert(steps.end(),{
        {P::Play,0,'p'},{P::Pause,0,'d'},{P::Pause,1,'d'},{P::Pause,2,'a'},
        {P::Settings,0,'u'},{P::Settings,4,'u'},{P::Settings,3,'a'},
        {P::Gameplay,0,'d'},{P::Gameplay,1,'r'},{P::Gameplay,1,'d'},
        {P::Gameplay,2,'l'},{P::Gameplay,2,'r'},{P::Gameplay,2,'u'},{P::Gameplay,1,'l'},
        {P::Gameplay,1,'b'},{P::Settings,3,'b'},{P::Pause,2,'b'},{P::Play,0,'p'},{P::Pause,0,'u'},
        {P::Pause,3,'a'},{P::Menu,0,rd ? 'l' : 'H'}});
}
}

// Five polls per 55 ms tick, independent of host rendering speed.
static Uint64 menuClock() {
    if (voiceTest) return SDL_GetPerformanceCounter();
    // Pace the scripted 55 ms simulation against the actual SDL clock while
    // the disk device consumes complete 1024-frame buffers independently.
    if (encounterAudio) {
        const auto now=SDL_GetPerformanceCounter();
        if (!audioStart) audioStart=now;
        else audioStart+=SDL_GetPerformanceFrequency()*55/1000;
        if (now<audioStart) SDL_Delay(Uint32((audioStart-now)*1000/SDL_GetPerformanceFrequency()));
    }
    static Uint64 calls = 0;
    return ++calls * SDL_GetPerformanceFrequency() * ((encounterTest || lossTest)?55:11) / 1000;
}
#define SDL_GetPerformanceCounter menuClock
#define main menuAppEntry
#define SDL_ShowWindow(w) ((void)0)
#define SDL_SetWindowFullscreen countFullscreen
#define SDL_PollEvent(e) menuEvent(e,mode,choice,rd,capturing,prefs,input,window.get(),*backend,scene,camera,world,game)
#include "../../src/main.cpp"
#undef SDL_PollEvent
#undef SDL_GetPerformanceCounter
#undef SDL_ShowWindow
#undef SDL_SetWindowFullscreen
#undef main

static void checkCheckpointFormat(const std::filesystem::path &root) {
    auto path=root/"format.txt";
    for (int version:{1,2,3}) for (int levels:{10,11}) {
        std::string text="SmutaRD-"+std::to_string(version)+" 2 50 100 0\n";
        for (int i=0;i<10;++i) text+="0 0 0\n";
        if (version>=2) text+="1";
        if (version==3) text+=" 5";
        for (std::string suffix:{""," \n\t","x"," 7","\nSmutaRD-3","\n#"}) {
            std::ofstream(path)<<text<<suffix;
            const bool valid=suffix.find_first_not_of(" \n\t")==std::string::npos;
            if (readCheckpoint(path,levels).has_value()!=valid)
                throw std::runtime_error("Checkpoint ending mismatch v"+std::to_string(version)+" suffix "+suffix);
        }
    }
}

int main(int argc,char **argv) {
    const bool reload = argc==3 && (std::string(argv[2])=="smuta" || std::string(argv[2])=="rd");
    pointerTest=argc==4 && std::string(argv[2])=="--pointer" &&
        (std::string(argv[3])=="smuta" || std::string(argv[3])=="rd");
    lookTest=argc==3 && std::string(argv[2])=="--look";
    voiceTest=argc==3 && std::string(argv[2])=="--voices";
    encounterAudio=argc==3 && std::string(argv[2])=="--encounter-audio";
    descentTest=argc==3 && std::string(argv[2])=="--descent";
    encounterTest=encounterAudio || descentTest || (argc==3 && std::string(argv[2])=="--encounter");
    lossTest=argc==3 && std::string(argv[2])=="--loss";
    saveTest=argc==3 && std::string(argv[2])=="--checkpoint";
    mapTest=argc==3 && std::string(argv[2])=="--map";
    bool video=false;
#ifdef _WIN32
    video=argc==6 && std::string(argv[2])=="--video";
#endif
    if (argc!=2 && !mapTest && !video && !lossTest && !encounterTest && !reload && !pointerTest && !lookTest && !voiceTest && !saveTest) return 2;
    SDL_setenv("SDL_AUDIODRIVER",(voiceTest || encounterAudio)?"disk":"dummy",1);
    try {
        Options o;
        o.data=fs::absolute(argv[1]);
        captureRoot=o.data;
        if (o.data.filename()!="menu-qa" || (!reload && fs::exists(o.data/"user-data")))
            throw std::runtime_error("Use an isolated fresh menu-qa directory");
        if (mapTest) {
            o.direct=o.choseRenderer=true;
            o.mouse=false;
            for (bool rd:{false,true}) for (auto renderer:{"software","opengl","gles2"}) {
                o.game=rd?"rd":"smuta";
                o.renderer=renderer;
                o.language=o.renderer=="opengl" ? (rd?"ru":"en") : "auto";
                smutard::Preferences initial;
                initial.music=false;
                initial.resolution=1;
                initial.save(o.data/"user-data"/"settings.ini");
                smutard::InputBindings keys;
                if (o.renderer!="software") keys.automap=SDL_SCANCODE_F6;
                smutard::saveControls(o.data/"user-data"/"controls.ini",keys);
                cursor=0;
                nextFrame=false;
                if (run(o) || cursor!=9) return 1;
                std::cout << o.game << " " << renderer << " map passed\n";
            }
            return 0;
        }
        if (saveTest) {
            checkCheckpointFormat(o.data);
            for (bool rd:{false,true}) for (bool ru:{false,true}) {
                o.game=rd?"rd":"smuta";
                o.language=ru?"ru":"en";
                saveRussian=ru;
                auto root=o.data/"user-data"/o.game;
                fs::create_directories(root/"checkpoint.txt");
                smutard::Preferences initial;
                initial.music=false;
                initial.resolution=0;
                initial.save(root.parent_path()/"settings.ini");
                cursor=0;
                nextFrame=false;
                steps={{P::Menu,0,'d'},{P::Menu,1,'a'}};
                if (!rd) steps.push_back({P::Difficulty,0,'a'});
                steps.insert(steps.end(),{{P::Attempt,0,'a'},{P::Play,0,'p'},{P::Pause,0,'q'}});
                if (run(o) || cursor!=steps.size()) return 1;
                for (auto &entry:fs::directory_iterator(root))
                    if (entry.path().extension()==".tmp") throw std::runtime_error("Orphaned checkpoint");
                std::cout << o.game << ' ' << o.language << " save errors passed\n";
            }
            return 0;
        }
#ifdef _WIN32
        if (video) {
            o.game=argv[3];
            videoStress::api=o.renderer=argv[4];
            videoStress::cycles=std::stoi(argv[5]);
            if ((o.game!="smuta" && o.game!="rd") || (o.renderer!="opengl" && o.renderer!="gles2") ||
                videoStress::cycles<1 || videoStress::cycles>1000) return 2;
            o.direct=o.choseRenderer=true;
            videoStress::settings=o.data/"user-data"/"settings.ini";
            smutard::Preferences prefs;
            prefs.resolution=2;
            prefs.save(videoStress::settings);
            videoStress::report.open(o.data/"resources.csv");
            videoStress::report<<"cycle,renderer,private,working,handles,gdi,user\n";
            if (run(o) || !videoStress::report || videoStress::half!=2*videoStress::cycles) return 1;
            std::cout << o.game << " " << o.renderer << " " << videoStress::cycles << " cycles passed\n";
            return 0;
        }
#endif
        if (lossTest) {
            for (bool rd:{false,true}) for (int level:{1,rd?11:10,2}) for (auto language:{"ru","en"}) {
                o.game=rd?"rd":"smuta";
                o.language=language;
                lossLevel=level;
                const auto map=smutard::World::load(o.data/o.game,rd,level,1);
                smutard::Gameplay start(map);
                needFocus=true;
                initialHP=start.health=(!rd && level==2)?0:100;
                start.lives=level==2 && o.language=="ru"?1:5;
                initialLives=initialHP?start.lives:5;
                saveCheckpoint(o.data/"user-data"/o.game/"checkpoint.txt",level,1,start);
                smutard::Preferences initial;
                initial.music=false;
                initial.resolution=0;
                initial.save(o.data/"user-data"/"settings.ini");
                attempts=deaths=results=restored=0;
                continuing=nextFrame=false;
                if (run(o) || restored!=1 || attempts!=initialLives+1) return 1;
                std::cout<<o.game<<" level "<<level<<" "<<language<<" loss and Continue passed\n";
            }
            return 0;
        }
        if (encounterTest) {
            for (bool rd:{false,true}) for (order=0;order<(encounterAudio?1:3);++order) {
                o.game=rd?"rd":"smuta";
                if (descentTest) {
                    if (rd) break;
                    o.renderer=order==0?"software":order==1?"opengl":"gles2";
                    o.choseRenderer=true;
                }
                if (encounterAudio) {
                    audioStart=0;
                    pcmPath=o.data/(o.game+"-fight.pcm");
                    SDL_setenv("SDL_DISKAUDIOFILE",pcmPath.string().c_str(),1);
                }
                smutard::Preferences initial;
                initial.music=false;
                initial.resolution=descentTest?1:0;
                initial.save(o.data/"user-data"/"settings.ini");
                std::ofstream(o.data/"user-data"/"controls.ini")<<"right="<<(order==1?"J":"D")<<"\n";
                cursor=waitFrames=attackCount=0;
                playTick=-1;
                nextFrame=false;
                steps={{P::Menu,0,'d'},{P::Menu,1,'a'}};
                if (!rd) steps.push_back({P::Difficulty,0,'a'});
                if (run(o) || cursor!=steps.size() || playTick!=(rd?76:93)) return 1;
                std::cout<<o.game<<" order "<<order<<" attacks "<<attackCount<<" passed\n";
            }
            return 0;
        }
        if (voiceTest) {
            for (bool rd:{false,true}) {
                o.game=rd?"rd":"smuta";
                pcmPath=o.data/(o.game+".pcm");
                expectedVoice.clear();
                attemptTime=0;
                SDL_setenv("SDL_DISKAUDIOFILE",pcmPath.string().c_str(),1);
                smutard::Preferences initial;
                initial.music=false;
                initial.resolution=0;
                initial.save(o.data/"user-data"/"settings.ini");
                cursor=0;
                nextFrame=false;
                steps={{P::Menu,0,'d'},{P::Menu,1,'a'}};
                if (!rd) steps.push_back({P::Difficulty,0,'a'});
                steps.insert(steps.end(),{{P::Attempt,0,'a'},{P::Play,0,'q'}});
                if (run(o) || cursor!=steps.size()) return 1;
                verifyVoice(rd);
            }
            return 0;
        }
        if (lookTest) {
            o.direct=true;
            for(bool rd:{false,true}) for(int initial:{0,5,4}) for(int direction:{-1,1,0}) {
                o.game=rd?"rd":"smuta";
                o.level=rd?3:1;
                falling=direction==0;
                sign=falling?-1:direction;
                lookTime=initial==5?1.f:.127f;
                smutard::Preferences prefs;
                prefs.resolution=initial;
                prefs.save(o.data/"user-data"/"settings.ini");
                cursor=0;
                nextFrame=false;
                steps={{P::Play,0,'p'},{P::Pause,0,'d'},{P::Pause,1,'d'},{P::Pause,2,'a'},
                    {P::Settings,0,'a'},{P::Graphics,0,'a'},{P::Graphics,0,'d'},
                    {P::Graphics,1,initial==5?'r':'l'},{P::Graphics,1,'b'},
                    {P::Settings,0,'b'},{P::Pause,2,'b'},{P::Play,0,'q'}};
                if(run(o) || cursor!=steps.size()) return 1;
            }
            std::cout<<"12 pause look and door checks, 6 fall checks passed\n";
            return 0;
        }
        if (pointerTest) {
            o.game=argv[3];
            captureRoot=o.data;
            smutard::Preferences initial;
            initial.resolution=0;
            initial.save(o.data/"user-data"/"settings.ini");
            exercisePointer(o.game=="rd");
            if (run(o) || cursor!=steps.size()) return 1;
            std::cout << o.game << " pointer and wheel passed at 320x240\n";
            return 0;
        }
        if (reload) {
            o.game=argv[2];
            steps.push_back({P::Menu,0,'q'});
            if (run(o) || cursor!=1) return 1;
            std::cout << o.game << " saved settings passed\n";
            return 0;
        }
        exercise(false);
        steps.push_back({P::Menu,0,'H'}); // Same held direction must not switch back.
        exercise(true);
        steps.push_back({P::Menu,0,'q'});
        if (run(o) || cursor!=steps.size() || transitions!=2) return 1;
        std::cout << cursor << " menu events passed\n";
    } catch (const std::exception &e) {
        std::cerr << "Step " << cursor << ": " << e.what() << '\n';
        return 1;
    }
}
