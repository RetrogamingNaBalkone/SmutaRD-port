#include "gameplay.hpp"
#include "scene.hpp"
#include "input.hpp"
#include "frontend.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace smutard;
namespace fs=std::filesystem;

static void encounter(const char *dir, bool rd, int side, int walk, int ticks, bool capture, int idle=48) {
    auto w=World::load(dir,rd,1,1);
    // Keep the isolated --attack-cycle fixture tied to installed animation data.
    bool checked = false;
    for (const auto &actor : w.objects->items) {
        if (actor.kind != 9 || actor.symbol != (rd ? 63 : 218)) continue;
        const auto &clip = w.objects->clips.at(actor.attackClip);
        const auto timings = rd ? std::vector<int>(10,40) : std::vector<int>{70,70,150,70,70,200};
        if (clip.framesPerDirection != int(timings.size()))
            throw std::runtime_error("Unexpected attack length");
        for (int i = 0; i < clip.count; ++i)
            if (w.objects->durationMs.at(clip.firstFrame + i) != timings[i % timings.size()])
                throw std::runtime_error("Unexpected attack timing");
        checked = true;
    }
    if (!checked) throw std::runtime_error("Missing first enemy");
    View camera=spawnView(w);
    Gameplay g(w);
    const int height=rd?480:768, width=height*4/3;
    auto scene=makeScene(w);
    scene.scale=rd?26.f/32:1.f;
    auto sight=w.frontend->scaledSight(width,height,scene.scale);
    fs::path out=fs::path("research/evidence/first-fight")/(rd?"rd":"smuta")/
        (std::to_string(side)+"-"+std::to_string(walk)+"-"+std::to_string(idle));
    fs::create_directories(out);
    std::ofstream log(out/"ticks.txt");
    std::unique_ptr<SDL_Window,decltype(&SDL_DestroyWindow)> window(
      SDL_CreateWindow("first encounter",0,0,width,height,SDL_WINDOW_HIDDEN),SDL_DestroyWindow);
    if (!window) throw std::runtime_error(SDL_GetError());
    auto renderer=software(window.get(),width,height);
    for(int t=-idle;t<ticks;++t) {
        InputFrame in{};
        in.keyboardMovement=true;
        if(t>=0 && t<std::abs(side)) in.right=side>0?1:-1;
        if(t>=std::abs(side) && t<std::abs(side)+walk) in.forward=1;
        int hp=g.health;
        g.playFrame(w,camera,in,.055f,height,false);
        log<<t<<" "<<camera.x<<" "<<camera.y<<" "<<camera.z<<" "<<g.health<<" "<<g.damageFlash();
        for (auto &p:g.cellPoses) if(g.actors[p.actor].kind==9)
            log<<" actor "<<int(g.actors[p.actor].symbol)<<" "<<p.frame<<" "<<p.x<<" "<<p.y<<" "<<g.actors[p.actor].yawDegrees;
        for (const auto &a:g.actors) if (a.kind==9 && (rd ? a.symbol==62 || a.symbol==63 : a.symbol==218))
            log<<" state "<<int(a.symbol)<<" "<<std::lround(512*a.x)<<" "<<std::lround(512*a.y)<<" "<<a.yawDegrees;
        for (auto &sound:g.soundEvents) log<<" sound "<<sound.name<<" "<<sound.source.id<<" "<<sound.action;
        log<<"\n";
        if (hp!=g.health || !g.soundEvents.empty() || t%25==0) {
            std::cout<<rd<<" "<<t<<" "<<camera.x<<","<<camera.y<<" HP "<<g.health;
            for (auto &sound:g.soundEvents) std::cout<<" "<<sound.name<<"@"<<sound.source.id;
            std::cout<<"\n";
        }
        if (capture && t>=-1) {
            beginSprites(scene);
            addDoors(scene,w);
            addActors(scene,camera,height,w,g);
            scene.sortBillboards();
            updateHand(scene,*w.objects,height,g.hudFrame,g.hudShift,g.hudOffsets);
            auto layer=w.frontend->hud(g.health,g.ammo[g.weapon],width,height,g.notice);
            scene.overlay=&layer;
            ++scene.overlayRevision;
            scene.damageFlash=g.damageFlash();
            scene.sight=sight.pixels.empty()?nullptr:&sight;
            renderer->draw(scene,camera,(out/(std::to_string(t)+".bmp")).string());
        }
    }
}

static void firstRing(const char *dir) {
    auto world=World::load(dir,false,1,1);
    auto camera=spawnView(world);
    Gameplay game(world);
    const auto &set=*world.objects;
    for (int tick=-77;tick<=101;++tick) {
        InputFrame input{};
        input.keyboardMovement=true;
        input.right=tick>=0 && tick<11;
        input.forward=tick>=11 && tick<44;
        game.playFrame(world,camera,input,.055f,768,false);
        if (tick<68) continue;
        for (const auto &shot:game.shotEvents) {
            if (shot.owner<0 || game.actors.at(shot.owner).symbol!=218)
                throw std::runtime_error("Unexpected source during first two attacks");
            const auto &type=set.projectiles.at(shot.type);
            constexpr double degree=3.14159265359/180.;
            auto units=[](float v){return std::lround(512*v);};
            const auto &tile=world.cells.at(int(camera.y)*world.width+int(camera.x));
            std::cout<<"contact "<<units(camera.x)<<" "<<units(camera.y)<<" "<<units(camera.z)
                     <<" "<<units(tile.floor)<<" "<<units(tile.ceiling)
                     <<" "<<units(shot.x)<<" "<<units(shot.y)<<" "<<units(shot.z)
                     <<" "<<std::lround(std::atan2(shot.dy,shot.dx)/degree)-90
                     <<" "<<std::lround(std::asin(shot.dz)/degree)<<" "<<units(type.step)<<" "<<shot.damage<<"\n";
            std::cout<<"launch "<<tick<<" "<<shot.flightId<<" "<<shot.delayMs<<" "<<type.singleStep;
            for (int id:{type.clip,type.actorImpact}) {
                const auto &clip=set.clips.at(id);
                std::cout<<" "<<clip.framesPerDirection;
                for(int i=0;i<clip.framesPerDirection;++i) std::cout<<" "<<set.durationMs.at(clip.firstFrame+i);
            }
            std::cout<<"\n";
        }
        int pose=-1;
        for (const auto &p:game.cellPoses) if (game.actors.at(p.actor).symbol==218) pose=p.frame;
        std::cout<<"tick "<<tick<<" "<<pose<<" "<<game.health<<" "<<game.damageFlash();
        if (!game.impacts.empty()) {
            const auto &effect=game.impacts.front();
            std::cout<<" "<<effect.flightId<<" "<<effect.phase<<" "<<effect.delayMs
                     <<" "<<std::lround(effect.x*512)<<" "<<std::lround(effect.y*512)<<" "<<std::lround(effect.z*512);
        }
        std::cout<<"\n";
    }
}

int main(int argc,char **argv) {
    if (argc==3 && std::string(argv[1])=="--first-ring") {
        firstRing(argv[2]);
        return 0;
    }
    if (argc==4 && std::string(argv[3])=="--headings") {
        for (int rd : {0,1}) for(int d=1;d<=(rd?1:3);++d) for(int l=1;l<=10+rd;++l) {
            auto w=World::load(argv[rd+1],rd,l,d);
            for (const auto &a:w.objects->items) if (a.kind==9)
                std::cout<<rd<<" "<<l<<" "<<d<<" "<<int(a.symbol)<<" "<<a.patrolTicks<<" "<<a.yawDegrees<<"\n";
        }
        return 0;
    }
    if (SDL_Init(SDL_INIT_VIDEO)!=0) throw std::runtime_error(SDL_GetError());
    if (argc==3) for(bool rd:{false,true}) encounter(argv[1+rd],rd,0,80,150,false);
    else if (argc==7 || argc==8) encounter(argv[1],std::stoi(argv[2]),std::stoi(argv[3]),std::stoi(argv[4]),
                                 std::stoi(argv[5]),std::stoi(argv[6]),argc==8?std::stoi(argv[7]):48);
    else return 2;
    SDL_Quit();
}
