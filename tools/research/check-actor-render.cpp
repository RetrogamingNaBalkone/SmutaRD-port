#include "scene.hpp"
#include "gameplay.hpp"
#include "input.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace fs=std::filesystem;
using namespace smutard;

static void check(const char *dir, bool rd, int api, const fs::path &root) {
    auto w=World::load(dir,rd,rd?3:8,1);
    Gameplay game(w);
    const auto &set=*w.objects;
    auto it=std::find_if(game.actors.begin(),game.actors.end(),[&](const auto &a) {
        return a.kind==9 && a.symbol==(rd?86:235) && a.sightFlags==1;
    });
    if (it==game.actors.end()) throw std::runtime_error("Missing actor");
    const auto actor=*it;
    const auto n=size_t(it-game.actors.begin());
    const auto &death=set.clips.at(actor.deathClip);
    auto scene=makeScene(w);
    scene.scale=rd?26.f/32:1;
    const int width=640,height=480;
    SDL_GL_ResetAttributes();
    if (api) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,2);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,api==2 ? 0 : 1);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,api==2 ? SDL_GL_CONTEXT_PROFILE_ES : 0);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE,24);
        SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE,8);
    }
    std::unique_ptr<SDL_Window,decltype(&SDL_DestroyWindow)> window(
        SDL_CreateWindow("actor",0,0,width,height,SDL_WINDOW_HIDDEN|(api ? SDL_WINDOW_OPENGL : 0)),
        SDL_DestroyWindow);
    if (!window) throw std::runtime_error(SDL_GetError());
    auto renderer=api ? opengl(window.get(),scene,api==2) : software(window.get(),width,height);
    const auto prefix=(root/(rd?"rd":"smuta")).string();
    auto file=prefix+"-"+std::to_string(api);
    View view{actor.x-1.25f,actor.y,actor.baseZ+.6f,0,0};
    if (!rd) view={actor.x,actor.y-1.25f,actor.baseZ+.85f,1.570796327f,0};
    beginSprites(scene);
    addDoors(scene,w);
    renderer->draw(scene,view,file+"-base.png");
    if (rd) {
        // Enclosed chamber on RD 3. A change of clear colour must be invisible.
        const auto top=scene.ceiling, bottom=scene.floor;
        for (int i=-4; i<=4; ++i) {
            auto probe=view;
            probe.yaw+=i*.025f;
            probe.z+=i*.015625f;
            auto path=file+"-seam-"+std::to_string(i);
            scene.ceiling=scene.floor=0xffff00ff;
            renderer->draw(scene,probe,path+"-a.png");
            scene.ceiling=scene.floor=0xff00ff00;
            renderer->draw(scene,probe,path+"-b.png");
        }
        scene.ceiling=top;
        scene.floor=bottom;
    }
    int last=-1,frames=0;
    auto isolated=makeScene(w);
    isolated.scale=scene.scale;
    isolated.floor=isolated.ceiling=0xff000000;
    isolated.spriteStart=0;
    isolated.dynamicStart=0;
    isolated.materials.erase(isolated.materials.begin(),isolated.materials.begin()+scene.spriteStart);
    std::unique_ptr<SDL_Window,decltype(&SDL_DestroyWindow)> second(
        SDL_CreateWindow("solo",0,0,width,height,SDL_WINDOW_HIDDEN|(api ? SDL_WINDOW_OPENGL : 0)),
        SDL_DestroyWindow);
    if (!second) throw std::runtime_error(SDL_GetError());
    auto mainContext=SDL_GL_GetCurrentContext();
    auto solo=api ? opengl(second.get(),isolated,api==2) : software(second.get(),width,height);
    auto soloContext=SDL_GL_GetCurrentContext();
    for (int tick=0;tick<256;++tick) {
        const auto pose=std::find_if(game.cellPoses.begin(),game.cellPoses.end(),
            [n](const auto &p){ return p.actor==int(n); });
        if (tick && pose==game.cellPoses.end()) break;
        if (tick && game.active[n] && pose->frame==death.firstFrame+death.count-1)
            throw std::runtime_error("Final image retained in active layer");
        const int frame=tick ? pose->frame : game.spriteFrame[n];
        if (!game.active[n] && frame!=death.firstFrame+death.count-1)
            throw std::runtime_error("Missing last death image");
        if (frame!=last) {
            if (tick && (frame<death.firstFrame || frame>=death.firstFrame+death.count))
                throw std::runtime_error("Expected death sprite");
            last=frame;
            beginSprites(scene);
            addDoors(scene,w);
            const auto &a=game.actors[n];
            addBillboard(scene,view,height,frame,a.x,a.y,a.baseZ,a.unitsPerPixel,a.sightFlags&1);
            scene.sortBillboards();
            if (!scene.hasBlends) throw std::runtime_error("Expected blended sprite");
            auto suffix="-"+std::to_string(frames++);
            if (api) SDL_GL_MakeCurrent(window.get(),mainContext);
            renderer->draw(scene,view,file+suffix+".png");
            // Repeat over black, retaining the actual clip, light and camera.
            beginSprites(isolated);
            addBillboard(isolated,view,height,frame,a.x,a.y,a.baseZ,a.unitsPerPixel,true);
            if (api) SDL_GL_MakeCurrent(second.get(),soloContext);
            solo->draw(isolated,view,file+suffix+"-solo.png");
            if (!api) {
                const auto &b=scene.billboards.at(0);
                const auto &m=scene.materials[b.material];
                auto r=b.rect;
                std::ofstream out(prefix+suffix+".bin",std::ios::binary);
                int header[]={m.width,m.height,r.x,r.y,r.w,r.h,int(b.depth*512),
                              w.light.edge,w.light.step,tick,frame};
                out.write(reinterpret_cast<char*>(header),sizeof(header));
                for (size_t j=0;j<m.pixels.size();++j) {
                    auto p=m.pixels[j];
                    unsigned short raw=rd ? (((p>>16&255)*31+127)/255<<11 |
                        ((p>>8&255)*63+127)/255<<5 | ((p&255)*31+127)/255) : m.indices[j];
                    out.write(reinterpret_cast<char*>(&raw),1+rd);
                }
            }
        }
        if (!tick) {
            auto shot=std::find_if(set.projectiles.begin(),set.projectiles.end(),
                [](const auto &p){return p.clip>=0 && p.damage && !p.singleStep;});
            if (shot==set.projectiles.end()) throw std::runtime_error("No projectile");
            game.enemyHealth[n]=1;
            game.shots.push_back({actor.x,actor.y,actor.baseZ+.01f,0,0,0,int(shot-set.projectiles.begin())});
        }
        game.update(w,view,{},.055f);
    }
    if (game.active[n] || game.spriteFrame[n]!=-1 || frames!=10) throw std::runtime_error("Death transition");
    std::cout << rd << " api " << api << " frames " << frames << " removed\n";
}
int main(int argc,char **argv) {
    if (argc!=3) return 2;
    if (SDL_Init(SDL_INIT_VIDEO)!=0) throw std::runtime_error(SDL_GetError());
    fs::path root="research/evidence/effects/actors";
    fs::create_directories(root);
    for (int rd : {0,1}) for (int api : {0,1,2}) check(argv[rd+1],rd,api,root);
    SDL_Quit();
}
