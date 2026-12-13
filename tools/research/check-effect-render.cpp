#include "scene.hpp"
#include "sprite-snapshot.hpp"
#include "gameplay.hpp"
#include "input.hpp"
#include "preferences.hpp"
#include "objects.hpp"
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
using namespace smutard;

static void captureTurn(const char *dir, bool rd, int api, const fs::path &out,
                        SDL_Window *window, float scale) {
    constexpr int width=640,height=480;
    // Two cells refer to the same actor. Kill it while facing away,
    // turn before the next tick, and compare with the scheduled display.
    auto w=World::load(dir,rd,rd?11:6,1);
    w.light.edge=5000;
    const auto sample=std::find_if(w.objects->items.begin(),w.objects->items.end(),[rd](const auto &a) {
        return a.kind==9 && a.symbol==(rd?76:150);
    });
    if (sample==w.objects->items.end()) throw std::runtime_error("Missing nonempty death frame");
    auto enemy=*sample;
    enemy.x=24.5f;
    enemy.y=20.5f;
    enemy.baseZ=0;
    enemy.health=1;
    enemy.moveStep=.00001f;
    enemy.wakeDistance=0;
    enemy.hidden=false;
    enemy.sightFlags=8;
    enemy.attackClip=-1;
    auto &set=*w.objects;
    set.items={enemy};
    set.drops[enemy.drop].clip=-1;
    set.initialEnemyAliases={{20*64+25,0}};
    set.sightBoundary.assign(w.cells.size(),0);
    set.traceLength=16;
    w.cells.assign(w.cells.size(),Cell{});
    w.doors={};
    const auto &death=set.clips.at(enemy.deathClip);
    for (int i=0;i<death.count;++i) set.durationMs[death.firstFrame+i]=55;
    auto &hit=set.projectiles[2];
    hit.damage=1;
    hit.singleStep=false;
    hit.step=12.f/512;
    hit.actorImpact=-1;
    Gameplay game(w);
    View camera{20.5f,20.5f,.5f,3.14159265f,0};
    game.shots.push_back({enemy.x,enemy.y,.1f,0,0,0,2});
    for (int t=0;t<32;++t) game.update(w,camera,{},.055f);
    if (game.active[0] || game.kills!=1 || !game.impacts.empty() || !game.shots.empty())
        throw std::runtime_error("Death did not finish");
    auto sprites=makeScene(w);
    sprites.dynamicStart=0;
    sprites.scale=scale;
    sprites.floor=sprites.ceiling=0xff000000;
    beginSprites(sprites);
    auto renderer=api ? opengl(window,sprites,api==2) : software(window,width,height);
    const int last=death.firstFrame+death.framesPerDirection-1;
    for (int step=0;step<5;++step) {
        camera.yaw=step==0 ? 3.14159265f : 0;
        if (step==2) game.update(w,camera,{},.055f);
        if (step==3) {
            camera.yaw=3.14159265f;
            game.update(w,camera,{},.055f);
            camera.yaw=0;
        }
        beginSprites(sprites);
        if (step==4) addBillboard(sprites,camera,height,last,enemy.x,enemy.y,0,enemy.unitsPerPixel);
        else addActors(sprites,camera,height,w,game);
        if (sprites.billboards.size()!=size_t(step!=0) ||
            (step && sprites.billboards.front().material!=sprites.spriteStart+last))
            throw std::runtime_error("Last frame changed during turn");
        auto name=std::string(rd?"rd":"smuta")+"-turn-"+std::to_string(api)+"-"+std::to_string(step)+".png";
        renderer->draw(sprites,camera,(out/name).string());
    }
}

static void capture(const char *dir, bool rd, int api, const fs::path &out) {
    auto w = World::load(dir,rd);
    const auto &objects = *w.objects;
    const auto &type = objects.projectiles[2];
    const auto &image = objects.frames.at(objects.clips.at(type.wallImpact).firstFrame);
    Scene scene{};
    scene.scale = rd ? 26.f/32 : 1;
    scene.lighting = &w.light;
    scene.floors = &w.floors;
    scene.floor = scene.ceiling = 0xff000000;
    scene.spriteStart = 1;
    scene.materials.push_back({1,1,{0xff000000},{},{0}});
    scene.materials.push_back({image.width,image.height,image.pixels,{}});
    if (w.light.indexed) scene.materials[1].indices = w.light.indices(image.pixels);
    const auto actor=std::find_if(objects.items.begin(),objects.items.end(),[](const auto &a) {
        return a.kind==9 && a.sightFlags==8 && a.attackClip>=0 && a.deathClip>=0;
    });
    if (actor==objects.items.end()) throw std::runtime_error("Missing test enemy");
    for (int id : {actor->clip,actor->attackClip,actor->deathClip}) {
        const auto &fl=objects.clips.at(id);
        const auto &frame=objects.frames.at(fl.firstFrame+fl.framesPerDirection/2);
        scene.materials.push_back({frame.width,frame.height,frame.pixels,{},w.light.indices(frame.pixels)});
    }
    for (auto index : {33,123,185})
        scene.materials.push_back({1,1,{index==33?0xff00ff00u:index==123?0xffff00ffu:0xffffffffu},
                                   {},{std::uint8_t(index)}});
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
        SDL_CreateWindow("projection",0,0,width,height,SDL_WINDOW_HIDDEN|(api ? SDL_WINDOW_OPENGL : 0)),
        SDL_DestroyWindow);
    if (!window) throw std::runtime_error(SDL_GetError());
    auto renderer = api ? opengl(window.get(),scene,api==2) : software(window.get(),width,height);
    for (int angle : {0,47,137,261}) {
        View view{20.5f,20.5f,1.f,angle*.01745329252f,angle==47 ? -37 : 43};
        const float cs=std::cos(view.yaw), sn=std::sin(view.yaw);
        for (int distance : {710,780,900}) {
            beginSprites(scene);
            auto vertex = [&](float side,float z) {
                return Vertex{view.x+cs*distance/512+sn*side,view.y+sn*distance/512-cs*side,z,0,0};
            };
            const auto a=vertex(-4,5),b=vertex(4,5),c=vertex(4,-3),d=vertex(-4,-3);
            scene.materials[0].triangles={a,b,c,a,c,d};
            addBillboard(scene,view,height,0,view.x+cs*792/512,view.y+sn*792/512,
                      view.z-image.height*type.pixelSize/2,type.pixelSize);
            const auto file = std::string(rd?"rd":"smuta")+"-"+std::to_string(api)+"-"+
                              std::to_string(angle)+"-"+std::to_string(distance)+".png";
            renderer->draw(scene,view,(out/file).string());
        }
    }
    // Fix the pose, move lighting boundaries through it. The original sprite
    // constructor subtracts 50 from depth before selecting the light level.
    View v{1,1,1,0,0};
    w.light.step=32;
    for (int frame : {1,2,3}) {
        for (int distance : {0,1,31,32,512,992}) {
            beginSprites(scene);
            w.light.edge=1230-distance;
            addBillboard(scene,v,height,frame,3.5f,1,0,actor->unitsPerPixel);
            auto file = std::string(rd?"rd":"smuta")+"-enemy-"+std::to_string(api)+"-"+
                        std::to_string(frame)+"-"+std::to_string(distance)+".png";
            renderer->draw(scene,v,(out/file).string());
        }
    }
    w.light.edge=5000;
    scene.materials[0].triangles.clear();
    for (int offset : {0,500,-500}) {
        for (int layers : {0,1,2}) {
            beginSprites(scene);
            for (int k=layers; k>=0; --k) {
                float distance=1024.f-200*k;
                addBillboard(scene,v,height,4+k,1+distance/512,1+offset/512.f,.5f,1,k>0);
            }
            scene.sortBillboards();
            if (scene.billboards.size()!=size_t(layers+1) || scene.billboards.front().material!=5)
                throw std::runtime_error("blend order");
            auto file=std::string(rd?"rd":"smuta")+"-blend-"+std::to_string(api)+"-"+
                      std::to_string(offset)+"-"+std::to_string(layers)+".png";
            renderer->draw(scene,v,(out/file).string());
        }
    }
    // Sweep both parities of a wall edge through the overlap. Strips let
    // one frame cover many different positions of the same straight edge.
    for (int order : {0,1}) for (int offset : {0,1}) for (int mask=-1;mask<4;++mask) {
        beginSprites(scene);
        for (int i=0;i<2;++i) {
            const bool far=(i^order)!=0;
            addBillboard(scene,v,height,far?2:1,far?3.5f:3.f,far?1.f:1.13f,
                         far?0.f:offset*.01f,actor->unitsPerPixel);
        }
        if (scene.billboards.size()!=2) throw std::runtime_error("Missing edge poses");
        const float focus=width*.4f*scene.scale;
        auto point=[&](int x,int y) {
            // Integer projection starts at centre minus one, rounds down,
            // and includes the end column. Keep clear of the rounding boundary.
            return Vertex{2.f,1.f+(width/2-x-1.25f)/focus,1.f+(height/2-y-1.25f)/focus,
                          0,0,-1.f/w.cellSide};
        };
        auto &tris=scene.materials[0].triangles;
        if (mask>=0) for (int p=mask%2;p<(mask<2?width:height);p+=(mask<2?4:8)) {
            const int l=mask<2?p:0, r=mask<2?p+1:width;
            // Each panel extends one row above and below its endpoints.
            const int t=mask<2?0:p+1, b=mask<2?height:p+2;
            auto a=point(l,t), c=point(r,b);
            tris.insert(tris.end(),{a,point(r,t),c,a,c,point(l,b)});
        }
        auto file=std::string(rd?"rd":"smuta")+"-edge-"+std::to_string(api)+"-"+
                  std::to_string(order)+"-"+std::to_string(offset)+"-"+std::to_string(mask)+".png";
        renderer->draw(scene,v,(out/file).string());
        if (!api && mask<0) writeSpriteSnapshot(scene,(out/file).replace_extension(".bin").string());
    }
    renderer.reset();
    // Encode the logical pixel index in RGB. A single misplaced source
    // column or row remains detectable even when the real HUD is transparent.
    Texture grid;
    grid.width=rd?640:320;
    grid.height=rd?480:200;
    for (int i=0;i<grid.width*grid.height;++i) grid.pixels.push_back(0xff000000u|i);
    Scene flat{};
    flat.lighting=&w.light;
    flat.floors=&w.floors;
    flat.overlay=&grid;
    ++flat.overlayRevision;
    for (auto size:resolutions) {
        decltype(window) test(SDL_CreateWindow("Overlay",0,0,size.w,size.h,
            SDL_WINDOW_HIDDEN|(api ? SDL_WINDOW_OPENGL : 0)),SDL_DestroyWindow);
        if (!test) throw std::runtime_error(SDL_GetError());
        auto backend=api?opengl(test.get(),flat,api==2):software(test.get(),size.w,size.h);
        auto file=std::string(rd?"rd":"smuta")+"-hud-"+std::to_string(api)+"-"+std::to_string(size.w)+".png";
        backend->draw(flat,View{},(out/file).string());
    }
    captureTurn(dir,rd,api,out,window.get(),scene.scale);
}

int main(int argc,char **argv) {
    if (argc!=3) return 2;
    if (SDL_Init(SDL_INIT_VIDEO)!=0) throw std::runtime_error(SDL_GetError());
    const fs::path out="research/evidence/effects/projection";
    fs::create_directories(out);
    for (int rd : {0,1})
        for (int api : {0,1,2}) capture(argv[rd+1],rd,api,out);
    SDL_Quit();
    std::cout << "420 captures in " << out << '\n';
}

