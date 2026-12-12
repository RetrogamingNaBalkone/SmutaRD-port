#include "../../src/gameplay.hpp"
#include "../../src/input.hpp"
#include "../../src/scene.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace smutard;

// Keep the installed items, groups and geometry. A first step into an
// adjacent spawn must end at the same position for all frame subdivisions.
static bool compareContact(const World &map, int cell, int dx, int dy) {
    const int neighbor = cell + dy*map.width + dx;
    View reference{};
    int referenceTarget = -1, referenceHealth = 0, referenceKeys = 0;
    std::vector<bool> referenceActive;
    for (int parts : {1,3,5}) {
        auto w = map;
        Gameplay game(w);
        const int before = game.enemyAtCell(neighbor);
        View v{cell%w.width+.5f,cell/w.width+.5f,w.cells[cell].floor+w.eyeHeight,
               (dx || dy) ? std::atan2(float(dy),float(dx)) : 0.f};
        InputFrame in{};
        in.forward = 1;
        in.run = true;
        for (int n=0; n<parts; ++n) {
            game.playFrame(w,v,in,.055f/parts,480,false);
            if (n+1<parts && game.enemyAtCell(neighbor)!=before)
                throw std::runtime_error("Premature plate contact");
        }
        if (parts==1) {
            reference = v;
            referenceTarget = game.enemyAtCell(neighbor);
            referenceHealth = game.health;
            referenceKeys = game.keys;
            referenceActive = game.active;
        } else if (v.x!=reference.x || v.y!=reference.y || v.z!=reference.z ||
                   game.enemyAtCell(neighbor)!=referenceTarget || game.health!=referenceHealth ||
                   game.keys!=referenceKeys || game.active!=referenceActive)
            throw std::runtime_error("Partial frame changed plate contact");
    }
    return referenceTarget >= 0;
}

// Start on either side of the shared plate, cross to its other cell,
// leave the strip and return. Keep the installed world and actor logic.
static void pairedPlate(const World &map) {
    constexpr int symbols[]={232,241,225,222};
    const auto &group=map.objects->encounterGroups[86];
    if (group.size()!=4) throw std::runtime_error("Unexpected group size");
    int ids[4]{};
    for (int i=0;i<4;++i) {
        ids[i]=-1;
        for (std::size_t n=0;n<map.objects->items.size();++n) {
            const auto &actor=map.objects->items[n];
            if (actor.kind==9 && actor.hidden && actor.symbol==symbols[i]) ids[i]=int(n);
        }
        if (ids[i]<0 || static_cast<unsigned char>(group[i])!=symbols[i])
            throw std::runtime_error("Unexpected Smuta 3-1 group");
    }
    for (int parts : {1,3,5}) for (int start : {8,9}) {
        auto w=map;
        Gameplay game(w);
        View view{17.5f,start+.5f,2+w.eyeHeight,0};
        for (int tick=0;tick<48;++tick) {
            InputFrame in{};
            if (tick<7) in.right=start==9 ? 1.f : -1.f;
            else if (tick<17) in.forward=1;
            else if (tick<27) in.forward=-1;
            else if (tick<34) in.right=start==9 ? -1.f : 1.f;
            const int x=int(view.x), y=int(view.y);
            int events=0;
            for (int n=0;n<parts;++n) {
                game.playFrame(w,view,in,.055f/parts,480,false);
                for (const auto &event : game.soundEvents) {
                    if (event.source.role!=SoundSource::Plate && event.source.role!=SoundSource::Door) continue;
                    if (event.source.id!=86 && event.source.id!=66) continue;
                    if (event.name!="SENSOR1.WAV") throw std::runtime_error("Unexpected plate audio");
                    events=events*10+int(event.action)+1;
                }
            }
            int active=0;
            for (int n : ids) active=active*2+game.active[n];
            std::cout << parts << ' ' << start << ' ' << tick << ' ' << x << ' ' << y
                      << ' ' << w.doors.states[66].frame << ' ' << active << ' ' << events << '\n';
        }
    }
}

// Move the return point to each installed door plate. The use edge must
// not itself touch the floor. The next player callback consumes the plate
// once, even if a second death returns the player to that same symbol.
static void returnToPlate(const World &map, const Doors::Sensor &sensor) {
    auto w=map;
    w.spawnX=sensor.x+.5f;
    w.spawnY=sensor.y+.5f;
    Gameplay game(w);
    View view{map.spawnX,map.spawnY,0,0};
    view.z=map.cells[int(view.y)*map.width+int(view.x)].floor+map.eyeHeight;
    auto sounds=[&] {
        return std::count_if(game.soundEvents.begin(),game.soundEvents.end(),[&](const auto &event){
            return event.source.role==SoundSource::Plate && event.source.id==sensor.symbol;
        });
    };
    for (int attempt=0;attempt<2;++attempt) {
        game.health=0;
        game.playFrame(w,view,{},.055f,480,false);
        InputFrame use{};
        use.use=true;
        if (!game.playFrame(w,view,use,.055f,480,false) || sounds() ||
            view.x!=w.spawnX || view.y!=w.spawnY)
            throw std::runtime_error("Premature plate on respawn");
        for (int i=0;i<3;++i) {
            game.playFrame(w,view,{},.055f/3,480,false);
            if (sounds()!=int(!attempt && i==2 && !sensor.sound.empty()))
                throw std::runtime_error("Plate replay on respawn");
        }
        if (!attempt && w.doors.states[sensor.target].phase==DoorState::Closed)
            throw std::runtime_error("Inactive return plate");
    }
}

int main(int argc, char **argv) {
    if (argc==4 && std::string_view(argv[3])=="--pair") {
        pairedPlate(World::load(argv[1],false,3,1));
        return 0;
    }
    if (argc != 3) return 2;
    for (bool rd : {false,true}) {
        int placed = 0, plates = 0, onPlate = 0, adjacent = 0, nearby = 0, shared = 0;
        int fixedKeys=0, healing=0, onPlateItems=0;
        int carriers=0, repeated=0, references=0, onTrigger=0, nextToTrigger=0;
        int spawnOccupants=0, spawnPlates=0, spawnItems=0;
        int signals=0, combined=0, nearDoor=0, missing=0, opened=0, triggered=0;
        int portals = 0, occupied = 0, spawns = 0, doors = 0, groups = 0;
        for (int difficulty = 1; difficulty <= (rd ? 1 : 3); ++difficulty) {
            for (int level = 1; level <= (rd ? 11 : 10); ++level) {
                const auto map = World::load(argv[1+rd],rd,level,difficulty);
                Gameplay initial(map);
                // Keep the installed world. Start at the pickup with no HP
                // to isolate the scheduled contact before a respawn command.
                for (std::size_t n=0;n<map.objects->items.size();++n) {
                    const auto &item=map.objects->items[n];
                    if (item.hidden || item.kind!=3 ||
                        !(item.action==10 || (item.action==0 && item.value>0))) continue;
                    const int cell=int(item.y)*map.width+int(item.x);
                    const bool key=item.action==10;
                    for (int parts:{1,3}) {
                        auto w=map;
                        Gameplay g(w);
                        g.health=0;
                        View v{item.x,item.y,w.cells[cell].floor+w.eyeHeight,0};
                        for (int i=0;i<parts;++i) {
                            if (g.playFrame(w,v,{},.055f/parts,480,false))
                                throw std::runtime_error("Pickup spent a life");
                            if (i+1<parts && (!g.active[n] || g.keys || g.health))
                                throw std::runtime_error("Premature contact at zero HP");
                        }
                        if (g.active[n] || (key ? g.keys!=item.value : g.health!=std::min(item.value,g.maxHealth)))
                            throw std::runtime_error("Missed contact at zero HP on "+std::to_string(level));
                    }
                    if (key) ++fixedKeys;
                    else ++healing;
                    onPlateItems+=map.cells[cell].terrainType==13;
                }
                for (const auto &actor : map.objects->items) {
                    if (actor.kind!=9 || map.objects->drops[actor.drop].action!=10) continue;
                    ++carriers;
                    int count=0;
                    for (const auto &group : map.objects->encounterGroups)
                        count+=std::count(group.begin(),group.end(),char(actor.symbol));
                    references+=count;
                    if (count>1) {
                        ++repeated;
                        std::cout << "Repeated key carrier " << rd << " " << level << "-" << difficulty
                                  << " symbol " << int(actor.symbol) << " calls " << count << '\n';
                    }
                }
                const int start=int(map.spawnY)*map.width+int(map.spawnX);
                spawnOccupants+=initial.enemyAtCell(start)>=0;
                spawnPlates+=map.cells[start].terrainType==13;
                spawnItems+=initial.tracksItemCell(start);
                for (const auto &sensor : map.doors.sensors) {
                    ++signals;
                    returnToPlate(map,sensor);
                    const auto &members = map.objects->encounterGroups[sensor.symbol];
                    combined += !members.empty();
                    int panels = 0;
                    for (const auto &door : map.doors.panels) {
                        if (door.symbol!=sensor.target || door.type!=7 || door.mode==10) continue;
                        ++panels;
                        for (const auto &a : map.objects->items)
                            if (a.kind==9 && members.find(char(a.symbol))!=std::string::npos &&
                                std::abs(int(a.x)-door.x)+std::abs(int(a.y)-door.y)<=1) {
                                ++nearDoor;
                                std::cout << "Near door " << level << '-' << difficulty << " plate "
                                          << sensor.x << ',' << sensor.y << " panel " << door.x << ',' << door.y
                                          << " mode " << door.mode << " actor " << int(a.symbol) << " at "
                                          << int(a.x) << ',' << int(a.y) << " hidden " << a.hidden << '\n';
                            }
                    }
                    if (!panels) ++missing;
                    const auto &tile = map.cells[sensor.y*map.width+sensor.x];
                    auto world = map;
                    Gameplay game(world);
                    View view{sensor.x+.5f,sensor.y+.5f,tile.floor+world.eyeHeight,0};
                    int passable=-1;
                    for (int tick=1;tick<=18;++tick) {
                        game.playFrame(world,view,{},.055f,480,false);
                        if (tick==1)
                            for (std::size_t n=0;n<map.objects->items.size();++n) {
                                const auto &a=map.objects->items[n];
                                if (a.kind!=9 || !a.hidden || members.find(char(a.symbol))==std::string::npos)
                                    continue;
                                if (!game.active[n])
                                    throw std::runtime_error("Door plate failed to place hidden enemy");
                                ++triggered;
                            }
                        const auto &state=world.doors.states[sensor.target];
                        if (passable<0 && state.passable()) passable=tick;
                        if (state.frame!=(tick<13 ? tick : 13))
                            throw std::runtime_error("Unexpected panel frame after door plate");
                    }
                    if (panels && passable==4 && world.doors.states[sensor.target].frame==13) ++opened;
                    else std::cerr << "Plate " << rd << ' ' << level << '-' << difficulty << " at "
                        << sensor.x << ',' << sensor.y << " target " << sensor.target
                        << " panels " << panels << " passable " << passable << '\n';
                }
                for (int i = 0; i < int(map.cells.size()); ++i) {
                    const auto &cell = map.cells[i];
                    if (cell.terrainType == 13 && cell.value >= 0) {
                        ++plates;
                        const auto &members = map.objects->encounterGroups[cell.symbol];
                        bool close = false;
                        for (const auto &actor : map.objects->items) {
                            const int dx = int(actor.x)-i%map.width;
                            const int dy = int(actor.y)-i/map.width;
                            if (!dx && !dy && (actor.kind==3 || actor.kind==10) && !actor.hidden) {
                                ++shared;
                                compareContact(map,i,0,0);
                            }
                            if (actor.kind!=9 || members.find(char(actor.symbol))==std::string::npos) continue;
                            if (map.objects->drops[actor.drop].action==10) {
                                if (!dx && !dy) ++onTrigger;
                                else if (std::abs(dx)<=1 && std::abs(dy)<=1) ++nextToTrigger;
                            }
                            if (!dx && !dy) ++onPlate;
                            else if (dx>=-1 && dx<=1 && dy>=-1 && dy<=1) {
                                ++adjacent;
                                placed += compareContact(map,i,dx,dy);
                                close = true;
                            }
                        }
                        nearby += close;
                    }
                    if (cell.terrainType != 13 || cell.value >= 0) continue;
                    const int dest = map.floors.destinations.at(cell.action);
                    if (dest < 0) throw std::runtime_error("Portal without destination");
                    ++portals;
                    const auto &group = map.objects->encounterGroups[cell.symbol];
                    groups += !group.empty();
                    occupied += initial.enemyAtCell(dest) >= 0;
                    for (const auto &a : map.objects->items)
                        if (a.kind == 9 && int(a.y)*map.width+int(a.x) == dest &&
                            group.find(char(a.symbol)) != std::string::npos) ++spawns;
                    for (const auto &d : map.doors.panels)
                        if (d.y*map.width+d.x == dest || d.y*map.width+d.x == i) ++doors;

                    // Enter at rest. Retain the real floor layout, isolate the
                    // transfer from combat with unrelated actors on the map.
                    auto world = map;
                    View view{i%world.width+.5f,i/world.width+.5f,cell.floor+world.eyeHeight,0};
                    for (int tick = 0; tick < 60 && world.floors.activatedPortal < 0; ++tick)
                        updateFloor(world,view,.055f);
                    if (world.floors.activatedPortal != cell.symbol ||
                        int(view.y)*world.width + int(view.x) != dest)
                        throw std::runtime_error("Missing or displaced portal arrival");
                }
            }
        }
        std::cout << (rd ? "RD" : "Smuta") << " static keys " << fixedKeys << ", healing "
                  << healing << ", on plates " << onPlateItems << '\n';
        std::cout << (rd ? "RD" : "Smuta") << " key carriers " << carriers << ", repeated " << repeated
                  << ", calls " << references << ", on trigger " << onTrigger
                  << ", adjacent " << nextToTrigger << '\n';
        if (missing || opened!=signals || signals!=(rd ? 21 : 270) || combined!=(rd ? 0 : 59) ||
            triggered!=(rd ? 0 : 196) || nearDoor!=(rd ? 0 : 2))
            throw std::runtime_error("Door plate activation differs from installed map survey");
        std::cout << (rd ? "RD" : "Smuta") << " start cells with enemies " << spawnOccupants
                  << ", plates " << spawnPlates << ", items " << spawnItems << '\n';
        std::cout << (rd ? "RD" : "Smuta") << " door signals " << signals << ", combined "
                  << combined << ", summoned " << triggered << ", at doorway " << nearDoor
                  << ", missing " << missing << ", opened " << opened << '\n';
        std::cout << (rd ? "RD" : "Smuta") << " plate cells " << plates << ", spawns on plate "
                  << onPlate << ", neighboring spawns " << adjacent << " from " << nearby
                  << " cells, occupied after step " << placed << ", overlapping items " << shared << '\n';
        std::cout << (rd ? "RD" : "Smuta") << " transfers " << portals << ", occupied " << occupied
                  << ", groups " << groups << ", spawns at exit " << spawns << ", doors " << doors << '\n';
    }
}
