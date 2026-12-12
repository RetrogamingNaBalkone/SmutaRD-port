#include "../../src/gameplay.hpp"
#include "../../src/input.hpp"
#include "../../src/scene.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace smutard;

// Use the original first maps. Isolate geometry from enemy motion and damage.
static void check(World w, bool rd) {
    auto &items = w.objects->items;
    items.erase(std::remove_if(items.begin(),items.end(),[](const auto &a) { return a.kind==9; }),items.end());
    w.objects->initialEnemyAliases.clear();
    w.objects->encounterGroups.fill({});
    const auto initialFloors = w.floors;
    // Both first maps have a sight-transparent decoration near the start.
    // Walk into it before taking the clear lane in the drop tests.
    {
        Gameplay game(w);
        const int col = rd ? 3 : 31, row = rd ? 58 : 57;
        const int cell = row*w.width+col;
        View v{col+.5f,row+1.5f,0,-1.570796327f};
        movePlayer(w,v,0,0,0);
        const int eye = int(std::lround(v.z*w.cellSide));
        if (!game.tracksItemCell(cell) || !game.stationaryLayerAllows(w,cell,eye,true) ||
            game.stationaryLayerAllows(w,cell,eye))
            throw std::runtime_error("Incorrect scenery flags");
        InputFrame input;
        input.forward = 1;
        for (int i=0; i<30; ++i) game.playFrame(w,v,input,.041f,480,false);
        if (std::lround((v.y-row-1)*w.cellSide)!=238)
            throw std::runtime_error("Walked through a solid decoration");
    }
    int runs = 0;
    for (float dt : {1.f/120,1.f/60,.041f,.055f,.11f}) for (bool run : {false,true})
        for (int phase=0; phase<16; ++phase) {
            w.floors = initialFloors;
            Gameplay game(w);
            // The direct line from spawn crosses a solid decoration in Smuta.
            View v{w.spawnX+(rd ? 2 : 1),w.spawnY,0,-1.570796327f};
            v.stepPhase = phase;
            movePlayer(w,v,0,0,0);
            auto travel = [&](float f, float r, auto done) {
                InputFrame input;
                input.forward = f;
                input.right = r;
                input.run = run;
                for (int i=0; i*dt<4 && !done(); ++i)
                    game.playFrame(w,v,input,dt,480,false);
                if (!done()) {
                    std::cerr << rd << ' ' << dt << ' ' << run << ' ' << phase << ' '
                              << f << ' ' << r << " stopped at " << v.x << ',' << v.y << '\n';
                    throw std::runtime_error("Blocked on first ledge");
                }
            };
            // Stop in the street before the next raised curb at y=58.
            travel(1,0,[&] { return v.y <= (rd ? 58.65f : 53.5f); });
            if (rd && v.y < 58.34f) {
                if (w.cells[57*w.width+int(v.x)].floor*w.cellSide != 192)
                    throw std::runtime_error("Unexpected opposite curb");
                InputFrame back;
                back.forward = -1;
                for (int i=0; i<60 && v.y<58.45f; ++i)
                    game.playFrame(w,v,back,1.f/120,480,false);
            }
            for (int i=0; i*dt<.35f; ++i) game.playFrame(w,v,{},dt,480,false);
            if (std::lround(v.z*w.cellSide) != (rd ? 128 : 768)+standingEye(w,v)) {
                std::cerr << rd << ' ' << dt << ' ' << run << ' ' << phase << ' '
                          << v.x << ',' << v.y << ' ' << v.z*w.cellSide << ' ' << standingEye(w,v)
                          << " floor " << w.cells[int(v.y)*w.width+int(v.x)].floor*w.cellSide << '\n';
                throw std::runtime_error("Incorrect landing height");
            }
            travel(-1,0,[&] { return v.y >= (rd ? 60.25f : 54.52f); });
            if (!rd) {
                InputFrame back;
                back.forward = -1;
                for (int i=0; i*dt<.4f; ++i) game.playFrame(w,v,back,dt,480,false);
                if (v.y >= 55) throw std::runtime_error("Climbed the high ledge");
                travel(0,-1,[&] { return v.x >= 33.25f; });
            }
            ++runs;
        }
    std::cout << (rd ? "RD" : "Smuta") << " ledge input sequences " << runs << '\n';
}

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    for (bool rd : {false,true}) check(World::load(argv[1+rd],rd),rd);
}
