#include "../../src/automap.hpp"
#include "../../src/gameplay.hpp"
#include "../../src/frontend.hpp"
#include "../../src/scene.hpp"
#include <iostream>
#include <stdexcept>
using namespace smutard;

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    for (bool rd : {false,true}) {
        int count=0, doors=0;
        for (int difficulty=1; difficulty<=(rd?1:3); ++difficulty)
        for (int level=1; level<=(rd?11:10); ++level) {
            World world = World::load(argv[rd+1],rd,level,difficulty);
            Gameplay game(world);
            auto view = spawnView(world);
            Automap map;
            auto draw = [&]() { return map.draw(world,game,view,level).pixels; };
            auto blank = draw();
            map.discover(world,view,1);
            if (!map.needsRedraw(world,game) || map.needsRedraw(world,game))
                throw std::runtime_error("Map did not settle");
            auto initial = draw();
            if (initial == blank) throw std::runtime_error("No exploration at spawn");
            view.yaw += 3.14159265f;
            map.discover(world,view,1);
            view = spawnView(world);
            auto both = draw();
            if (initial == both) throw std::runtime_error("Turning did not reveal any new cells");
            map.close();
            if (draw() != both) throw std::runtime_error("Lost exploration");
            for (const auto &door : world.doors.panels) {
                if (door.type!=7) continue;
                // Reveal this cell, then put the player marker back at spawn.
                auto probe = view;
                probe.x = door.x+.5f;
                probe.y = door.y+.5f;
                map.discover(world,probe,1);
                auto &state=world.doors.states[door.symbol];
                state.phase=DoorState::Closed;
                auto closed = draw();
                state.phase=DoorState::Open;
                if (draw()==closed) throw std::runtime_error("Open door unchanged");
                state.phase=DoorState::Closed;
                if (draw()!=closed) throw std::runtime_error("Closed door changed");
                ++doors;
                break;
            }
            game.keys = 7;
            auto keys = draw();
            game.keys = 0;
            if (draw()==keys) throw std::runtime_error("Keys invisible");
            auto original = draw();
            world.frontend->setLanguage(rd?"ru":"en");
            if (draw()==original) throw std::runtime_error("Translation unchanged");
            ++count;
        }
        std::cout << (rd?"RD ":"Smuta ") << count << " maps, " << doors << " door tests\n";
    }
}
