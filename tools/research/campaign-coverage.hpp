// Sample the replay (not route generation) at presentation boundaries.
// Count enemy slots, not the kill counter: plate calls can reuse a slot.
#pragma once
#include <bitset>
#include <fstream>
#include <set>

namespace smutard {
struct CampaignCoverage {
    std::ofstream out;
    std::ofstream blocked;
    std::ofstream follow;
    std::vector<std::size_t> watching;
    int frame=0;
    std::bitset<256> panels, open, plates, portals, groups, activated;
    std::vector<std::size_t> enemies;
    std::vector<unsigned char> seen;
    std::set<int> shots, impacts;
    int level = 0;
    bool complete = false;

    void start(const std::filesystem::path &root) {
        out.open(root / "coverage.csv");
        blocked.open(root / "occupied.csv");
        follow.open(root / "occupied-follow.csv");
        if (!follow) throw std::runtime_error("Cannot write occupied-follow.csv");
        follow << "level,frame,symbol,x,y,hp,occupant,active,awake,actorTimers,visible\n";
        if (!blocked) throw std::runtime_error("Cannot write occupied.csv");
        blocked << "level,symbol,x,y,occupant,playerCell\n";
        if (!out) throw std::runtime_error("Cannot write coverage.csv");
        out << "level,kind,id,observed,x,y,hidden,awake,attack,death,called\n";
    }

    void sample(int map, const World &world, const Gameplay &game) {
        if (!out.is_open() || (complete && map == level)) return;
        const auto &objects = *world.objects;
        if (map != level) {
            level = map;
            watching.clear();
            frame=0;
            complete = false;
            panels.reset(); open.reset(); plates.reset(); portals.reset();
            groups.reset(); activated.reset();
            enemies.clear(); shots.clear(); impacts.clear();
            seen.assign(objects.items.size(),0);
            for (std::size_t i=0; i<objects.items.size(); ++i)
                if (objects.items[i].kind == 9) enemies.push_back(i);
            for (const auto &door : world.doors.panels)
                if (door.type==7 && door.mode!=10) panels.set(door.symbol);
            for (const auto &cell : world.cells) {
                if (cell.terrainType != 13) continue;
                if (cell.value < 0) portals.set(cell.symbol);
                else if (cell.value > 0) plates.set(cell.symbol);
                if (!objects.encounterGroups[cell.symbol].empty()) groups.set(cell.symbol);
            }
        }
        for (auto i : enemies) {
            const auto &e=game.enemyState_.at(i);
            if (game.active[i]) seen[i]|=1;
            if (e.awake) seen[i]|=2;
            if (e.attacking) seen[i]|=4;
            if (e.dying || game.enemyHealth[i] <= 0) seen[i]|=8;
            if (e.placedBySensor && !(seen[i]&16)) {
                seen[i]|=16;
                if (!game.active[i]) {
                    watching.push_back(i);
                    const auto &spawn=objects.items[i];
                    const int at=game.enemyAtCell(int(spawn.y)*world.width+int(spawn.x));
                    blocked << map << ',' << int(spawn.symbol) << ',' << int(spawn.x) << ','
                            << int(spawn.y) << ',' << (at<0?-1:int(game.actors.at(at).symbol))
                            << ',' << world.floors.pickupCell << '\n';
                }
            }
        }
        ++frame;
        for (auto i:watching) {
            const auto &a=objects.items[i];
            const int cell=int(a.y)*world.width+int(a.x);
            const int at=game.enemyAtCell(cell);
            bool visible=std::find(game.visibleOrder_.begin(),game.visibleOrder_.end(),cell)!=game.visibleOrder_.end();
            follow << map << ',' << frame << ',' << int(a.symbol) << ',' << int(a.x) << ',' << int(a.y)
                   << ',' << game.enemyHealth[i] << ',' << (at<0?32:int(game.actors.at(at).symbol))
                   << ',' << game.active[i] << ',' << game.enemyState_[i].awake << ','
                   << game.enemyQueue_.timerCount(i,EnemyQueue::Actor) << ',' << visible << '\n';
        }
        for (int i=0;i<256;++i) {
            if (world.doors.states[i].passable()) open.set(i);
            if (game.activatedGroups_[i]) activated.set(i);
        }
        for (const auto &shot : game.shotEvents) shots.insert(shot.type);
        for (const auto &impact : game.impacts) impacts.insert(impact.projectileType);
        if (!game.exitReached) return;
        complete = true;
        for (auto i : enemies) {
            const auto &e=objects.items[i];
            out << map << ",enemy," << int(e.symbol) << ',' << (seen[i]&1) << ',' << int(e.x)
                << ',' << int(e.y) << ',' << e.hidden << ',' << bool(seen[i]&2) << ','
                << bool(seen[i]&4) << ',' << bool(seen[i]&8) << ',' << bool(seen[i]&16) << '\n';
        }
        auto row=[&](const char *kind,int id,bool observed) {
            out << map << ',' << kind << ',' << id << ',' << observed << ",,,,,,,\n";
        };
        for (int i=0;i<256;++i) {
            if (panels[i]) row("door",i,open[i]);
            if (plates[i]) row("plate",i,activated[i]);
            if (portals[i]) row("portal",i,activated[i]);
            if (groups[i]) row("group",i,activated[i]);
        }
        for (int type : shots) row("launch",type,true);
        for (int type : impacts) row("impact",type,true);
        out.flush();
        if (!out) throw std::runtime_error("Incomplete coverage.csv");
    }
};
} // namespace smutard
