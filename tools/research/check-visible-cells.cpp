#include "../../src/visibility.hpp"
#include "../../src/objects.hpp"
#include <iostream>
#include "gameplay.hpp"
#include "input.hpp"
#include "scene.hpp"
#include <cmath>

static void firstFight(const char *dir, bool rd) {
    using namespace smutard;
    auto w=World::load(dir,rd,1,1);
    const auto &set=*w.objects;
    View v=spawnView(w);
    Gameplay g(w);
    for (int tick=-8;tick<=(rd?35:44);++tick) {
        InputFrame in;
        in.keyboardMovement=true;
        if (tick>=0 && tick<(rd?8:11)) in.right=1;
        else if (tick>=0 && tick<(rd?32:44)) in.forward=1;
        g.playFrame(w,v,in,.055f,rd?480:768,false);
        // Plate spawns happen during the movement pass. Sleeping actors
        // stay in their cells until their first walking callback.
        std::vector<std::pair<int,int>> enemies;
        for (int cell=0;cell<w.width*w.height;++cell) {
            int n=g.enemyAtCell(cell);
            if (n>=0) enemies.emplace_back(cell,g.actors[n].symbol);
        }
        const int yaw=int(std::lround(v.yaw/.01745329252f));
        const int x=std::lround(v.x*w.cellSide), y=std::lround(v.y*w.cellSide);
        std::vector<int> order;
        std::vector<unsigned char> seen;
        collectVisibleCells(w.width,w.height,set.cellSide,set.traceLength,set.sightBoundary,x,y,yaw,order,seen);
        std::cout<<rd<<" fight "<<tick<<' '<<set.traceLength<<' '<<x<<' '<<y<<' '<<yaw<<' ';
        if (enemies.empty()) std::cout<<'-';
        for (auto [cell,symbol]:enemies) std::cout<<cell<<':'<<symbol<<',';
        std::cout<<' ';
        for (auto &e:g.soundEvents)
            if (e.source.role==SoundSource::Wake) std::cout<<e.source.id<<',';
        std::cout<<'-';
        for (const auto &pose:g.cellPoses)
            if (g.actors[pose.actor].kind==9) std::cout<<pose.cell<<',';
        std::cout<<'-';
        for (int cell:order) std::cout<<' '<<cell;
        std::cout<<'\n';
    }
}

// Even a stationary player must reveal the far side on the first opening tick.
static void doorWake(const char *dir) {
    using namespace smutard;
    auto world=World::load(dir,false,1,1);
    auto view=spawnView(world);
    view.x=30.5f;
    view.y=51.5f;
    view.z=world.cells[51*64+30].floor+world.eyeHeight;
    Gameplay game(world);
    for (int tick=0; tick<5; ++tick) {
        if (tick==2) world.doors.useAt(30,49,7);
        game.playFrame(world,view,{},.055f,480,false);
        std::vector<int> wakes;
        for (const auto &s:game.soundEvents)
            if (s.source.role==SoundSource::Wake) wakes.push_back(int(s.source.id));
        const std::vector<int> expected=tick==0 ? std::vector<int>{218} :
                                        tick==2 ? std::vector<int>{252,220} : std::vector<int>{};
        if (wakes!=expected || view.x!=30.5f || view.y!=51.5f)
            throw std::runtime_error("Door wake mismatch "+std::to_string(tick));
    }
}

// Two live fights with a stationary observer. Both maps have a two-panel
// timed door. Only the player position and the initial Use are staged.
static void closingFight(const char *dir, bool rd, int parts) {
    using namespace smutard;
    auto w=World::load(dir,rd,rd?6:9,1);
    auto v=spawnView(w);
    const int symbol=rd?60:72, y=rd?41:27;
    v.x=rd?26.5f:30.5f;
    v.y=y-1.5f;
    v.yaw=1.57079633f;
    v.z=w.cells.at(int(v.y)*w.width+int(v.x)).floor+w.eyeHeight;
    Gameplay game(w);
    const auto &door=w.doors.states[symbol];
    std::size_t incoming[2]{};
    for(int tick=0;tick<=(rd?125:144);++tick) {
        auto check=[&](bool ok,const char *label) {
            if(!ok) throw std::runtime_error(std::string(rd?"RD ":"Smuta ")+label+
                         " tick "+std::to_string(tick)+" parts "+std::to_string(parts));
        };
        if(tick==2) w.doors.useAt(int(v.x),y,7);
        int stops=0, moves=0;
        std::vector<std::size_t> contacts;
        for(int i=0;i<parts;++i) {
            game.playFrame(w,v,{},.055f/parts,480,false);
            for(const auto &event:game.soundEvents) {
                if(event.source.role==SoundSource::Door && event.source.id==std::size_t(symbol)) {
                    stops+=event.action==SoundEvent::Stop;
                    moves+=event.action==SoundEvent::Continue;
                }
                if(event.source.role==SoundSource::Impact && event.action==SoundEvent::Play)
                    contacts.push_back(event.source.id);
            }
        }
        auto seen=[&](int actor) {
            return std::any_of(game.cellPoses.begin(),game.cellPoses.end(),
                               [&](auto &p){return p.actor==actor;});
        };
        if(tick>=100 && tick<=112)
            check(door.phase==DoorState::Closing && door.frame==112-tick && moves==1 && !stops,
                  "closing");
        if(tick==113) check(stops==1 && !moves,"door stop");
        if(tick>=113 && tick<137) check(door.phase==DoorState::Closed,"closed");
        if(rd) {
            if(tick>=112) {
                check(seen(86)==(tick==112),"far enemy");
                check(std::any_of(game.cellPoses.begin(),game.cellPoses.end(),
                                  [&](auto &p){return p.actor==104 && p.y<y;}),"near enemy");
                check(game.health==(tick<120?58:52),"near damage");
            }
            continue;
        }
        if(tick==112) {
            for(const auto &p:game.shots)
                if(p.owner==96 || p.owner==98) incoming[p.owner==98]=p.flightId;
            check(incoming[0] && incoming[1] && incoming[0]!=incoming[1],"incoming pair");
        }
        if(tick>=112) {
            const bool visible=tick==112 || tick>=137;
            check(seen(96)==visible && seen(98)==visible && seen(112),"visibility");
            check(game.health==30,"damage through door");
            if(tick==137) check(door.phase==DoorState::Opening && door.frame==1 && moves==1,"reopen");
        }
        if(tick==115 || tick==116) {
            const auto id=incoming[tick-115];
            check(contacts==std::vector<std::size_t>{id},"impact sound");
            check(std::any_of(game.impacts.begin(),game.impacts.end(),[&](auto &p){
                return p.flightId==id && p.y>=y+1 && p.y<y+1.1f &&
                       p.clip==w.objects->projectiles.at(p.projectileType).wallImpact;
            }),"impact on far side");
        }
    }
}

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    doorWake(argv[1]);
    for(bool rd:{false,true}) for(int parts:{1,2,3,4,5,7,11})
        closingFight(argv[1+rd],rd,parts);
    using namespace smutard;
    for (auto step : visibilitySteps()) std::cout << step.dx*512 << ' ' << step.dy*512 << '\n';
    std::vector<unsigned char> boundary(4096), seen;
    std::vector<int> cells;
    for (int y=0; y<64; ++y)
        for (int x=0; x<64; ++x)
            boundary[y*64+x] = x==1 || x==62 || y==1 || y==62 || (x==38 && 24<y && y<36);
    struct Camera { int limit,x,y; };
    for (auto [limit,x,y] : {Camera{8,16640,16640},{64,16640,16640},{17,16384,16385},{64,18321,13209}})
        for (int yaw : {0,30,45,90,137,180,254,270,359}) {
            collectVisibleCells(64,64,512,limit,boundary,x,y,yaw,cells,seen);
            for (int cell : cells) std::cout << cell << ' ';
            std::cout << '\n';
        }
    for (int rd : {0,1})
        for (int d=1; d<=(rd ? 1 : 3); ++d)
            for (int l=1; l<=(rd ? 11 : 10); ++l) {
                const auto w = World::load(argv[rd+1],rd,l,d);
                const auto &set = *w.objects;
                const int x = int(w.spawnX*w.cellSide), y = int(w.spawnY*w.cellSide);
                const int yaw = int(w.spawnYawDegrees)+90;
                collectVisibleCells(w.width,w.height,set.cellSide,set.traceLength,set.sightBoundary,
                                    x,y,yaw,cells,seen);
                std::cout << rd << ' ' << l << ' ' << d << ' ' << set.traceLength << ' '
                          << x << ' ' << y << ' ' << yaw << ' ';
                for (const auto &tile : w.cells) std::cout << ((tile.sightFlags & 2) != 0);
                for (int cell : cells) std::cout << ' ' << cell;
                std::cout << '\n';
            }
    for (int rd : {0,1}) firstFight(argv[rd+1],rd);
}
