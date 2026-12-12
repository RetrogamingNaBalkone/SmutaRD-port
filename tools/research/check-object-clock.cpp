#include "../../src/gameplay.hpp"
#include "../../src/input.hpp"
#include "../../src/render.hpp"
#include <iostream>
#include <map>
#include <stdexcept>

using namespace smutard;

static void inspect(const char *dir, bool rd, int level, int difficulty) {
    auto world = World::load(dir,rd,level,difficulty);
    auto &set = *world.objects;
    std::map<std::pair<int,int>,int> counts;
    auto collect = [&](const LevelObject &item) {
        if (item.kind != 9 && item.clip >= 0 && set.clips[item.clip].count > 1)
            ++counts[{item.kind,item.clip}];
    };
    for (const auto &item : set.items) collect(item);
    for (const auto &drop : set.drops) collect(drop);
    if (level == 1 && difficulty == 1) {
        // Also exercise a mixed-delay loop across the scheduler thresholds.
        const int id = int(set.clips.size());
        set.clips.push_back({int(set.durationMs.size()),6,0,6});
        set.durationMs.insert(set.durationMs.end(),{0,41,42,55,83,100});
        counts[{3,id}] = 0;
    }
    set.items.clear();
    set.initialEnemyAliases.clear();
    for (auto [key,count] : counts) {
        const auto [kind,id] = key;
        const auto &clip = set.clips[id];
        LevelObject item;
        item.kind = kind;
        item.clip = id;
        item.x = item.y = 2.5f;
        set.items = {item};
        Gameplay game(world);
        View view{12.5f,12.5f,1,0};
        std::cout << rd << ' ' << level << ' ' << difficulty << ' ' << kind << ' '
                  << clip.angleStep << ' ' << clip.framesPerDirection << ' ' << clip.count << ' ' << count;
        int ticks = 0;
        for (int i = 0; i < clip.framesPerDirection; ++i) {
            const int ms = set.durationMs[clip.firstFrame+i];
            std::cout << ' ' << ms;
            ticks += 1 + ms*24/1000;
        }
        for (int tick = 0; tick <= 2*ticks; ++tick) {
            if (clip.angleStep) {
                view.x = tick == 1 ? 2.5f : 12.5f;
                view.y = tick == 2 ? 2.5f : 12.5f;
            }
            for (float dt : {.040f,.015f}) {
                game.update(world,view,{},dt);
                std::cout << ' ' << game.spriteFrame.at(0)-clip.firstFrame;
            }
        }
        std::cout << '\n';
    }
}

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    for (int difficulty = 1; difficulty <= 3; ++difficulty)
        for (int level = 1; level <= 10; ++level) inspect(argv[1],false,level,difficulty);
    for (int level = 1; level <= 11; ++level) inspect(argv[2],true,level,1);
}
