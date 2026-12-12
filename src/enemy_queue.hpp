#pragma once
#include <array>
#include <cstddef>
#include <vector>

namespace smutard {

// The scheduler counts objects, not individual callbacks. A state may be
// re-entered while callbacks from its previous activation are still pending.
class EnemyQueue {
public:
    enum Task { Actor, Walk, Melee, Ranged, Death, Flight, Hand, Change, Player, DoorTimer };
private:
    struct Timer { int remaining, period; Task task; };
    // Hand changes are registered on the player object alongside movement.
    static Task nodeKind(Task task) { return task == Change ? Player : task; }
    struct Node {
        std::size_t owner;
        Task task;
        // Both games allocate four entries and register only while
        // count < capacity - 1. Actor and animation have separate arrays.
        std::array<Timer,3> timers{};
        std::size_t count = 0;
        void add(int ticks, Task callback) {
            if (count < timers.size()) timers[count++] = {ticks,ticks,callback};
        }
    };
    std::vector<Node> nodes_;
    std::size_t head_ = 0;

    void erase(std::size_t i) {
        nodes_.erase(nodes_.begin() + i);
        if (i < head_) --head_;
        if (head_ >= nodes_.size()) head_ = 0;
    }
public:
    std::size_t timerCount(std::size_t owner, Task task) const {
        for (const auto &node : nodes_)
            if (node.owner == owner && node.task == nodeKind(task)) {
                std::size_t count = 0;
                for (std::size_t i=0; i<node.count; ++i) count += node.timers[i].task == task;
                return count;
            }
        return 0;
    }
    void add(std::size_t owner, Task task, int ticks = 1) {
        for (auto &node : nodes_) {
            if (node.owner == owner && node.task == nodeKind(task)) {
                node.add(ticks,task);
                return;
            }
        }
        if (!nodes_.empty()) ++head_;
        Node node{owner,nodeKind(task)};
        node.add(ticks,task);
        nodes_.insert(nodes_.begin()+head_,node);
    }
    template<class Visit, class Fire>
    void run(Visit visit, Fire fire) {
        // Re-read the live count. Removal can leave the tail for next time.
        for (std::size_t step = 0; step < nodes_.size(); ++step) {
            const auto current = head_;
            const auto owner = nodes_[current].owner;
            const auto task = nodes_[current].task;
            visit(owner,task);
            std::size_t kept = 0;
            for (std::size_t i = 0; i < nodes_[current].count; ++i) {
                // The original copies the slot before dispatch, so a slot
                // shifted by removal retains its pre-dispatch countdown.
                nodes_[current].timers[kept] = nodes_[current].timers[i];
                if (--nodes_[current].timers[i].remaining == 0) {
                    // fire may insert another node and reallocate the vector.
                    const int ticks = fire(owner, nodes_[current].timers[i].task);
                    // 0x427e30 / 0x40e44e restore the current object after
                    // each callback, even between timers of the same actor.
                    head_ = current;
                    if (!ticks) continue;
                    auto &timers = nodes_[current].timers;
                    // FL writes the period at offset 4 of the callback array,
                    // even when a later registration advances the same clip.
                    timers[0].period = ticks;
                    timers[i].remaining = timers[i].period;
                }
                ++kept;
            }
            nodes_[current].count = kept;
            head_ = current;
            if (!kept) erase(current);
            else head_ = (current+1) % nodes_.size();
        }
    }
};
} // namespace smutard
