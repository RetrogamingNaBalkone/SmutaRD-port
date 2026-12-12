#pragma once
#include "../../src/render.hpp"
#include <fstream>
#include <stdexcept>

// Ordered input to the original sprite column routines (trace-actor-render.py).
inline void writeSpriteSnapshot(const Scene &scene,const std::string &file) {
    std::ofstream out(file,std::ios::binary);
    int header[]={int(scene.billboards.size()),scene.lighting->edge,scene.lighting->step};
    out.write(reinterpret_cast<char*>(header),sizeof(header));
    for (const auto &b:scene.billboards) {
        const auto &m=scene.materials[b.material];
        int entry[]={m.width,m.height,b.rect.x,b.rect.y,b.rect.w,b.rect.h,int(std::lround(b.depth*scene.lighting->cellSide)),b.blend};
        out.write(reinterpret_cast<char*>(entry),sizeof(entry));
        if (scene.lighting->indexed) out.write(reinterpret_cast<const char*>(m.indices.data()),m.indices.size());
        else for (auto p:m.pixels) {
            uint16_t color=(((p>>16&255)*31+127)/255<<11) | (((p>>8&255)*63+127)/255<<5) | ((p&255)*31+127)/255;
            out.write(reinterpret_cast<char*>(&color),sizeof(color));
        }
    }
    if (!out) throw std::runtime_error("Cannot record sprite list");
}
