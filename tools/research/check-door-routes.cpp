#define main routeMain
#include "check-level-routes.cpp"
#undef main
#include <set>
#include "branch-spawns.hpp"

namespace {
struct Branch {
    int level, fromX, fromY, x, y, door, px, py, dx, dy;
};
const Branch branches[]={
    {4,28,27,20,21,66,37,33,1,0},{4,28,27,35,21,36,18,33,-1,0},
    {4,28,27,20,36,94,37,23,1,0},{4,28,27,35,36,42,18,23,-1,0},
    {5,7,49,7,47,94,10,56,0,1},{6,16,55,16,58,66,17,50,0,-1},{6,41,27,48,28,74,48,27,0,-1}
};
std::set<std::pair<int,int>> passed;
void branch(const Run &original,int level,int waypoint) {
    for (auto b:branches) {
        if (b.level!=level || original.cell(b.fromX,b.fromY)!=waypoint || passed.count({level,b.door})) continue;
        // Continue a copy of the live route so separate detours start with
        // the same position, inventory, enemy activity and scheduler state.
        auto r=original;
        const auto &panels=r.world.doors.panels;
        if (std::none_of(panels.begin(),panels.end(),[&](const Door &p) {
            return p.symbol==b.door && p.x==b.px && p.y==b.py && (b.dx?p.vertical:p.horizontal);
        })) throw std::runtime_error("unexpected panel or axis");
        auto &state=r.world.doors.states[b.door];
        std::cerr << "branch " << level << " door " << b.door << " from " << r.player.x << "," << r.player.y << " HP " << r.game.health << ' ';
        if (state.phase!=DoorState::Closed) { std::cerr << "already open\n"; continue; }
        try {
            BranchSpawns spawns(r.world.cells.at(r.cell(b.x,b.y)).symbol,r.game);
            r.go(b.x,b.y,true);
            if (r.cell(r.player.x,r.player.y)!=r.cell(b.x,b.y) || !r.game.health)
                throw std::runtime_error("did not reach trigger or approach");
            if (b.door==74) r.go(b.px,b.py,true);
            for (int j=0;j<25 && r.game.health && !state.passable();++j) r.frame({});
            if (!state.passable() || !r.game.health) throw std::runtime_error("failed to open");
            auto visit=[&](int side) {
                int x=b.px+side*b.dx,y=b.py+side*b.dy;
                r.go(x,y,true);
                if (!r.game.health || r.cell(r.player.x,r.player.y)!=r.cell(x,y))
                    throw std::runtime_error("missed crossing at "+std::to_string(x)+","+std::to_string(y));
            };
            if (b.door!=74) visit(-1);
            visit(0);
            if (!state.passable()) throw std::runtime_error("closed on threshold");
            visit(1);
            std::cerr << "crossed HP " << r.game.health << '\n';
            spawns.commit(level);
            passed.emplace(level,b.door);
        } catch(const std::exception &e) {
            std::cerr << e.what() << '\n';
        }
    }
}
}
int main(int argc,char **argv) {
    if (argc!=5) return 2;
    routeBranch=branch;
    frameMode=true;
    char game[]="smuta",last[]="6";
    char *args[]={argv[0],argv[1],argv[2],game,argv[3],last,argv[4]};
    int result=routeMain(7,args);
    std::cerr << "branches passed " << passed.size() << '\n';
    if (std::string(argv[4])=="1" && !BranchSpawns::covers({{4,236},{4,244},{4,247},{5,246},{5,255}})) return 1;
    return result || passed.size()!=std::size(branches);
}