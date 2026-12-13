#include "scene.hpp"
#include "gameplay.hpp"
#include "input.hpp"
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
using namespace smutard;

static void walk(const char *dir, bool rd, int hz, SDL_Window *window, const fs::path &out) {
    auto world = World::load(dir,rd,1,1);
    auto view = spawnView(world);
    Gameplay game(world);
    auto scene = makeScene(world);
    auto renderer = opengl(window,scene,false);
    InputFrame c{};
    c.forward=1;
    c.keyboardMovement=true;
    std::vector<unsigned char> image, previousImage;
    renderer->captureRGB = &image;
    int stalls=0, frames=0;
    View previous=view, raw=view;
    for (int k=1; k*1000 <= 400*hz; ++k) {
        game.playFrame(world,view,c,1.f/hz,480,false);
        const auto display=game.renderView(world,view);
        if (k*1000 >= 200*hz) {
            if (view.x==raw.x && view.y==raw.y) ++stalls;
            const float distance=std::hypot(display.x-previous.x,display.y-previous.y)*world.cellSide;
            const float dz=(display.z-previous.z)*world.cellSide;
            if (distance<1000.f/hz || distance>2100.f/hz || std::abs(dz-20000.f/(55*hz))>.03f)
                throw std::runtime_error("Uneven movement at frame "+std::to_string(k));
            const auto path=out/((rd?"rd-":"smuta-")+std::to_string(hz)+"-"+std::to_string(k)+".png");
            // Draw geometry only, so animated actors cannot mask a repeated floor.
            renderer->draw(scene,display,out.empty() ? "" : path.string());
            if (image.size()!=640*480*3 || (!previousImage.empty() &&
                std::equal(image.begin()+370*640*3,image.begin()+460*640*3,previousImage.begin()+370*640*3)))
                throw std::runtime_error("Repeated or missing floor");
            previousImage=image;
            ++frames;
        }
        raw=view;
        previous=display;
    }
    if (!stalls) throw std::runtime_error("Missing control case");
    std::cout << (rd?"RD ":"Smuta ") << hz << " Hz: " << stalls << " raw stops, 0 displayed in " << frames << " frames\n";
}

static void stairs(const char *dir, int hz, SDL_Window *window, bool run) {
    auto world = World::load(dir,false,2,1);
    auto view = spawnView(world);
    Gameplay game(world);
    InputFrame input{};
    input.forward = 1;
    input.run = run;
    input.keyboardMovement = true;
    View previous = view;
    float peak = 0, rawPeak = 0, lag = 0;
    for (int k = 1; k <= (run ? 3 : 5)*hz/2; ++k) {
        const float z = view.z;
        game.playFrame(world,view,input,1.f/hz,480,false);
        const auto display = game.renderView(world,view);
        if (k > hz/2) {
            peak = std::max(peak, std::abs(display.z-previous.z)*world.cellSide);
            rawPeak = std::max(rawPeak, std::abs(view.z-z)*world.cellSide);
        }
        previous = display;
    }
    if (view.y < 42 || rawPeak < 70)
        throw std::runtime_error("Missed descent on Smuta 2");
    input.forward = -1;
    for (int k = 1; k <= 3*hz; ++k) {
        game.playFrame(world,view,input,1.f/hz,480,false);
        const auto display = game.renderView(world,view);
        peak = std::max(peak, std::abs(display.z-previous.z)*world.cellSide);
        lag = std::max(lag, std::abs(display.z-view.z)*world.cellSide);
        previous = display;
    }
    std::cout << hz << (run ? " Hz run" : " Hz walk") << " peak " << peak << " lag " << lag << std::endl;
    // At most one stair plus the current 20-unit bob can still be outstanding.
    if (view.y > 35 || peak*hz > (run ? 50 : 32)*3000.f/55+1 || lag > 276.01f)
        throw std::runtime_error("Uneven movement on Smuta 2 stairs at " + std::to_string(hz));
    if (hz == 60 && !run) {
        auto scene = makeScene(world);
        auto gl = opengl(window,scene,false);
        gl->draw(scene,previous,"");
        std::cout << "GL VSync " << gl->vsync << "\n";
        gl.reset();
        auto win = SDL_CreateWindow("CPU",0,0,640,480,SDL_WINDOW_HIDDEN);
        if (!win) throw std::runtime_error(SDL_GetError());
        auto cpu = software(win);
        cpu->draw(scene,previous,"");
        std::cout << "Software VSync " << cpu->vsync << "\n";
        cpu.reset();
        SDL_DestroyWindow(win);
    }
}

int main(int argc,char **argv) {
    if (argc!=3 && argc!=4) return 2;
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO)<0) throw std::runtime_error(SDL_GetError());
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE,24);
    auto window=SDL_CreateWindow("Walk",0,0,640,480,SDL_WINDOW_HIDDEN|SDL_WINDOW_OPENGL);
    if (!window) throw std::runtime_error(SDL_GetError());
    const fs::path out=argc==4 ? fs::path(argv[3]) : fs::path();
    if (!out.empty()) fs::create_directories(out);
    for (int hz:{60,120,144})
        for (int i:{1,2}) walk(argv[i],i==2,hz,window,out);
    for (int hz : {50,60,75,90,120,144,165,240})
        for (bool run : {false,true}) stairs(argv[1],hz,window,run);
    SDL_DestroyWindow(window);
    SDL_Quit();
}
