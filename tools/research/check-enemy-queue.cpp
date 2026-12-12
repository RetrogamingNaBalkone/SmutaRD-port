#include "../../src/enemy_queue.hpp"
#include <iostream>
#include <string>

using Queue = smutard::EnemyQueue;

// The same scripted transitions and clip durations as trace-enemy-order.py.
int main(int argc, char **argv) {
    if (argc>2 && std::string(argv[1])=="--reentry") {
        std::vector<int> delays;
        for (int i=2;i<argc;++i) delays.push_back(1+std::stoi(argv[i])*24/1000);
        Queue q;
        q.add(0,Queue::Actor);
        q.add(0,Queue::Walk,delays.front());
        bool melee=false;
        int cursor=-1;
        auto visitActor = [&] {
            if (melee && cursor!=int(delays.size())-1) return;
            melee=!melee;
            cursor=-1;
            q.add(0,melee?Queue::Melee:Queue::Walk,delays.front());
        };
        for (int tick=0;tick<150;++tick) {
            q.run([](auto,auto){},[&](auto,Queue::Task task) {
                if (task==Queue::Actor) {
                    visitActor();
                    return 1;
                }
                if ((task==Queue::Melee)!=melee) return 0;
                cursor=(cursor+1)%int(delays.size());
                return delays[cursor];
            });
            visitActor();
            std::cout << melee << ' ' << cursor << ' ' << q.timerCount(0,Queue::Melee) << '\n';
        }
        return 0;
    }
    for (int flight = 0; flight <= 2; ++flight)
    for (int position = 0; position < 3; ++position) {
        Queue queue;
        for (int i = 0; i < 3; ++i) {
            const int actor = i == position ? 0 : i < position ? i+1 : i;
            queue.add(actor,Queue::Actor);
            queue.add(actor,Queue::Walk,2);
        }
        int walk[] = {-1,-1,-1}, attack = -1;
        bool attacking = false;
        for (int tick = 1; tick <= 12; ++tick) {
            queue.run([](std::size_t n, Queue::Task task) {
                std::cout << "AWFFDP"[task] << n;
            }, [&](std::size_t n, Queue::Task task) {
                if (task == Queue::Flight) return 0;
                if (task == Queue::Actor) {
                    if (!n && tick == 4 && flight == 1) queue.add(n,Queue::Flight);
                    if (!n && tick == 1) {
                        attacking = true;
                        queue.add(n,Queue::Ranged,2);
                    } else if (!n && attacking && attack == 2 && tick >= 8) {
                        attacking = false;
                        walk[n] = -1;
                        queue.add(n,Queue::Walk,2);
                    }
                    return 1;
                }
                if ((task == Queue::Ranged) != (!n && attacking)) return 0;
                auto &frame = task == Queue::Walk ? walk[n] : attack;
                frame = (frame+1)%3;
                constexpr int delays[] = {2,1,3};
                return delays[frame];
            });
            if (tick == 3 && flight == 2) queue.add(0,Queue::Flight);
            std::cout << ' ' << attack;
            for (int cursor : walk) std::cout << ' ' << cursor;
            std::cout << '\n';
        }
    }
}
