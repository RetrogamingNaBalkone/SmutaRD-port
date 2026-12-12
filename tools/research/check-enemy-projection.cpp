#include "scene.hpp"
#include "objects.hpp"
#include <iostream>
#include <set>
#include <tuple>

using namespace smutard;

int main(int argc,char **argv) {
    if (argc != 3) return 2;
    for (int rd : {0,1}) {
        std::set<std::tuple<int,int,int,int,int,int,int,int>> seen;
        for (int d=1;d<=(rd?1:3);++d) for (int l=1;l<=10+rd;++l) {
            auto w = World::load(argv[rd+1],rd,l,d);
            const auto &objects = *w.objects;
            const auto &light = w.light;
            Scene scene{};
            scene.lighting = &light;
            scene.scale = rd ? 26.f/32 : 1;
            scene.materials.emplace_back();
            auto &m = scene.materials.front();
            for (const auto &a : objects.items) if (a.kind==9) {
                int mode = 0;
                for (int clip : {a.clip,a.attackClip,a.deathClip}) {
                    ++mode;
                    if (clip < 0) continue;
                    const auto &fl = objects.clips.at(clip);
                    for (int i=0;i<fl.count;++i) {
                        const auto &frame=objects.frames.at(fl.firstFrame+i);
                        const int scale=int(std::lround(a.unitsPerPixel*512));
                        if (!seen.emplace(mode,frame.width,frame.height,scale,a.sightHeight,a.sightFlags,
                                          light.edge,light.step).second) continue;
                        m.width=frame.width;
                        m.height=frame.height;
                        for (int distance : {800,light.edge+50,light.edge+51,light.edge+light.step+49,
                                             light.edge+light.step+50,light.edge+31*light.step+50}) {
                            if (distance<200 || distance>30000) continue;
                            const int eye=501;
                            View v{1,1,eye/512.f,0,0};
                            m.triangles.clear();
                            addBillboard(scene,v,480,0,1+distance/512.f,1,0,a.unitsPerPixel);
                            std::cout << rd << ' ' << mode << ' ' << m.width << ' ' << m.height << ' '
                                      << scale << ' ' << a.sightHeight << ' ' << a.sightFlags << ' '
                                      << light.edge << ' ' << light.step << ' ' << distance;
                            if (!m.triangles.empty()) {
                                std::cout << ' ' << m.triangles[0].billboardLight;
                                for (int j : {0,2}) {
                                    const auto &p=m.triangles.at(j);
                                    const float k=256.f*scene.scale/(p.x-v.x);
                                    std::cout << ' ' << std::lround(320+(v.y-p.y)*k)
                                              << ' ' << std::lround(240+(v.z-p.z)*k);
                                }
                            }
                            std::cout << '\n';
                        }
                    }
                }
            }
        }
    }
}
