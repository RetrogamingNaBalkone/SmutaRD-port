#include "sprite-snapshot.hpp"
#include "../../src/gameplay.hpp"
#include "../../src/input.hpp"
#include "../../src/scene.hpp"
#include "../../src/frontend.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <fstream>
#include <stdexcept>
using namespace smutard;

static void check(bool ok, const char *why) {
    if (!ok) throw std::runtime_error(why);
}

struct FightCapture {
    std::unique_ptr<SDL_Window,decltype(&SDL_DestroyWindow)> window{nullptr,SDL_DestroyWindow};
    Scene scene{};
    Texture sight,hud;
    std::unique_ptr<Backend> renderer;
    std::filesystem::path dir;
    bool reference=false;
    static constexpr int width=640,height=480;

    void start(const World &w,bool rd,int api,std::filesystem::path base={}) {
        reference=api==0;
        if(base.empty()) base=std::filesystem::path("research/evidence/first-fight")/(rd?"rd":"smuta");
        dir=base/("impact-"+std::to_string(api));
        std::filesystem::create_directories(dir);
        SDL_GL_ResetAttributes();
        if(api) {
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,2);
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,api==2?0:1);
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,api==2?SDL_GL_CONTEXT_PROFILE_ES:0);
            SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE,24);
            SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE,8);
        }
        window.reset(SDL_CreateWindow("First impact",0,0,width,height,
                     SDL_WINDOW_HIDDEN|(api?SDL_WINDOW_OPENGL:0)));
        if(!window) throw std::runtime_error(SDL_GetError());
        scene=makeScene(w);
        scene.scale=rd?26.f/32:1.f;
        sight=w.frontend->scaledSight(width,height,scene.scale);
        scene.sight=sight.pixels.empty()?nullptr:&sight;
        ++scene.sightRevision;
        renderer=api?opengl(window.get(),scene,api==2):software(window.get(),width,height);
    }

    void record(const World &w,View view,const Gameplay &g,int actor,int tick,int sourceHeight) {
        const bool rd=w.objects->raisingDead;
        view.horizon=int(std::lround(view.horizon*float(height)/sourceHeight));
        updateHand(scene,*w.objects,height,g.hudFrame,g.hudShift,g.hudOffsets);
        scene.damageFlash=g.damageFlash();
        hud=w.frontend->hud(g.health,g.ammo[g.weapon],width,height,g.notice);
        scene.overlay=&hud;
        ++scene.overlayRevision;
        auto draw=[&](const Gameplay &game,const char *suffix) {
            beginSprites(scene);
            if(std::string(suffix)!="-nopanel") addDoors(scene,w);
            addActors(scene,view,height,w,game);
            scene.sortBillboards();
            renderer->draw(scene,view,(dir/(std::to_string(tick)+suffix+".png")).string());
        };
        draw(g,"");
        {
            // Replay the ordered sprite list in the PE with the same depth
            // buffer across actors and projectiles. Exclude walls and HUD.
            Scene isolated=scene;
            isolated.floor=isolated.ceiling=0xff000000;
            isolated.overlay=isolated.sight=nullptr;
            isolated.damageFlash=false;
            isolated.hand={};
            isolated.dynamicStart=0;
            for (size_t i=0;i<scene.spriteStart;++i) isolated.materials[i].triangles.clear();
            const auto prefix=(dir/(std::to_string(tick)+"-sprites")).string();
            renderer->draw(isolated,view,prefix+".png");
            if (reference) writeSpriteSnapshot(scene,prefix+".bin");
        }
        if(!rd && tick==157) draw(g,"-nopanel");
        auto clean=g;
        clean.impacts.clear();
        draw(clean,"-nohit");
        auto &poses=clean.cellPoses;
        poses.erase(std::remove_if(poses.begin(),poses.end(),
                    [actor](auto &p){return p.actor==actor;}),poses.end());
        draw(clean,"-noactor");
    }
};

// Both corrected spawns have an open line of sight from two cells south.
// Only the observer and the incoming contact are staged.
static void levelSeven(const char *data, int cell, const char *base) {
    for(int api:{0,1,2}) {
        auto world=World::load(data,false,7,1);
        Gameplay game(world);
        const int n=game.enemyAtCell(cell);
        check(n>=0 && world.objects->initialEnemyAliases.empty(),"Unexpected level 7 placement");
        const auto actor=game.actors.at(n);
        View view{actor.x,actor.y-2,actor.baseZ+world.eyeHeight,1.57079633f};
        check(!world.cells.at(cell-128).solid && !world.cells.at(cell-64).solid,"Blocked observer");
        FightCapture capture;
        capture.start(world,false,api,base);
        int voices=0;
        for(int tick=0;tick<19;++tick) {
            if(tick==2)
                game.shots.push_back({actor.x,actor.y-.31f,actor.baseZ+.72f,0,1,0,1,0,false,-1,500});
            game.playFrame(world,view,{},.055f,480,false);
            for(const auto &event:game.soundEvents)
                if(event.source.role==SoundSource::Death && event.source.id==actor.symbol) {
                    check(tick==2 && event.name==actor.deathSound,"Incorrect death sound");
                    ++voices;
                }
            const bool hit=tick>=2 && tick<17;
            check(game.impacts.size()==size_t(hit) && game.kills==int(tick>=17),"Contact timing");
            if(hit) check(game.impacts.front().clip==world.objects->projectiles[1].actorImpact,
                          "Wrong actor impact");
            capture.record(world,view,game,n,tick,480);
        }
        check(voices==1 && !game.active[n],"Duplicate voice or surviving actor");
    }
}

int main(int argc, char **argv) {
    if(argc==5 && std::string(argv[2])=="--level7") {
        SDL_SetMainReady();
        check(SDL_Init(SDL_INIT_VIDEO)==0,"SDL video");
        const int symbol=std::stoi(argv[3]);
        check(symbol==198 || symbol==211,"Expected 198 or 211");
        levelSeven(argv[1],symbol==198?20*64+43:50*64+21,argv[4]);
        SDL_Quit();
        return 0;
    }
    const int api=(argc==5 || argc==6) && std::string(argv[3])=="--capture"?std::stoi(argv[4]):-1;
    if (argc!=3 && (api<0 || api>2)) return 2;
    SDL_SetMainReady();
    for (auto name : {"SDL_XINPUT_ENABLED","SDL_JOYSTICK_HIDAPI","SDL_JOYSTICK_RAWINPUT",
                      "SDL_JOYSTICK_WGI","SDL_DIRECTINPUT_ENABLED"})
        SDL_SetHint(name,"0");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
    check(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER)==0,"SDL init");
    auto *win=SDL_CreateWindow("Encounter",0,0,320,240,SDL_WINDOW_HIDDEN);
    check(win,"window");
    {
        Input input(win);
        int device=SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,6,16,0);
        check(device>=0,"virtual device");
        auto *pad=SDL_JoystickOpen(device);
        check(pad,"pad");
        auto pump=[&] {
            SDL_Event e{};
            while(SDL_PollEvent(&e)) input.handle(e);
        };
        auto send=[&](SDL_Event e) {
            check(SDL_PushEvent(&e)==1,"push event");
        };
        auto axis=[&](SDL_GameControllerAxis a,int value) {
            check(SDL_JoystickSetVirtualAxis(pad,a,value)==0,"set axis");
            SDL_GameControllerUpdate();
        };
        auto id=SDL_GetWindowID(win);
        SDL_Event focus{};
        focus.type=SDL_WINDOWEVENT;
        focus.window.windowID=id;
        focus.window.event=SDL_WINDOWEVENT_FOCUS_GAINED;
        send(focus);
        pump();
        check(SDL_GetRelativeMouseMode(),"relative mouse");
        {
            const auto original=input.bindings.toggleMouse;
            input.bindings.toggleMouse=SDL_SCANCODE_J;
            auto press=[&](SDL_Scancode code) {
                SDL_Event e{};
                e.key.windowID=id;
                e.key.keysym.scancode=code;
                e.type=SDL_KEYDOWN;
                send(e);
                e.type=SDL_KEYUP;
                send(e);
                pump();
            };
            auto moveMouse=[&] {
                SDL_Event e{};
                e.type=SDL_MOUSEMOTION;
                e.motion.windowID=id;
                e.motion.xrel=32;
                e.motion.yrel=24;
                send(e);
                pump();
                return input.sample(.016f,480);
            };
            press(original);
            check(input.mouseLook(),"old mouse binding still active");
            press(SDL_SCANCODE_J);
            auto off=moveMouse();
            check(!input.mouseLook() && !SDL_GetRelativeMouseMode() && !off.yawDelta && !off.horizon,
                  "mouse look disabled");
            focus.window.event=SDL_WINDOWEVENT_FOCUS_LOST;
            send(focus);
            press(SDL_SCANCODE_J);
            check(!input.mouseLook(),"unfocused toggle");
            focus.window.event=SDL_WINDOWEVENT_FOCUS_GAINED;
            send(focus);
            press(SDL_SCANCODE_J);
            auto on=moveMouse();
            check(input.mouseLook() && SDL_GetRelativeMouseMode() && on.yawDelta && on.horizon,
                  "mouse look restored");
            input.centerView();
            input.bindings.toggleMouse=original;
        }
        auto usePad=[&](bool down) {
            check(SDL_JoystickSetVirtualButton(pad,input.bindings.padUse,down)==0,"set use");
            SDL_GameControllerUpdate();
            pump();
        };
        usePad(true);
        input.finishAttempt(); // The attempt screen consumes A.
        check(!input.sample(.016f,480).use,"confirmation leaked to use");
        usePad(false);
        usePad(true);
        check(input.sample(.016f,480).use,"lost next use");
        check(input.sample(.016f,480).use,"lost held use");
        usePad(false);
        check(!input.sample(.016f,480).use,"stuck use");
        usePad(true);
        axis(input.bindings.padFire,32767);
        pump();
        input.resumeFromPause();
        const auto unpaused=input.sample(.016f,480);
        check(!unpaused.use && !unpaused.fire,"pause leaked use or fire");
        usePad(false);
        axis(input.bindings.padFire,-32768);
        usePad(true);
        axis(input.bindings.padFire,32767);
        pump();
        const auto again=input.sample(.016f,480);
        check(again.use && again.fire,"pause lost fresh presses");
        usePad(false);
        axis(input.bindings.padFire,-32768);
        pump();
        for (auto code:{input.bindings.use,input.bindings.fire}) {
            SDL_Event e{};
            e.type=SDL_KEYDOWN;
            e.key.windowID=id;
            e.key.keysym.scancode=code;
            e.key.repeat=1;
            send(e);
            pump();
            const auto cmd=input.sample(.016f,480);
            check(!cmd.use && !cmd.fire,"confirmation repeat leaked");
            e.type=SDL_KEYUP;
            send(e);
            pump();
        }
        SDL_Event move{};
        move.key.windowID=id;
        move.type=SDL_KEYDOWN;
        for (auto code:{input.bindings.forward,input.bindings.run,input.bindings.fire,input.bindings.use}) {
            move.key.keysym.scancode=code;
            input.handle(move);
        }
        input.beginAttempt();
        input.finishAttempt();
        auto resumed=input.sample(.016f,480);
        check(resumed.forward==1 && resumed.run && !resumed.fire && !resumed.use,"respawn held keys");
        input.beginAttempt();
        move.type=SDL_KEYUP;
        for (auto code:{input.bindings.forward,input.bindings.run}) {
            move.key.keysym.scancode=code;
            input.trackMovement(move.key);
        }
        axis(SDL_CONTROLLER_AXIS_LEFTY,-32768);
        axis(SDL_CONTROLLER_AXIS_RIGHTX,32767);
        pump();
        input.finishAttempt();
        resumed=input.sample(.016f,480);
        check(resumed.forward>.9f && resumed.yawRate>0 && !resumed.run,"respawn sticks");
        axis(SDL_CONTROLLER_AXIS_LEFTY,0);
        axis(SDL_CONTROLLER_AXIS_RIGHTX,0);
        pump();
        resumed=input.sample(.016f,480);
        check(!resumed.forward && !resumed.yawRate && !resumed.keyboardMovement,"respawn release");
        std::cout<<"confirmation controls OK"<<std::endl;
        auto fire=[&](bool controller,bool down) {
            if (controller) axis(input.bindings.padFire,down?32767:-32768);
            else {
                SDL_Event e{};
                e.type=down?SDL_MOUSEBUTTONDOWN:SDL_MOUSEBUTTONUP;
                e.button.button=SDL_BUTTON_LEFT;
                e.button.windowID=id;
                send(e);
            }
        };
        for(bool controller:{false,true}) {
            fire(controller,true);
            fire(controller,false);
            pump();
            check(input.sample(.016f,480).fire,"missed tap");
            check(!input.sample(.016f,480).fire,"repeated tap");
            std::cout<<(controller?"pad":"mouse")<<" tap OK"<<std::endl;
        }
        for (auto trigger:{SDL_CONTROLLER_AXIS_TRIGGERLEFT,SDL_CONTROLLER_AXIS_TRIGGERRIGHT}) {
            input.bindings.padFire=trigger;
            auto other=trigger==SDL_CONTROLLER_AXIS_TRIGGERLEFT?SDL_CONTROLLER_AXIS_TRIGGERRIGHT:SDL_CONTROLLER_AXIS_TRIGGERLEFT;
            axis(other,32767);
            pump();
            check(!input.sample(.016f,480).fire,"wrong trigger");
            axis(other,-32768);
            fire(true,true);
            fire(true,false);
            pump();
            input.clearHeld();
            check(!input.sample(.016f,480).fire,"trigger retained across menu");
            fire(true,true);
            pump();
            input.finishAttempt();
            check(!input.sample(.016f,480).fire,"held trigger fired after confirmation");
            axis(trigger,30000);
            pump();
            check(!input.sample(.016f,480).fire,"trigger noise fired after confirmation");
            fire(true,false);
            fire(true,true);
            fire(true,false);
            pump();
            check(input.sample(.016f,480).fire && !input.sample(.016f,480).fire,"rebound tap");
        }
        // Keep both sticks held across frame boundaries that do not line
        // up with the 55 ms clock, including frames longer than one tick.
        for (bool rd:{false,true}) for (bool controller:{false,true}) {
            auto map=World::load(argv[1+rd],rd,1,1);
            View reference{};
            for (int frames:{12,6,9,16,20,40,79,95,144}) {
                auto w=map;
                Gameplay g(w);
                View v=spawnView(w);
                input.clearHeld();
                input.centerView();
                if (controller) {
                    axis(SDL_CONTROLLER_AXIS_LEFTY,-32768);
                    axis(SDL_CONTROLLER_AXIS_RIGHTX,32767);
                } else {
                    for(auto code:{input.bindings.forward,input.bindings.lookRight}) {
                        SDL_Event e{};
                        e.type=SDL_KEYDOWN;
                        e.key.windowID=id;
                        e.key.keysym.scancode=code;
                        send(e);
                    }
                }
                SDL_Event motion{};
                motion.type=SDL_MOUSEMOTION;
                motion.motion.windowID=id;
                motion.motion.xrel=-42;
                send(motion);
                for (int frame=0;frame<frames;++frame) {
                    pump();
                    const float dt=.66f/frames;
                    g.playFrame(w,v,input.sample(dt,480),dt,480,false);
                }
                axis(SDL_CONTROLLER_AXIS_LEFTY,0);
                axis(SDL_CONTROLLER_AXIS_RIGHTX,0);
                pump();
                if(frames==12) reference=v;
                if(std::hypot(v.x-reference.x,v.y-reference.y)>.001f ||
                   std::abs(v.z-reference.z)>.001f ||
                   std::abs(std::remainder(v.yaw-reference.yaw,6.28318531f))>.0001f) {
                    std::cerr<<rd<<" "<<controller<<" "<<frames<<" "<<v.x<<","<<v.y<<","<<v.z<<" vs "
                             <<reference.x<<","<<reference.y<<","<<reference.z<<std::endl;
                    throw std::runtime_error("Turn path depends on frame length");
                }
            }
        }
        // Approach without firing, then repeat with low and level aim in RD.
        for(bool rd:{false,true}) for(bool controller:{false,true})
        for(int scenario=0;scenario<(rd?3:2);++scenario) for(int parts:{1,2,3,4,5,7,11}) {
            const bool engage=scenario!=0, levelAim=scenario==2;
            int launches=0;
            auto w=World::load(argv[1+rd],rd,1,1);
            View v=spawnView(w);
            Gameplay g(w);
            input.clearHeld();
            input.centerView();
            auto key=[&](SDL_Scancode code,bool down) {
                SDL_Event e{};
                e.type=down?SDL_KEYDOWN:SDL_KEYUP;
                e.key.windowID=id;
                e.key.keysym.scancode=code;
                send(e);
            };
            const int height=rd?480:768, start=rd && engage?7:0, side=start+(rd?8:11), stop=side+(rd?24-start:33);
            FightCapture capture;
            if(api>=0 && scenario==1 && !controller && parts==1) {
                std::filesystem::path destination;
                if(argc==6) destination=std::filesystem::path(argv[5])/(rd?"rd":"smuta");
                capture.start(w,rd,api,destination);
            }
            int actor=0;
            while(g.actors.at(actor).kind!=9 || g.actors.at(actor).symbol!=(rd?63:218)) ++actor;
            int hp=g.enemyHealth[actor],wake=0,attack=0;
            std::cout<<"rd="<<rd<<" pad="<<controller<<" fight="<<scenario<<" parts="<<parts;
            for(int t=-77;t<191;++t) {
                if(t==0 || t==start || t==side || t==stop) {
                    if(controller) {
                        axis(SDL_CONTROLLER_AXIS_LEFTX,t==start?32767:0);
                        axis(SDL_CONTROLLER_AXIS_LEFTY,(t==side || t<start)?-32768:0);
                    } else {
                        key(input.bindings.right,t==start);
                        key(input.bindings.forward,t==side || t<start);
                    }
                }
                if(engage && t>=stop && t<186) {
                    auto &a=g.actors[actor];
                    float turn=std::remainder(v.yaw-std::atan2(a.y-v.y,a.x-v.x),6.28318531f);
                    const bool lower=rd && !levelAim && t>=stop+2 && t<stop+9;
                    if(controller) {
                        axis(SDL_CONTROLLER_AXIS_RIGHTX,std::abs(turn)>.075f?(turn>0?32767:-32768):0);
                        axis(SDL_CONTROLLER_AXIS_RIGHTY,t==stop?-32768:t==stop+1 || lower?32767:0);
                    } else {
                        SDL_Event m{};
                        m.type=SDL_MOUSEMOTION;
                        m.motion.windowID=id;
                        m.motion.xrel=std::lround(turn*400);
                        m.motion.yrel=t==stop?-20:t==stop+1?20:lower?24:0;
                        send(m);
                    }
                    if(rd && (t==stop+8 || t==stop+15)) {
                        if(controller) axis(SDL_CONTROLLER_AXIS_LEFTY,t==stop+8?-32768:0);
                        else key(input.bindings.forward,t==stop+8);
                    }
                    if(t==stop+12) {fire(controller,true);fire(controller,false);}
                    if(t==stop+32) fire(controller,true);
                }
                if(t==186) {
                    fire(controller,false);
                    axis(SDL_CONTROLLER_AXIS_RIGHTX,0);
                }
                for(int part=0;part<parts;++part) {
                    pump();
                    auto cmd=input.sample(.055f/parts,height);
                    if (engage && t==stop && part==parts-1) check(cmd.horizon>0 && cmd.aimHalfDegrees.value()>0,"aim");
                    check(cmd.fire==(engage && ((t==stop+12 && !part) || (t>=stop+32 && t<186))),"fire");
                    g.playFrame(w,v,cmd,.055f/parts,height,false);
                    if(rd && engage && t<stop+32) for(auto &p:g.shotEvents) if(!p.hostile) {
                        ++launches;
                        // The native probes use neutral spread. The first launch
                        // in this level subtracts one vertical degree.
                        const int pitch=int(std::lround(std::asin(p.dz)/.01745329252f))+1;
                        const int x=controller?(levelAim?4169:4168):4441;
                        const int y=controller?(levelAim?30202:30199):29970;
                        check(t==53 && std::lround(p.x*512)==x && std::lround(p.y*512)==y,
                              "RD first launch time or position");
                        check(pitch==(controller?(levelAim?-26:-21):(levelAim?-28:-25)),
                              "RD first launch angle");
                        check(g.enemyHealth[actor]==0 && g.impacts.size()==1,"RD first impact");
                    }
                    for(auto &s:g.soundEvents) if(s.source.id==unsigned(rd?63:218)) {
                        if(s.action!=SoundEvent::Play) continue;
                        wake+=s.source.role==SoundSource::Wake;
                        attack+=s.source.role==SoundSource::Attack;
                    }
                }
                if(capture.renderer && (rd ? t>=52 && t<=69 : (t>=66 && t<=82) || (t>=144 && t<=162)))
                    capture.record(w,v,g,actor,t,height);
                if(!engage && !controller && !rd && (t==81 || t==82 || t==98 || t==99))
                    check(g.health==(t<82?100:t<99?90:80),"Smuta first contact timing");
                if(!engage && !controller && rd && (t==45 || t==46 || t==54 || t==55))
                    check(g.health==(t<46?100:t<55?94:88),"RD first contact timing");
                if(engage && t==stop+31) {
                    check(g.weapon==1 && g.ammo[1]==499,"tap count");
                    if(rd) check(launches==1,"first launch count");
                    check(g.enemyHealth[actor]==(rd?0:54),"tap damage");
                }
            }
            check(wake==1 && attack==int(!rd || !engage),"enemy voice count");
            check(g.health>0 && (engage || g.health<100),"player hp");
            check(g.enemyHealth[actor]==(engage?0:hp) && (g.kills>0)==engage,"first foe");
            std::cout<<" wake "<<wake<<" attack "<<attack<<" kills "<<g.kills<<std::endl;
        }
        fire(true,true);
        fire(true,false);
        focus.window.event=SDL_WINDOWEVENT_FOCUS_LOST;
        send(focus);
        focus.window.event=SDL_WINDOWEVENT_FOCUS_GAINED;
        send(focus);
        pump();
        check(!input.sample(.016f,480).fire,"trigger retained across focus loss");
        const int second=SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,6,16,0);
        check(second>=0,"attach second controller");
        auto *otherPad=SDL_JoystickOpen(second);
        check(otherPad,"open second controller");
        pump();
        auto secondary=[&](SDL_GameControllerAxis a,int value) {
            check(SDL_JoystickSetVirtualAxis(otherPad,a,value)==0,"second axis");
            SDL_GameControllerUpdate();
            pump();
        };
        secondary(SDL_CONTROLLER_AXIS_LEFTX,5000);
        secondary(SDL_CONTROLLER_AXIS_LEFTY,-5000);
        auto diagonal=input.sample(.016f,480);
        check(diagonal.forward>0 && diagonal.right>0,"diagonal outside radial dead zone ignored");
        secondary(SDL_CONTROLLER_AXIS_LEFTX,0);
        secondary(SDL_CONTROLLER_AXIS_LEFTY,-30000);
        secondary(SDL_CONTROLLER_AXIS_RIGHTX,26000);
        auto switched=input.sample(.016f,480);
        check(switched.forward>.8f && switched.yawRate>0,"second controller ignored");
        axis(SDL_CONTROLLER_AXIS_LEFTX,1000);
        pump();
        check(input.sample(.016f,480).forward>.8f,"stick noise stole focus");
        usePad(true);
        switched=input.sample(.016f,480);
        check(switched.use && !switched.forward && !switched.yawRate,"button did not switch back");
        usePad(false);
        secondary(input.bindings.padFire,32767);
        secondary(input.bindings.padFire,-32768);
        switched=input.sample(.016f,480);
        check(switched.fire && switched.forward>.8f,"second controller trigger missed");
        SDL_Event tap{};
        tap.type=SDL_KEYDOWN;
        tap.key.windowID=id;
        tap.key.keysym.scancode=input.bindings.use;
        input.handle(tap);
        tap.type=SDL_KEYUP;
        input.handle(tap);
        SDL_JoystickClose(otherPad);
        check(SDL_JoystickDetachVirtual(second)==0,"detach second controller");
        pump();
        switched=input.sample(.016f,480);
        check(switched.use && !input.sample(.016f,480).use,"unplug lost a keyboard tap");
        check(!switched.fire && !switched.forward && !switched.yawRate,"stale input after unplug");
        axis(SDL_CONTROLLER_AXIS_LEFTX,0);
        fire(true,true);
        fire(true,false);
        pump();
        SDL_JoystickClose(pad);
        check(SDL_JoystickDetachVirtual(device)==0,"detach pad");
        pump();
        check(!input.sample(.016f,480).fire,"trigger retained after detach");
    }
    SDL_DestroyWindow(win);
    SDL_Quit();
}
