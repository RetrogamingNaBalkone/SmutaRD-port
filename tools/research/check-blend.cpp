#include "scene.hpp"
#include <iostream>
#include <random>

static unsigned unpack(unsigned value) {
    return 0xff000000u | ((value>>11)*255/31)<<16 | (((value>>5)&63)*255/63)<<8 | (value&31)*255/31;
}

int main(int argc, char **argv) {
    if (argc!=3) return 2;
    std::mt19937 rng(12345);
    for (int rd : {0,1}) {
        auto w=smutard::World::load(argv[rd+1],rd);
        for (int i=0; i<4096; ++i) {
            unsigned mask=rd ? 65535 : 255;
            unsigned src=1+rng()%mask, dst=rng()&mask, level=1+i%32;
            unsigned result=0;
            if (rd) {
                unsigned mixed=w.light.blend565(w.light.shade(unpack(src),0,level),unpack(dst));
                result=(((mixed>>16)&255)*31+127)/255<<11 |
                       (((mixed>>8)&255)*63+127)/255<<5 | ((mixed&255)*31+127)/255;
            } else result=w.light.blendIndices[256*src+dst];
            std::cout << rd << ' ' << src << ' ' << dst << ' ' << level << ' ' << result << '\n';
        }
        for (int count=1; count<=64; ++count) {
            Scene s{};
            s.hasBlends=true;
            std::cout << rd << " -1";
            for (int i=0; i<count; ++i) {
                int depth=int(rng()%13);
                s.billboards.push_back({size_t(i),0,depth,true,{},1});
                std::cout << ' ' << depth;
            }
            s.sortBillboards();
            for (auto &b : s.billboards) std::cout << ' ' << b.material;
            std::cout << '\n';
        }
    }
}
