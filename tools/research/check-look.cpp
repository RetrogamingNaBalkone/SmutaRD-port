#include "scene.hpp"
#include "input.hpp"
#include <iostream>
#include <cstring>
using namespace smutard;

static void checkMotion(SDL_Window *window) {
    Input input(window);
    SDL_Event e{};
    e.type=SDL_WINDOWEVENT;
    e.window.windowID=SDL_GetWindowID(window);
    e.window.event=SDL_WINDOWEVENT_FOCUS_GAINED;
    input.handle(e);
    auto sample=[&](int x,int y,float dt=.016f) {
        SDL_Event m{};
        m.type=SDL_MOUSEMOTION;
        m.motion.windowID=SDL_GetWindowID(window);
        m.motion.xrel=x;
        m.motion.yrel=y;
        input.handle(m);
        return input.sample(dt,960);
    };
    double turn=0;
    int last=0;
    for (int i=0;i<60;++i) {
        auto f=sample(i%2?-1:1,i%2?0:-4);
        turn+=f.yawDelta;
        if (f.yawDelta!=0 || f.horizon-last<2 || f.horizon-last>3)
            throw std::runtime_error("uneven mouse motion");
        last=f.horizon;
    }
    auto stop=sample(0,0);
    if (std::abs(turn+stop.yawDelta)>1e-7 || stop.horizon!=173 || sample(0,0).yawDelta)
        throw std::runtime_error("motion lost");
    input.centerView();
    for (float dt:{.008f,.016f,.055f}) for (int sign:{-1,1}) {
        input.centerView();
        for (int x:{1,0,0,-1,0,1,0,-1,1}) {
            if (sample(sign*x,sign*4,dt).yawDelta)
                throw std::runtime_error("lateral wobble");
        }
        if (sample(0,0,dt).yawDelta || sample(0,0,dt).yawDelta)
            throw std::runtime_error("delayed wobble");
        for (int y:{0,1,4}) {
            input.centerView();
            double sum=0;
            for (int i=0;i<12;++i) sum+=sample(sign,sign*y,dt).yawDelta;
            sum+=sample(0,0,dt).yawDelta;
            if (std::abs(sum-sign*(y==4?11:12)*.0025)>1e-7)
                throw std::runtime_error("sustained turn");
        }
    }
    input.centerView();
    auto flick=sample(100,0);
    if (flick.yawDelta<.244f || std::abs(flick.yawDelta+sample(0,0).yawDelta-.25f)>1e-6)
        throw std::runtime_error("fast turn");
    sample(1,1);
    input.clearHeld();
    auto cleared=sample(0,0);
    if (cleared.yawDelta || cleared.horizon!=-1 || sample(0,-10,.055f).horizon!=14)
        throw std::runtime_error("reset or slow frame");
    input.centerView();
    SDL_Event k{};
    k.type=SDL_KEYDOWN;
    k.key.windowID=SDL_GetWindowID(window);
    k.key.keysym.scancode=input.bindings.lookUp;
    input.handle(k);
    // At 960 pixels, 13 mouse counts equal 30 ms of keyboard look.
    auto key=sample(0,0,.030f);
    input.clearHeld();
    input.centerView();
    sample(0,-13);
    auto mouse=sample(0,0);
    if (key.horizon!=19 || mouse.horizon!=key.horizon || mouse.aimHalfDegrees!=key.aimHalfDegrees ||
        key.yawDelta || mouse.yawDelta)
        throw std::runtime_error("keyboard and mouse mismatch");
    std::cout<<"SDL motion OK"<<std::endl;
}

int main(int argc,char **argv) try {
    if (argc!=3 || SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER)) throw std::runtime_error(SDL_GetError());
    constexpr int w=1280,h=960;
    for (int api:{0,1,2}) for (bool rd:{false,true}) {
        auto world=World::load(argv[1+rd],rd);
        Scene scene=makeScene(world);
        scene.scale=rd ? 26.f/32 : 1;
        auto camera=spawnView(world);
        SDL_GL_ResetAttributes();
        if (api) {
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,2);
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,api==2?0:1);
            SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,api==2?SDL_GL_CONTEXT_PROFILE_ES:0);
            SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE,24);
            SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE,8);
        }
        std::unique_ptr<SDL_Window,decltype(&SDL_DestroyWindow)> win(
            SDL_CreateWindow("look",0,0,w,h,SDL_WINDOW_HIDDEN|(api?SDL_WINDOW_OPENGL:0)),SDL_DestroyWindow);
        if (!win) throw std::runtime_error(SDL_GetError());
        if (!api && !rd) checkMotion(win.get());
        auto renderer=api?opengl(win.get(),scene,api==2):software(win.get(),w,h);
        std::vector<unsigned char> base,rgb;
        renderer->captureRGB=&rgb;
        for (int angle:{0,33}) {
            float yaw=spawnView(world).yaw+angle*.01745329252f;
            std::cout<<"api "<<api<<" rd "<<rd<<" angle "<<angle<<" changed pixels";
            // Reference, vertical shifts, then one horizontal mouse count.
            for (int offset:{0,1,2,3,4,10,-1,-2,0}) {
                camera.yaw=yaw+(!offset && !base.empty() ? .0025f : 0);
                camera.horizon=offset;
                renderer->draw(scene,camera,"");
                if (rgb.size()!=w*h*3) throw std::runtime_error("capture");
                if (base.empty()) { base=rgb; continue; }
                int changed=0;
                for (int y=600;y<840;y++) for (int x=160;x<1120;x++) {
                    int i=(y*w+x)*3;
                    changed+=std::memcmp(&base[i],&rgb[i+scene.horizonOffset(offset)*w*3],3)!=0;
                }
                std::cout<<" "<<changed;
            }
            base.clear();
            std::cout<<std::endl;
        }
    }
    SDL_Quit();
} catch(const std::exception &e) { std::cerr<<e.what()<<std::endl; return 1; }
