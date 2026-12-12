#define main routeMain
#include "check-level-routes.cpp"
#undef main
#include <set>
#include "branch-spawns.hpp"

namespace smutard {
struct CampaignCoverage {
    static bool fired(const Gameplay &g,int id) { return g.activatedGroups_[id]; }
    static bool placed(const Gameplay &g,size_t i) { return g.enemyState_[i].placedBySensor; }
};
}
namespace {
struct Side {
    bool rd;
    int level, fromX, fromY, x, y, symbol;
};
bool firstDifficulty=false;
constexpr Side routes[]={
    {false,1,36,60,14,55,38},{false,7,42,35,38,34,86},
    {false,8,45,56,37,54,43},{false,8,23,47,21,47,108},
    {false,10,52,54,51,54,47},
    {true,1,3,60,4,52,110},{true,3,17,38,23,42,177},
    {true,10,3,14,3,13,208},
    {true,11,51,11,51,12,240},{true,11,10,49,10,47,237}
};
std::set<int> passed;
bool enclosed=false;
void checkEnclosure(const Run &r) {
    const auto &objects=*r.world.objects;
    if (!CampaignCoverage::fired(r.game,128)) return;
    if (CampaignCoverage::fired(r.game,122)) throw std::runtime_error("unexpected inner trigger");
    int inner=0;
    for (size_t i=0;i<r.world.cells.size();++i) {
        const auto &c=r.world.cells[i];
        if (c.terrainType!=13) continue;
        if (c.value<0) throw std::runtime_error("unexpected portal");
        if (c.symbol!=122) continue;
        ++inner;
        int x=i%r.world.width, y=i/r.world.width;
        if (x<20 || x>23 || y<41 || y>44) throw std::runtime_error("unexpected inner cell");
        for (auto [dx,dy]:{std::pair{0,1},{0,-1},{1,0},{-1,0}}) {
            const auto &adj=r.world.cells[r.cell(x+dx,y+dy)];
            if (adj.symbol!=122 && (!adj.solid || adj.passableWall))
                throw std::runtime_error("walkable neighbor");
        }
    }
    const auto &group=objects.encounterGroups[122];
    if (inner!=13 || group.size()!=7 || group!=objects.encounterGroups[128])
        throw std::runtime_error("unexpected shared encounter");
    for (unsigned char symbol:group) {
        auto it=std::find_if(objects.items.begin(),objects.items.end(),[&](const auto &a) {
            return a.kind==9 && a.symbol==symbol;
        });
        if (it==objects.items.end() || !CampaignCoverage::placed(r.game,it-objects.items.begin()))
            throw std::runtime_error("missing shared actor");
    }
    enclosed=true;
    std::cerr << "sensor 6/122 enclosed, seven calls via 128 verified\n";
}
void branch(const Run &original,int level,int waypoint) {
    if (level==6 && original.world.objects->raisingDead && !enclosed) checkEnclosure(original);
    for (auto b:routes) {
        if (!b.rd && b.level<8 && !firstDifficulty) continue;
        if (original.world.objects->raisingDead!=b.rd || b.level!=level ||
            original.cell(b.fromX,b.fromY)!=waypoint || passed.count(b.symbol)) continue;
        auto r=original;
        auto &f=r.world.floors;
        const int dest=r.cell(b.x,b.y);
        auto &c=r.world.cells.at(dest);
        if (c.symbol!=b.symbol || c.terrainType!=13) throw std::runtime_error("unexpected target");
        std::cerr << "sensor " << level << "/" << b.symbol << " from " << r.player.x << "," << r.player.y << " HP " << r.game.health << ' ';
        try {
            BranchSpawns spawns(b.symbol,r.game);
            if (c.value<0) {
                if (b.symbol==47) {
                    if (f.previous!=b.symbol || r.cell(r.player.x,r.player.y)!=dest || f.teleporting())
                        throw std::runtime_error("not at landing");
                    // Landing on this portal suppresses re-entry. All eight
                    // neighboring cells are level exits.
                    for (int dx=-1;dx<=1;++dx) for (int dy=-1;dy<=1;++dy) {
                        if (!dx && !dy) continue;
                        auto exit=r;
                        if (!r.world.objects->exits[r.cell(b.x+dx,b.y+dy)]) throw std::runtime_error("missing exit");
                        for (int i=0;i<40 && !exit.game.exitReached;++i)
                            exit.tick(b.x+.5f+dx,b.y+.5f+dy);
                        if (!exit.game.exitReached || exit.world.floors.teleporting() ||
                            exit.cell(exit.player.x,exit.player.y)!=r.cell(b.x+dx,b.y+dy))
                            throw std::runtime_error("no exit after landing");
                    }
                } else {
                    if (b.symbol==43) {r.go(45,54,true); r.go(38,54,true);}
                    for (int t=0;t<80 && !f.teleporting() && r.game.health;++t)
                        r.tick(b.x+.5f,b.y+.5f);
                    if (f.target!=f.destinations[c.action] || f.portalSource!=dest || f.target<0)
                        throw std::runtime_error("wrong portal source or target");
                    const int target=f.target;
                    for (int t=0;t<120 && f.teleporting() && r.game.health;++t) r.frame({});
                    if (r.cell(r.player.x,r.player.y)!=target || f.teleporting() ||
                        !CampaignCoverage::fired(r.game,b.symbol)) throw std::runtime_error("failed teleport");
                    for(int t=0;t<5;++t) r.frame({});
                    if (f.teleporting()) throw std::runtime_error("loop");
                }
            } else {
                if (CampaignCoverage::fired(r.game,b.symbol)) throw std::runtime_error("already activated");
                // Approach the trigger from the opposite side to let its
                // occupant move before the group tries to place the enemy.
                if (!b.rd && level==1) r.go(13,49,true);
                if (!b.rd && level==7) r.go(38,31,true);
                r.go(b.x,b.y,true);
                for (int t=0;t<4 && !CampaignCoverage::fired(r.game,b.symbol);++t) r.frame({});
                if (!CampaignCoverage::fired(r.game,b.symbol)) throw std::runtime_error("no activation");
                const auto &objects=*r.world.objects;
                auto &group=objects.encounterGroups[b.symbol];
                if (group.empty()) throw std::runtime_error("empty group");
                for (unsigned char symbol:group) {
                    size_t i=0;
                    while (i<objects.items.size() && (objects.items[i].kind!=9 || objects.items[i].symbol!=symbol)) ++i;
                    if (i==objects.items.size() || !CampaignCoverage::placed(r.game,i))
                        throw std::runtime_error("no call");
                }
                std::cerr << group.size() << " calls ";
            }
            if (!r.game.health) throw std::runtime_error("died");
            spawns.commit(level);
            passed.insert(b.symbol);
            std::cerr << "passed HP " << r.game.health << '\n';
        } catch(const std::exception &e) {
            std::cerr << e.what() << " at " << r.player.x << "," << r.player.y << '\n';
        }
    }
}
}
int main(int argc,char **argv) {
    if (argc!=5) return 2;
    routeBranch=branch;
    frameMode=true;
    const bool rd=std::string(argv[4])=="rd";
    firstDifficulty=std::string(argv[4])=="1";
    char smuta[]="smuta",last[]="10",finalLevel[]="11",first[]="1";
    char *args[]={argv[0],argv[1],argv[2],rd?argv[4]:smuta,argv[3],rd?finalLevel:last,rd?first:argv[4]};
    int result=routeMain(7,args);
    std::cerr << "sensors passed " << passed.size() << '\n';
    if (rd && !BranchSpawns::covers({{1,111},{1,112},{1,113},{1,115},{10,209},
                                     {3,205},{3,236},{3,238},{3,251},{3,252},{3,253},{3,254}})) return 1;
    if (firstDifficulty && !BranchSpawns::covers({{1,195},{7,130}})) return 1;
    return result || passed.size()!=(rd || firstDifficulty?5:3) || (rd && !enclosed);
}
