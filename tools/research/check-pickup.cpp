#include "audio.hpp"
#include "gameplay.hpp"
#include "input.hpp"
#include "scene.hpp"
#include <SDL.h>
#include <algorithm>
#include <iostream>
#include <stdexcept>

using namespace smutard;

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
    for (int rd : {0,1}) {
        auto world = World::load(argv[rd+1],rd,rd?3:1);
        auto &set = *world.objects;
        auto it = std::find_if(set.items.begin(),set.items.end(),[](const auto &obj) {
            return obj.kind == 3 && obj.action == 0 && obj.value == -30;
        });
        if (it == set.items.end()) throw std::runtime_error("Missing pickup");
        auto item = *it;
        item.x = item.y = 20.5f;
        const auto originalSound = item.sound;
        world.cells.assign(world.cells.size(),Cell{});
        for (auto &tile : world.cells) tile.ceiling = 4;
        world.doors = {};
        set.initialEnemyAliases.clear();
        set.exits.assign(world.cells.size(),false);
        Audio audio;
        audio.pause(true);
        const auto &bank = *world.soundBank;
        // Both supplied barrel WAVs have a 16-byte fmt chunk and zero PCM bytes.
        const auto *file = bank.find(originalSound);
        if (!file || file->bytes.size()<44 || file->bytes.compare(36,8,"data\0\0\0\0",8)!=0)
            throw std::runtime_error("Expected empty barrel sample");
        int trial = 0;
        for (bool audible : {false,true})
        for (int value : {-30,rd?-5:-10,0,10,100})
        for (int hp : {1,30,31,99,100})
        for (int axis : {0,1})
        for (int direction : {-1,1}) {
            ++trial;
            item.sound = audible ? (rd ? "AMAM.WAV" : "s2_004.wav") : originalSound;
            if (audible && !bank.find(item.sound))
                throw std::runtime_error("Unexpected sample availability: " + item.sound);
            audio.stopEffect(bank,item.sound);
            world.floors = {};
            item.value = value;
            auto next = item;
            (axis ? next.y : next.x) += direction;
            for (auto &tile : world.cells) tile.sightFlags = 16;
            world.cells[20*64+20].sightFlags = 8;
            world.cells[20*64+20+direction*(axis?64:1)].sightFlags = 8;
            set.items = {item,next};
            Gameplay game(world);
            game.health = hp;
            for (int offset : {-494,-257,-256,0,255,256,257,0}) {
                if (!game.health) break;
                // Place the centre directly, including inside the solid cell.
                // Normal walking contact is tested separately by check-death.
                int d = direction>0 ? offset : -1-offset;
                int x = 10496+(axis?0:d), y = 10496+(axis?d:0);
                View view{x/512.f,y/512.f,world.eyeHeight,0};
                game.playFrame(world,view,{},.055f,480,false);
                int starts = 0;
                for (auto &[name, source, action] : game.soundEvents) {
                    if (name!=item.sound) throw std::runtime_error("Unexpected sample");
                    starts += audio.sound(bank,name);
                }
                std::cout << rd << ' ' << trial << ' ' << audible << ' ' << value << ' ' << hp << ' ' << axis << ' '
                          << direction << ' ' << x << ' ' << y << ' ' << game.health << ' '
                          << game.damageFlash() << ' ' << !game.active[0] << ' ' << !game.active[1]
                          << ' ' << game.soundEvents.size() << ' ' << starts << '\n';
            }
        }
    }
}
