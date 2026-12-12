// Cross-check moving sprite frames with a blank backdrop to isolate projection,
// lighting and alpha from differences in the surrounding map geometry.
#include "../../src/scene.hpp"
#include "../../src/objects.hpp"
#include <iostream>
#include <fstream>
#include <set>
#include <tuple>
#include <cmath>

using namespace smutard;
namespace fs=std::filesystem;
constexpr int width=320,height=240;

struct Pose {
    int clipFrame, category, type;
    float scale;
    bool blend;
};

static std::vector<unsigned char> readRGB(const fs::path &file) {
    std::unique_ptr<SDL_Surface,decltype(&SDL_FreeSurface)> bmp(SDL_LoadBMP(file.string().c_str()),SDL_FreeSurface);
    if (!bmp || bmp->w!=width || bmp->h!=height) throw std::runtime_error("Missing or invalid capture");
    decltype(bmp) rgb(SDL_ConvertSurfaceFormat(bmp.get(),SDL_PIXELFORMAT_RGB24,0),SDL_FreeSurface);
    if (!rgb || rgb->pitch!=3*width) throw std::runtime_error("Invalid RGB surface");
    auto p=static_cast<unsigned char *>(rgb->pixels);
    return {p,p+3*width*height};
}

static void saveRaster(std::ofstream &out, const Scene &scene, const Pose &pose,
                       const std::vector<unsigned char> &pixels, int level, int difficulty) {
    const auto &b=scene.billboards.at(0);
    const auto &m=scene.materials[b.material];
    int start=0, end=height;
    auto blank=[&](int row) {
        auto p=pixels.begin()+row*3*width;
        return std::all_of(p,p+3*width,[](auto c){return !c;});
    };
    while (start<end && blank(start)) ++start;
    while (end>start && blank(end-1)) --end;
    int header[]={level,difficulty,pose.category,pose.type,pose.clipFrame,m.width,m.height,
                  b.rect.x,b.rect.y,b.rect.w,b.rect.h,int(b.depth*512),scene.lighting->edge,
                  scene.lighting->step,b.blend,start,end};
    out.write(reinterpret_cast<char*>(header),sizeof(header));
    if (scene.lighting->indexed) out.write(reinterpret_cast<const char*>(m.indices.data()),m.indices.size());
    else for (auto p:m.pixels) {
        uint16_t color=(((p>>16&255)*31+127)/255<<11) | (((p>>8&255)*63+127)/255<<5) | ((p&255)*31+127)/255;
        out.write(reinterpret_cast<char*>(&color),sizeof(color));
    }
    out.write(reinterpret_cast<const char*>(pixels.data()+start*width*3),(end-start)*width*3);
    if (!out) throw std::runtime_error("Cannot write sprite reference");
}

static void check(const char *dir, bool rd,const fs::path &out, bool native, bool shade) {
    std::ofstream dump;
    if (native) dump.open(out/((rd?std::string("rd"):"smuta")+(shade?"-shade.bin":".bin")),std::ios::binary);
    std::set<std::tuple<int,int,int,int,bool,float,uint64_t>> seen;
    std::set<int> types;
    int counts[6]={}, blank=0, transparent=0, recovered=0, mismatches=0;
    for (int d=1;d<=(rd?1:3);++d) for (int level=1;level<=(rd?11:10);++level) {
        auto world=World::load(dir,rd,level,d);
        const auto &objects=*world.objects;
        Scene scene{};
        scene.scale=rd?26.f/32:1;
        scene.lighting=&world.light;
        scene.floors=&world.floors;
        scene.floor=scene.ceiling=0xff000000;
        scene.spriteStart=1;
        scene.materials.push_back({1,1,{0xff000000},{},{0}});
        world.light.edge=5000;
        std::vector<Pose> poses;
        std::set<std::tuple<int,int,int,float,bool>> clips;
        auto add=[&](int clip,int category,int type,float scale,bool blend=false) {
            if (clip<0 || !clips.emplace(clip,category,type,scale,blend).second) return;
            auto fl=objects.clips.at(clip);
            for (int i=0;i<fl.count;++i) {
                const auto &image=objects.frames.at(fl.firstFrame+i);
                uint64_t hash=14695981039346656037ull;
                for (auto color:image.pixels) hash=(hash^color)*1099511628211ull;
                if (!seen.emplace(category,type,image.width,image.height,blend,scale,hash).second) continue;
                poses.push_back({i,category,type,scale,blend});
                ++counts[category];
                scene.materials.push_back({image.width,image.height,image.pixels,{},world.light.indices(image.pixels)});
            }
        };
        for (int id=1;id<=9;++id) {
            const auto &p=objects.projectiles[id];
            if (p.clip>=0) types.insert(id);
            add(p.clip,0,id,p.pixelSize);
            add(p.actorImpact,1,id,p.pixelSize);
            add(p.wallImpact,2,id,p.pixelSize);
        }
        for (const auto &a:objects.items) if (a.kind==9) {
            add(a.clip,3,0,a.unitsPerPixel,a.sightFlags&1);
            add(a.attackClip,4,0,a.unitsPerPixel,a.sightFlags&1);
            add(a.deathClip,5,0,a.unitsPerPixel,a.sightFlags&1);
        }
        if (poses.empty()) continue;
        std::vector<std::vector<unsigned char>> reference;
        std::vector<size_t> closeUps;
        for (int api:{0,1,2}) {
            if (api && native) break;
            SDL_GL_ResetAttributes();
            if (api) {
                SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,2);
                SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,api==2?0:1);
                SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,api==2?SDL_GL_CONTEXT_PROFILE_ES:0);
                SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE,24);
                SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE,8);
            }
            std::unique_ptr<SDL_Window,decltype(&SDL_DestroyWindow)> window(
                SDL_CreateWindow("Sprites",0,0,width,height,SDL_WINDOW_HIDDEN|(api?SDL_WINDOW_OPENGL:0)),SDL_DestroyWindow);
            if (!window) throw std::runtime_error(SDL_GetError());
            beginSprites(scene);
            auto renderer=api?opengl(window.get(),scene,api==2):software(window.get(),width,height);
            const auto file=out/("sprite-"+std::to_string(api)+".bmp");
            auto capture=[&](const View &v) {
                for (int attempt=0;;++attempt) {
                    try {
                        renderer->draw(scene,v,file.string());
                        return readRGB(file);
                    } catch (const std::runtime_error &error) {
                        // A file scanner can briefly lock the previous BMP on Windows.
                        if (attempt>=4 || std::string(error.what()).find("Couldn't open ")!=0) throw;
                        SDL_Delay(25);
                    }
                }
            };
            for (size_t j=0;j<poses.size();++j) {
                auto p=poses[j];
                const auto &image=scene.materials[j+1];
                const float t=p.clipFrame*.17f;
                View v{20.5f,20.5f,1.f,t,int(j%35)-17};
                const float cs=std::cos(t),sn=std::sin(t);
                const float dist=1.5f+.09f*(j%12),side=.65f*std::sin(2*t);
                if (shade) {
                    // Set the near light boundary relative to the projected
                    // depth. Avoid the fully invisible RD band.
                    world.light.step=16;
                    world.light.edge=int(std::lround(dist*world.cellSide))-50-int(j%(rd?31:32))*16-8;
                }
                beginSprites(scene);
                addBillboard(scene,v,height,int(j),v.x+dist*cs+side*sn,v.y+dist*sn-side*cs,
                             v.z-image.height*p.scale/2,p.scale,p.blend);
                auto pixels=capture(v);
                if (!api) {
                    if (native) saveRaster(dump,scene,p,pixels,level,d);
                    if (shade) continue;
                    if (std::all_of(pixels.begin(),pixels.end(),[](auto c){return !c;})) {
                        ++blank;
                        if (std::none_of(image.pixels.begin(),image.pixels.end(),[](auto c){return c>>24;}))
                            ++transparent;
                        else closeUps.push_back(j);
                    }
                    reference.push_back(std::move(pixels));
                } else if (reference[j]!=pixels) {
                    if (++mismatches<10) std::cerr << "difference " << rd << ' ' << level << '-' << d
                        << " category " << p.category << " type " << p.type << " phase " << p.clipFrame
                        << " index " << j << " api " << api << '\n';
                }
            }
            // Sparse sparks may land between adjacent samples at a distance.
            // Move the camera closer without changing the source sprite scale.
            for (size_t i=0;i<closeUps.size();++i) {
                const auto j=closeUps[i];
                const auto &image=scene.materials[j+1];
                auto p=poses[j];
                View v{20.5f,20.5f,1.f,0,0};
                beginSprites(scene);
                addBillboard(scene,v,height,int(j),v.x+.5f,v.y,
                             v.z-image.height*p.scale/2,p.scale,p.blend);
                auto pixels=capture(v);
                if (!api) {
                    if (native) saveRaster(dump,scene,p,pixels,level,d);
                    if (std::any_of(pixels.begin(),pixels.end(),[](auto c){return c!=0;})) ++recovered;
                    else std::cerr << "still blank type " << p.type << " frame " << p.clipFrame
                                   << " pixels " << std::count_if(image.pixels.begin(),image.pixels.end(),
                                         [](auto c){return c>>24;}) << " scale " << p.scale << '\n';
                    reference.push_back(std::move(pixels));
                } else if (pixels!=reference[poses.size()+i]) ++mismatches;
            }
        }
        std::cout << level << '-' << d << " poses " << poses.size() << std::endl;
    }
    std::cout << dir << " types";
    for (auto id:types) std::cout << ' ' << id;
    std::cout << " frames";
    for (int n:counts) std::cout << ' ' << n;
    std::cout << " blank " << blank << " transparent " << transparent << " visible close " << recovered
              << " mismatches " << mismatches << std::endl;
    const std::set<int> expected=rd?std::set<int>{1,2,3,4,5,6,7,8,9}:std::set<int>{1,2,3,4,5,6,8,9};
    if (mismatches || blank!=transparent+recovered || types!=expected ||
        std::any_of(std::begin(counts),std::end(counts),[](int n){return !n;}))
        throw std::runtime_error("Invalid sprite matrix");
}
int main(int argc,char **argv) {
    const bool shade=argc==4 && std::string(argv[3])=="--shade";
    const bool native=shade || (argc==4 && std::string(argv[3])=="--native");
    if (argc!=3 && !native) return 2;
    try {
        if (SDL_Init(SDL_INIT_VIDEO)!=0) throw std::runtime_error(SDL_GetError());
        const fs::path out="research/evidence/effects/motion";
        fs::create_directories(out);
        for (bool rd:{false,true}) check(argv[rd+1],rd,out,native,shade);
        SDL_Quit();
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
