// Compare the original level declarations and actual launch cadence in the port.
#include "gameplay.hpp"
#include "input.hpp"
#include "scene.hpp"
#include <iostream>
#include <stdexcept>

using namespace smutard;

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    for (bool rd : {false,true}) {
        for (int level = 1; level <= (rd ? 11 : 10); ++level) {
            auto w = World::load(argv[rd ? 2 : 1],rd,level,1);
            const auto &s = *w.objects;
            const auto &clip = s.clips.at(s.weaponClips[3]);
            if (s.projectiles[3].step*w.cellSide != (rd ? 80 : 150) ||
                s.fireFrame[3] != (rd ? 5 : 6) || clip.count != (rd ? 6 : 7))
                throw std::runtime_error("Unexpected axe definition");
            for (int j = 0; j < clip.count; ++j)
                if (s.durationMs.at(clip.firstFrame+j) != (rd ? 66 : 50))
                    throw std::runtime_error("Unexpected axe animation");
            if (level != 1) continue;
            auto view = spawnView(w);
            Gameplay game(w);
            game.ammo[3] = game.capacity[3] = 20;
            game.owned[3] = true;
            game.selectWeapon(3);
            InputFrame input{};
            std::vector<int> launches;
            for (int k = 0; k < 100; ++k) {
                input.fire = k >= 20;
                game.playFrame(w,view,input,.055f,480,false);
                for (auto &shot : game.shotEvents)
                    if (shot.type == 3) launches.push_back(k);
                game.shotEvents.clear();
            }
            std::cout << (rd ? "RD" : "Smuta") << " launch ticks:";
            for (int k : launches) std::cout << ' ' << k;
            std::cout << '\n';
            const std::vector<int> expected = rd ? std::vector<int>{28,40,52,64,76,88}
                                                 : std::vector<int>{30,44,58,72,86};
            if (launches != expected) throw std::runtime_error("Unexpected launch cadence");
        }
    }
}