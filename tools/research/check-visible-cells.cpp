#include "../../src/visibility.hpp"
#include "../../src/objects.hpp"
#include <iostream>
#include "gameplay.hpp"
#include "input.hpp"
#include "scene.hpp"
#include <cmath>

static void firstFight(const char *dir, bool rd) {
    using namespace smutard;
    auto w=World::load(dir,rd,1,1);
    const auto &set=*w.objects;
    View v=spawnView(w);
    Gameplay g(w);
    for (int tick=-8;tick<=(rd?35:44);++tick) {
        InputFrame in;
        in.keyboardMovement=true;
        if (tick>=0 && tick<(rd?8:11)) in.right=1;
        else if (tick>=0 && tick<(rd?32:44)) in.forward=1;
        g.playFrame(w,v,in,.055f,rd?480:768,false);
        // Plate spawns happen during the movement pass. Sleeping actors
        // stay in their cells until their first walking callback.
        std::vector<std::pair<int,int>> enemies;
        for (int cell=0;cell<w.width*w.height;++cell) {
            int n=g.enemyAtCell(cell);
            if (n>=0) enemies.emplace_back(cell,g.actors[n].symbol);
        }
        const int yaw=int(std::lround(v.yaw/.01745329252f));
        const int x=std::lround(v.x*w.cellSide), y=std::lround(v.y*w.cellSide);
        std::vector<int> order;
        std::vector<unsigned char> seen;
        collectVisibleCells(w.width,w.height,set.cellSide,set.traceLength,set.sightBoundary,x,y,yaw,order,seen);
        std::cout<<rd<<" fight "<<tick<<' '<<set.traceLength<<' '<<x<<' '<<y<<' '<<yaw<<' ';
        if (enemies.empty()) std::cout<<'-';
        for (auto [cell,symbol]:enemies) std::cout<<cell<<':'<<symbol<<',';
        std::cout<<' ';
        for (auto &e:g.soundEvents)
            if (e.source.role==SoundSource::Wake) std::cout<<e.source.id<<',';
        std::cout<<'-';
        for (const auto &pose:g.cellPoses)
            if (g.actors[pose.actor].kind==9) std::cout<<pose.cell<<',';
        std::cout<<'-';
        for (int cell:order) std::cout<<' '<<cell;
        std::cout<<'\n';
    }
}

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    using namespace smutard;
    for (auto step : visibilitySteps()) std::cout << step.dx*512 << ' ' << step.dy*512 << '\n';
    std::vector<unsigned char> boundary(4096), seen;
    std::vector<int> cells;
    for (int y=0; y<64; ++y)
        for (int x=0; x<64; ++x)
            boundary[y*64+x] = x==1 || x==62 || y==1 || y==62 || (x==38 && 24<y && y<36);
    struct Camera { int limit,x,y; };
    for (auto [limit,x,y] : {Camera{8,16640,16640},{64,16640,16640},{17,16384,16385},{64,18321,13209}})
        for (int yaw : {0,30,45,90,137,180,254,270,359}) {
            collectVisibleCells(64,64,512,limit,boundary,x,y,yaw,cells,seen);
            for (int cell : cells) std::cout << cell << ' ';
            std::cout << '\n';
        }
    for (int rd : {0,1})
        for (int d=1; d<=(rd ? 1 : 3); ++d)
            for (int l=1; l<=(rd ? 11 : 10); ++l) {
                const auto w = World::load(argv[rd+1],rd,l,d);
                const auto &set = *w.objects;
                const int x = int(w.spawnX*w.cellSide), y = int(w.spawnY*w.cellSide);
                const int yaw = int(w.spawnYawDegrees)+90;
                collectVisibleCells(w.width,w.height,set.cellSide,set.traceLength,set.sightBoundary,
                                    x,y,yaw,cells,seen);
                std::cout << rd << ' ' << l << ' ' << d << ' ' << set.traceLength << ' '
                          << x << ' ' << y << ' ' << yaw << ' ';
                for (const auto &tile : w.cells) std::cout << ((tile.sightFlags & 2) != 0);
                for (int cell : cells) std::cout << ' ' << cell;
                std::cout << '\n';
            }
    for (int rd : {0,1}) firstFight(argv[rd+1],rd);
}
