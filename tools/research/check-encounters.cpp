#include "../../src/gameplay.hpp"
#include "../../src/input.hpp"
#include "../../src/scene.hpp"
#include <iostream>
#include <bitset>
#include <set>
#include <tuple>

namespace smutard {
struct CampaignCoverage {
    // Exercise every group in one world. No player or AI moves between
    // calls. End each death animation explicitly to isolate scorekeeping.
    static void score(World map,int level,int difficulty,bool reverse,bool early) {
        Gameplay g(map);
        auto view=spawnView(map);
        auto finish=[&] {
            for(size_t i=0;i<map.objects->items.size();++i) {
                if(!g.active[i] || g.actors[i].kind!=9) continue;
                const int clip=g.actors[i].deathClip;
                auto &state=g.enemyState_[i];
                g.enemyHealth[i]=0;
                state.dying=true;
                if(clip>=0) state.deathCursor=map.objects->clips.at(clip).framesPerDirection-1;
                g.finishDeath(map,view,i);
            }
        };
        if(early) finish();
        for(size_t i=0;i<map.cells.size();++i) {
            const auto &c=map.cells[reverse?map.cells.size()-1-i:i];
            if(c.terrainType!=13) continue;
            g.activateGroup(map,c.symbol,-1);
            if(early) finish();
        }
        finish();
        const int score=g.kills;
        for(auto &c:map.cells) if(c.terrainType==13) g.activateGroup(map,c.symbol,-1);
        finish();
        const bool rd=map.objects->raisingDead;
        if(score!=map.objects->totalEnemies || score!=g.kills)
            throw std::runtime_error("Score mismatch "+std::to_string(rd)+" "+std::to_string(level)+
                "-"+std::to_string(difficulty)+" kills "+std::to_string(score)+" repeat "+
                std::to_string(g.kills)+" total "+std::to_string(map.objects->totalEnemies));
        if(!reverse && !early)
            std::cout<<"score "<<rd<<" "<<level<<" "<<difficulty<<" "<<score<<" "<<map.objects->totalEnemies<<'\n';
    }
    static bool fired(const Gameplay &g, int id) { return g.activatedGroups_[id]; }
    static bool placed(const Gameplay &g, size_t i) { return g.enemyState_[i].placedBySensor; }
};
}
using namespace smutard;

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    int failures = 0;
    for (bool rd : {false,true}) for (int parts : {1,3}) {
        std::set<std::tuple<int,int,int>> unreferenced;
        int cells=0, portals=0, doors=0, calls=0, inactive=0, missing=0;
        for (int d=1; d<=(rd?1:3); ++d) for (int l=1; l<=(rd?11:10); ++l) {
            const auto map=World::load(argv[rd+1],rd,l,d);
            if(parts==1) for(bool reverse:{false,true}) for(bool early:{false,true})
                CampaignCoverage::score(map,l,d,reverse,early);
            std::bitset<256> linked;
            for (int k=0; k<int(map.cells.size()); ++k) {
                const auto &c=map.cells[k];
                if (c.terrainType!=13) continue;
                ++cells;
                auto w=map;
                Gameplay g(w);
                View v{k%w.width+.5f,k/w.width+.5f,c.floor+w.eyeHeight,0};
                auto fail=[&](const char *why) {
                    ++failures;
                    std::cerr << argv[rd+1] << ' ' << l << '-' << d << " sensor " << int(c.symbol)
                              << " at " << k << ' ' << why << '\n';
                };
                auto tick=[&] {
                    for (int j=0;j<parts;++j) g.playFrame(w,v,{},.055f/parts,480,false);
                };
                tick();
                if (c.value<0) {
                    ++portals;
                    const int dest=map.floors.destinations.at(c.action);
                    if (dest<0 || w.floors.target!=dest) fail("wrong portal target");
                    for (int t=0;t<40 && w.floors.target>=0;++t) tick();
                    if (int(v.y)*w.width+int(v.x)!=dest || !w.floors.rising) fail("no relocation");
                }
                if (!CampaignCoverage::fired(g,c.symbol)) fail("no trigger");
                const auto &objects=*map.objects;
                for (unsigned char symbol : objects.encounterGroups[c.symbol]) {
                    linked.set(symbol);
                    size_t i=0;
                    while (i<objects.items.size() &&
                           (objects.items[i].kind!=9 || objects.items[i].symbol!=symbol)) ++i;
                    if (i==objects.items.size()) { ++missing; fail("unknown enemy"); continue; }
                    ++calls;
                    if (!CampaignCoverage::placed(g,i)) fail("no enemy call");
                    if (!g.active[i]) { ++inactive; fail("inactive enemy on fresh map"); }
                }
                if (c.value>0) {
                    ++doors;
                    const auto &state=w.doors.states[c.action];
                    if (state.phase!=DoorState::Opening) fail("door did not start opening");
                    for (int t=0;t<20 && !state.passable();++t) tick();
                    if (!state.passable()) fail("door still blocked");
                }
            }
            for (const auto &a:map.objects->items) {
                if (a.kind!=9 || !a.hidden || linked.test(a.symbol)) continue;
                unreferenced.emplace(l,d,a.symbol);
                std::cout << "hidden without plate " << l << '-' << d << " symbol "
                          << int(a.symbol) << " at " << int(a.x) << ',' << int(a.y) << '\n';
            }
        }
        decltype(unreferenced) expected;
        if (!rd) expected={{2,2,213},{2,3,213}};
        if (unreferenced!=expected) {
            std::cerr << "Unexpected hidden enemies without triggers\n";
            ++failures;
        }
        std::cout << argv[rd+1] << " parts " << parts << " cells " << cells << " portals " << portals
                  << " doors " << doors << " calls " << calls << " inactive " << inactive
                  << " unmatched " << missing << '\n';
    }
    return failures?1:0;
}
