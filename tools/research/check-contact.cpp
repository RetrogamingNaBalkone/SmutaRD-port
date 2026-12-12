#include "sound-check.hpp"
#include "../../src/gameplay.hpp"
#include "../../src/scene.hpp"
#include "../../src/input.hpp"
#include <algorithm>
#include <cmath>
#include <string_view>
#include <iostream>

using namespace smutard;
int main(int argc, char **argv) {
    World world;
    world.width = world.height = 64;
    world.cells.resize(64*64);
    world.eyeHeight = 501.f/512;
    world.cellSide = 512;
    world.doors.playerRadius = 238.f/512;
    world.objects = std::make_shared<ObjectSet>();
    auto &set = *world.objects;
    set.clips.resize(1);
    set.items.resize(1);
    auto &a = set.items.front();
    a.kind = 9;
    a.clip = 0;
    a.sightFlags = 8;
    a.sightHeight = 470;
    a.health = 10;
    const std::string_view mode = argc == 3 ? argv[1] : "";
    const bool walking = mode == "--drop" || mode == "--water-walk" || mode == "--corner-walk";
    const bool water = mode == "--water" || mode == "--water-walk";
    const bool corner = mode == "--corner" || mode == "--corner-walk";
    if (corner || water || mode == "--ledges" || mode == "--drop") {
        set.raisingDead = std::string_view(argv[2]) == "1";
        int high,low,clearance,phase,x,y,z,dx,dy;
        while (std::cin >> high >> low >> clearance >> phase >> x >> y >> z >> dx >> dy) {
            for (int row=19; row<=22; ++row) for (int col=19; col<=22; ++col) {
                auto &c = world.cells[row*64+col];
                c.terrainType = water && row < 21 ? 12 : 0;
                // Corner cases encode the upper quadrants in place of clearance.
                const bool upper = corner ? (clearance & (1 << ((row >= 21)*2 + (col >= 21)))) : row >= 21;
                c.floor = (upper ? high : low)/512.f;
                c.ceiling = c.floor + (corner || upper ? 2048 : clearance)/512.f;
            }
            View v{x/512.f,y/512.f,z/512.f,0};
            v.stepPhase = phase;
            for (int sub=0; sub<(walking ? 3 : 1); ++sub)
                movePlayer(world,v,dx/512.f,-dy/512.f,.055f/3);
            std::cout << std::lround(v.x*512) << ' ' << std::lround(v.y*512) << ' '
                      << std::lround(v.z*512) << '\n';
        }
        return 0;
    }
    if (mode=="--contact-order") {
        world.moveSpeed = 150*.75f/(.055f*512);
        set.raisingDead = std::string_view(argv[2])=="1";
        set.sightBoundary.resize(4096);
        set.exits.resize(4096);
        set.clips[0] = {0,1,0,1};
        set.durationMs = {1000};
        set.frames.resize(1);
        set.frames[0].width = 64;
        set.frames[0].height = 235;
        a.hidden = true;
        a.symbol = 33;
        a.x = 20.5f;
        a.y = 21.5f;
        a.unitsPerPixel = 2.f/512;
        set.items.resize(2);
        auto &trap = set.items[1];
        trap.kind = 3;
        trap.clip = 0;
        trap.x = trap.y = 20.5f;
        trap.value = -10;
        trap.symbol = 37;
        constexpr int cell = 20*64+20;
        for (auto &tile : world.cells) tile.ceiling = 4;
        auto &tile = world.cells[cell];
        tile.symbol = 35;
        tile.terrainType = 13;
        for (int parts : {1,3,5})
        for (int offset : {0,1})
        for (int obstacle : {0,8,16,24})
        for (int pickup : {0,8,16})
        for (int y : {10477,10478,10479,10495,10496,10500,10513,10715,10716,10733,10734,10740,10751})
        for (int running : {0,1}) {
            world.floors = {};
            set.items[0].y = 20.5f + offset;
            set.items[0].sightFlags = obstacle;
            set.encounterGroups[35] = obstacle ? "!" : "";
            tile.sightFlags = pickup ? pickup : 16;
            trap.hidden = !pickup;
            Gameplay game(world);
            View v{20.5f,y/512.f,501.f/512,1.570796327f};
            InputFrame in{};
            in.forward = 1;
            in.run = running;
            for (int n=0; n<parts; ++n) {
                game.playFrame(world,v,in,.055f/parts,480,false);
                if (n+1<parts && (game.health!=100 || game.active[0] || game.active[1]!=bool(pickup)))
                    throw std::runtime_error("Partial frame consumed plate or trap");
            }
            std::cout << offset << ' ' << obstacle << ' ' << pickup << ' ' << y << ' ' << running
                      << ' ' << std::lround(v.y*512) << ' ' << std::lround(v.z*512)
                      << ' ' << game.health << ' ' << game.active[1]
                      << ' ' << (game.enemyAtCell(cell+offset*64)==0) << '\n';
        }
        return 0;
    }
    const bool coastBlock = mode=="--coast-block";
    const bool coastDoor = coastBlock || mode=="--coast-door";
    if (coastDoor || mode=="--stride" || mode=="--coast" || mode=="--coast-plate") {
        const bool plate = coastDoor || mode=="--coast-plate";
        SDL_SetMainReady();
        SDL_setenv("SDL_VIDEODRIVER","dummy",1);
        if (SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
        auto *window = SDL_CreateWindow("stride",0,0,320,240,SDL_WINDOW_HIDDEN);
        if (!window) throw std::runtime_error(SDL_GetError());
        world.moveSpeed = 150*.75f/(.055f*512);
        set.raisingDead = std::string_view(argv[2])=="1";
        if (plate) {
            a.hidden = true;
            a.symbol = 33;
            a.x = a.y = 3.5f;
            set.clips[0] = {0,1,0,1};
            set.durationMs.push_back(1000);
            set.encounterGroups[35] = "!";
            world.doors.sensors.push_back({20,20,35,36,"surface"});
            if (coastDoor) {
                if (coastBlock) {
                    a.x=20.5f;
                    a.y=22.5f;
                    a.unitsPerPixel=2.f/512;
                    set.frames.resize(1);
                    set.frames[0].width=64;
                    set.frames[0].height=235;
                }
                Door panel{};
                panel.x=20; panel.y=21; panel.symbol=36; panel.type=7;
                panel.mode=1; panel.mask=4; panel.delayMs=2000; panel.objectFlags=66;
                world.doors.panels.push_back(panel);
                world.cells[21*64+20].sightDoor=36;
            }
        } else set.items.clear();
        set.sightBoundary.resize(4096);
        set.exits.resize(4096);
        for (auto &tile : world.cells) tile.ceiling = 4;
        {
            Input input(window);
            SDL_Event event{};
            event.type = SDL_WINDOWEVENT;
            event.window.windowID = SDL_GetWindowID(window);
            event.window.event = SDL_WINDOWEVENT_FOCUS_GAINED;
            input.handle(event);
            auto send = [&](SDL_Scancode code,bool down) {
                SDL_Event e{};
                e.type = down ? SDL_KEYDOWN : SDL_KEYUP;
                e.key.windowID = SDL_GetWindowID(window);
                e.key.keysym.scancode = code;
                input.handle(e);
            };
            if (mode!="--stride") {
                auto &tile = world.cells[20*64+20];
                tile.symbol = 35;
                tile.terrainType = plate ? 13 : 12;
                tile.action = plate ? 36 : 1000;
                tile.value = plate ? 2048 : 1;
                set.exits[20*64+20] = !plate;
                set.exitSounds[35] = "surface";
                for (int parts : {1,3,5})
                for (int distance : {1,18,19,64,128,189,190,256,320,384,512,640,768})
                for (int hold : {3,4,6,8})
                for (int running : {0,1}) {
                    world.floors = {};
                    if (coastDoor) world.doors.states[36]={};
                    Gameplay game(world);
                    View v{20.5f,20.f-distance/512.f,501.f/512,1.570796327f};
                    for (int tick=0; tick<(coastDoor ? 186 : 16); ++tick) {
                        const bool forward=tick<hold || (coastDoor && tick>=16 && tick<34);
                        if (coastBlock) send(input.bindings.back,tick>=75 && tick<96);
                        send(input.bindings.forward,forward);
                        send(input.bindings.run,running && forward);
                        game.exitReached = false;
                        for (int n=0; n<parts; ++n)
                            game.playFrame(world,v,input.sample(.055f/parts,480),.055f/parts,480,false);
                        std::cout << distance << ' ' << hold << ' ' << running << ' ' << tick
                                  << ' ' << std::lround(v.y*512) << ' ' << std::lround(v.z*512);
                        if (coastDoor) {
                            const auto &state=world.doors.states[36];
                            std::cout << ' ' << state.frame << ' ' << state.passable() << ' ' << bool(game.active.front()) << '\n';
                            continue;
                        }
                        std::cout << ' ' << (game.soundEvents.size())
                                  << ' ' << (plate ? bool(game.active.front()) : game.exitReached) << '\n';
                    }
                }
            } else {
                for (int parts : {1,3,5})
                for (int key : {16,32,0x80000,0x100000})
                for (int change : {0,16,32,0x80000,0x100000})
                for (int run=0; run<4; ++run)
                for (int hold : {1,4,8}) {
                    world.floors = {};
                    Gameplay game(world);
                    View v{20.5f,20.5f,501.f/512,1.570796327f};
                    for (int tick=0; tick<24; ++tick) {
                        const int mask = tick<hold ? key : tick<hold+7 ? change : 0;
                        send(input.bindings.forward,mask==16);
                        send(input.bindings.back,mask==32);
                        send(input.bindings.left,mask==0x80000);
                        send(input.bindings.right,mask==0x100000);
                        send(input.bindings.run,(run>>(tick>=hold))&1);
                        for (int n=0; n<parts; ++n)
                            game.playFrame(world,v,input.sample(.055f/parts,480),.055f/parts,480,false);
                        std::cout << key << ' ' << change << ' ' << run << ' ' << hold << ' ' << tick
                                  << ' ' << std::lround(v.x*512) << ' ' << std::lround(v.y*512)
                                  << ' ' << std::lround(v.z*512) << '\n';
                    }
                }
            }
        }
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 0;
    }
    if (argc>=3 && std::string_view(argv[1])=="--stream") {
        const int parts = argc==4 ? std::stoi(argv[3]) : 0;
        world.moveSpeed = 150*.75f/(.055f*512);
        set.raisingDead = std::string_view(argv[2])=="1";
        set.items.clear();
        set.sightBoundary.resize(4096);
        set.exits.resize(4096);
        for (auto &tile : world.cells) tile.ceiling = 4;
        for (int value : {500,-500}) {
            for (int i=20*64; i<4096; ++i) {
                auto &tile = world.cells[i];
                tile.symbol = 35;
                tile.terrainType = 12;
                tile.action = 100;
                tile.value = value;
            }
            for (int phase=0; phase<16; ++phase) for (int running : {0,1}) {
                world.floors = {};
                Gameplay game(world);
                int eye = 501+20*std::min(phase,16-phase);
                View v{20.5f,19.5f,eye/512.f,1.570796327f};
                v.stepPhase = phase;
                if (parts < 0) {
                    // Cross tick boundaries without forcing frames to end on them.
                    InputFrame input{};
                    input.forward = 1;
                    input.run = running;
                    for (int ms=0; ms<1100; ms-=parts)
                        game.playFrame(world,v,input,std::min(-parts,1100-ms)*.001f,480,false);
                    std::cout << value << ' ' << phase << ' ' << running << " 19 "
                              << std::lround(v.x*512) << ' ' << std::lround(v.y*512)
                              << ' ' << std::lround(v.z*512) << '\n';
                    continue;
                }
                for (int tick=0; tick<20; ++tick) {
                    if (parts) {
                        InputFrame input{};
                        input.forward = 1;
                        input.run = running;
                        for (int n=0; n<parts; ++n) {
                            game.playFrame(world,v,input,.055f/parts,480,false);
                            if (v.stepPhase != (phase+tick+(n+1==parts))%16)
                                throw std::runtime_error("Missed or premature walk tick");
                        }
                    } else {
                        const int speed = 150*std::min(250,41*(tick+1))/250;
                        const int stride = ((speed<<running)+3)/4;
                        for (int n=0; n<3; ++n) movePlayer(world,v,stride/512.f,0,.055f/3,&game);
                        updateFloor(world,v,.055f,&game);
                    }
                    std::cout << value << ' ' << phase << ' ' << running << ' ' << tick
                              << ' ' << std::lround(v.x*512) << ' ' << std::lround(v.y*512)
                              << ' ' << std::lround(v.z*512) << '\n';
                }
            }
        }
        return 0;
    }
    if (mode=="--water-death") {
        set.raisingDead = std::string_view(argv[2])=="1";
        set.items.clear();
        set.sightBoundary.resize(4096);
        set.exitSounds[35] = set.exitSounds[36] = "surface";
        for (const auto [action,value] : {std::pair{100,500},{100,-500},{102,500},{102,-500},{1000,1},{100,720}}) {
            for (auto &tile:world.cells) {
                tile.ceiling=4;
                tile.symbol=35;
                tile.terrainType=12;
                tile.action=action;
                tile.value=value;
            }
            set.exits.assign(4096,action==1000);
            if (value==720) {
                auto &exit = world.cells[20*64+21];
                exit.symbol=36;
                exit.action=1000;
                exit.value=1;
                set.exits[20*64+21]=true;
            }
            for (int height : {125,501,726}) for (int parts : {1,3,5}) {
                world.floors={};
                Gameplay game(world);
                game.health=0;
                View v{20.5f,20.5f,height/512.f,0};
                for (int tick=0;tick<32 && !game.exitReached;++tick) {
                    for (int i=0;i<parts;++i)
                        game.playFrame(world,v,{},.055f/parts,480,false);
                    std::cout << parts << ' ' << action << ' ' << value << ' ' << height << ' ' << tick
                              << ' ' << std::lround(v.x*512) << ' ' << std::lround(v.y*512)
                              << ' ' << std::lround(v.z*512) << ' ' << bool(exitSoundEvent(game))
                              << ' ' << game.exitReached << '\n';
                }
            }
        }
        return 0;
    }
    if (argc==3 && std::string_view(argv[1])=="--water-audio") {
        set.raisingDead = std::string_view(argv[2])=="1";
        set.items.clear();
        set.sightBoundary.resize(4096);
        set.exits.resize(4096);
        for (auto &tile : world.cells) tile.ceiling = 4;
        auto &tile = world.cells[20*64+20];
        tile.symbol = 35;
        tile.terrainType = 12;
        set.exitSounds[35] = "surface";
        for (int action : {100,102,1000}) for (int value : {500,-500,1}) {
            if ((action==1000)!=(value==1)) continue;
            tile.action = action;
            tile.value = value;
            set.exits[20*64+20] = action==1000;
            for (int eye : {501,661}) for (int height : {eye,eye+225,eye/4,eye/4+1})
            for (int parts : {1,2,5}) {
                world.floors = {};
                Gameplay game(world);
                View v{19.5f,20.5f,eye/512.f,0};
                v.stepPhase = eye==501 ? 0 : 8;
                for (int tick=0; tick<10; ++tick) {
                    if (tick==1 || tick==7) { v.x=v.y=20.5f; v.z=height/512.f; }
                    if (tick==6 || tick==9) { v.x=19.5f; v.y=20.5f; v.z=eye/512.f; }
                    game.exitReached = false;
                    for (int part=0; part<parts; ++part) {
                        game.playFrame(world,v,{},.055f/parts,480,false);
                        if (part+1<parts && (!game.soundEvents.empty() || game.exitReached))
                            throw std::runtime_error("Early floor event");
                    }
                    std::cout << action << ' ' << value << ' ' << eye << ' ' << height << ' ' << tick
                              << ' ' << std::lround(v.x*512) << ' ' << std::lround(v.y*512)
                              << ' ' << std::lround(v.z*512) << ' ' << game.soundEvents.size()
                              << ' ' << bool(exitSoundEvent(game)) << ' ' << game.exitReached << '\n';
                }
            }
        }
        return 0;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--exit-corner") {
        set.raisingDead = std::string_view(argv[2]) == "1";
        int ox, oy, x, y, height;
        while (std::cin >> ox >> oy >> x >> y >> height) {
            auto &nearby = world.cells[(20+oy)*64+20+ox];
            nearby.floor = 64.f/512;
            View v{x/512.f,y/512.f,height/512.f,0};
            std::cout << floorActionActive(world,v) << '\n';
            nearby.floor = 0;
        }
        return 0;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--portal-step") {
        set.raisingDead = std::string_view(argv[2]) == "1";
        auto &src = world.cells[20*64+20];
        src.symbol = 35;
        src.terrainType = 13;
        src.action = 36;
        src.value = -1;
        auto &dest = world.cells[24*64+24];
        src.ceiling = dest.ceiling = 4;
        dest.symbol = 36;
        dest.terrainType = 13;
        for (int phase=0; phase<16; ++phase) for (int walk : {0,1}) {
            world.floors = {};
            world.floors.destinations[36] = 24*64+24;
            View v{20.5f,20.5f,0,0};
            v.stepPhase = phase;
            v.walking = walk;
            v.z = standingEye(world,v)/512.f;
            for (int tick=1; tick<=84; ++tick) {
                if (tick>68) v.walking = true;
                updateFloor(world,v,.055f);
                std::cout << phase << ' ' << walk << ' ' << tick << ' ' << int(v.x) << ' '
                          << standingEye(world,v) << ' ' << std::lround(v.z*512) << ' '
                          << (world.floors.rising ? 2 : world.floors.target >= 0 ? -1 : 0) << '\n';
            }
        }
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--door-edge") {
        Door door{20,20,35,7};
        door.mode = 1;
        door.delayMs = 2000;
        world.doors.panels.push_back(door);
        world.cells[20*64+20].sightDoor = door.symbol;
        int x,y,dx,dy;
        while (std::cin >> x >> y >> dx >> dy) {
            auto &state = world.doors.states[door.symbol];
            state = {};
            state.phase = DoorState::Open;
            state.frame = 13;
            state.closeScheduled = true;
            View v{x/512.f,y/512.f,501.f/512,0};
            world.doors.update(.055f,v.x,v.y);
            movePlayer(world,v,dx/512.f,-dy/512.f,0);
            std::cout << state.frame << ' ' << std::lround(v.x*512) << ' ' << std::lround(v.y*512) << '\n';
        }
        return 0;
    }
    if (argc > 1) {
        set.cellSide = 512;
        a.x = a.y = 20.5f;
        a.muzzleHeight = 1068.f/512;
        a.shotType = 1;
        set.projectiles[1].singleStep = true;
        set.projectiles[1].step = 2;
        if (argc==4 && std::string_view(argv[1]) == "--capacity") {
            for (int rd : {0,1}) for (int level=1; level<=(rd?11:10); ++level)
                for (int difficulty=1; difficulty<=(rd?1:3); ++difficulty) {
                    auto map = World::load(argv[2+rd],rd,level,difficulty);
                    auto &objects = *map.objects;
                    // Keep the installed symbol table, isolate the allocation
                    // and display passes from incidental map contacts.
                    objects.items.clear();
                    objects.initialEnemyAliases.clear();
                    objects.encounterGroups.fill({});
                    objects.clips[0] = {0,1,0,1};
                    objects.durationMs[0] = 1000;
                    auto &type = objects.projectiles[1];
                    type.clip = 0;
                    type.step = 0;
                    type.pixelSize = 1.f/512;
                    Gameplay game(map);
                    View view{17.5f,20.5f,.5f,0};
                    game.shots.assign(257,Shot{20.5f,20.5f,.3f,1,0,0,1});
                    game.update(map,view,{},.055f);
                    Scene scene{};
                    scene.lighting = &map.light;
                    scene.materials.push_back({64,100,{},{}});
                    addActors(scene,view,480,map,game);
                    if (game.shotEvents.size()!=game.shots.size() || game.flightSlots().size()!=game.shots.size())
                        throw std::runtime_error("Extra launch on overflow");
                    std::cout << rd << ' ' << level << ' ' << difficulty << ' ' << objects.reservedSymbols
                              << ' ' << game.shots.size() << ' ' << scene.billboards.size() << std::endl;
                }
            return 0;
        }
        if (std::string_view(argv[1]) == "--layers") {
            set.exits.resize(4096);
            set.traceLength = 12;
            set.sightBoundary.resize(4096);
            a.kind = 6;
            a.unitsPerPixel = 1.f/512;
            Scene scene{};
            scene.lighting = &world.light;
            set.frames.resize(5);
            set.clips.resize(5);
            set.durationMs.assign(5,5000);
            for (int i=0; i<5; ++i) {
                scene.materials.push_back({64,100,{},{}});
                set.frames[i].width = 64;
                set.frames[i].height = 100;
                set.clips[i] = {i,1,0,1};
                auto &type = set.projectiles[i];
                type.clip = i;
                type.pixelSize = 1.f/512;
                type.step = 1.f/512;
                type.singleStep = false;
            }
            set.projectiles[1].wallImpact = 1;
            for (bool rd : {false,true}) {
                set.raisingDead = rd;
                Gameplay game(world);
                View view{17.5f,20.5f,.5f,0};
                for (int i=1; i<=3; ++i)
                    game.shots.push_back({a.x,a.y,i==3?.3f:0.f,1,0,0,i});
                for (int tick=0; tick<2; ++tick) {
                    if (tick) game.shots.push_back({a.x,a.y,.3f,1,0,0,4});
                    game.update(world,view,{},.055f);
                    if (game.impacts.size()!=1 || game.shots.size()!=size_t(tick+1))
                        throw std::runtime_error("Incorrect overlap fixture");
                    beginSprites(scene);
                    addActors(scene,view,480,world,game);
                    std::cout << rd << ' ' << tick;
                    for (auto &sprite : scene.billboards) std::cout << ' ' << sprite.material;
                    std::cout << std::endl;
                }
            }
            return 0;
        }
        if (std::string_view(argv[1]) == "--camera") {
            set.clips[0].count = set.clips[0].framesPerDirection = 1;
            set.frames.resize(1);
            set.frames[0].width = 64;
            set.frames[0].height = 235;
            set.durationMs = {5000};
            set.exits.resize(4096);
            set.traceLength = 12;
            set.sightBoundary.resize(4096);
            a.sound = "wake";
            a.wakeDistance = 10;
            a.unitsPerPixel = 2.f/512;
            a.x = 16.5f;
            Scene scene{};
            scene.lighting = &world.light;
            scene.materials.push_back({64,235,{},{}});
            for (bool rd : {false,true}) {
                set.raisingDead = rd;
                Gameplay game(world);
                View view{20.5f,20.5f,501.f/512,0};
                auto turn = [&](int ms, float yaw, int images, int wakes) {
                    InputFrame input{};
                    input.yawDelta = yaw;
                    game.playFrame(world,view,input,ms*.001f,480,false);
                    for (int repeat=0; repeat<2; ++repeat) {
                        beginSprites(scene);
                        addActors(scene,view,480,world,game);
                        if (int(scene.billboards.size()) != images || int(game.soundEvents.size()) != wakes ||
                            (wakes && game.soundEvents.front().name != "wake") ||
                            game.enemyRadius(0) != (wakes ? 64 : 238))
                            throw std::runtime_error("Incorrect camera sample at " + std::to_string(ms) +
                                " ms, images " + std::to_string(scene.billboards.size()) +
                                ", sounds " + std::to_string(game.soundEvents.size()) +
                                ", radius " + std::to_string(game.enemyRadius(0)));
                    }
                };
                turn(55,0,0,0);
                turn(10,3.14159265f,1,0);
                turn(10,-3.14159265f,0,0);
                turn(34,3.14159265f,1,0);
                turn(1,0,1,1);
            }
            std::cout << "Both camera sequences matched\n";
            return 0;
        }
        if (std::string_view(argv[1]) == "--pursuit") {
            set.clips[0].count = set.clips[0].framesPerDirection = 3;
            set.frames.resize(3);
            for (auto &frame : set.frames) {
                frame.width = 64;
                frame.height = 235;
            }
            set.durationMs = {5000,5000,5000};
            set.exits.resize(4096);
            set.traceLength = 12;
            set.sightBoundary.resize(4096);
            a.sound = "wake";
            a.unitsPerPixel = 2.f/512;
            a.moveStep = 40.f/512;
            auto &type = set.projectiles[1];
            type.clip = 0;
            type.damage = 3;
            type.step = 1.f/512;
            type.singleStep = false;
            int rd, heading, dy, patrol, hit, burst, last, offset, arrival, ticks;
            for (auto &cell : world.cells) cell.ceiling = 4;
            while (std::cin >> rd >> heading >> dy >> patrol >> hit >> burst >> last >> offset >> arrival >> ticks) {
                world.floors={};
                a.x = a.y = 20.5f + offset/512.f;
                world.cells[21*64+21].floor = offset > 0 ? .25f : 0;
                world.cells[19*64+19].floor = offset < 0 ? .25f : 0;
                a.attackClip = 0;
                a.attackSound = "attack";
                set.clips[0].framesPerDirection = last ? 1 : 3;
                set.durationMs[0] = last ? 55 : 5000;
                set.raisingDead = rd;
                a.yawDegrees = heading;
                a.wakeDistance = hit == 1 ? 1 : 6;
                a.patrolTicks = patrol;
                a.burst = burst;
                Gameplay game(world);
                View view{a.x-4,a.y+dy/512.f,501.f/512,std::atan2(float(-dy),2048.f)};
                for (int tick = 0; tick < ticks; ++tick) {
                    const auto &target = game.actors.front();
                    if (arrival && tick==5) {
                        world.spawnX=int(target.x)+.5f;
                        world.spawnY=int(target.y)+.5f;
                        if (arrival%2) {
                            game.health=0;
                            game.lives=2;
                            game.updateDeath(world,view,true,.055f,480);
                        } else {
                            view.x=world.spawnX;
                            view.y=world.spawnY;
                            world.floors.activatedPortal=0;
                        }
                        view.yaw=3.14159265f;
                    }
                    if ((hit == 1 && !tick) || (hit > 1 && tick == hit))
                        game.shots.push_back({target.x,target.y,.5f,1,0,0,1});
                    if (arrival>2 && tick>=6) {
                        InputFrame input{};
                        input.keyboardMovement=true;
                        input.forward=tick==7;
                        const int parts=arrival>4 ? 3 : 1;
                        for (int i=0;i<parts;++i) game.playFrame(world,view,input,.055f/parts,480,false);
                    } else game.update(world,view,{},.055f);
                    const auto &enemy = game.actors.front();
                    std::cout << game.enemyHealth.front() << ' ' << enemy.yawDegrees << ' '
                              << std::lround(enemy.x*512) << ' ' << std::lround(enemy.y*512) << ' '
                              << std::lround(enemy.baseZ*512) + enemy.sightHeight << ' '
                              << (game.enemyAtCell(int(enemy.y)*64+int(enemy.x))==0) << ' '
                              << (!game.soundEvents.empty() && game.soundEvents.front().name == "attack") << '\n';
                    view.yaw = 3.14159265f;
                }
            }
            return 0;
        }
        const bool afterDrop = std::string_view(argv[1]) == "--door-after";
        const bool doorDeath = afterDrop || std::string_view(argv[1]) == "--door-death";
        const bool fatal = doorDeath || std::string_view(argv[1]) == "--fatal";
        const bool doorFlight = doorDeath || std::string_view(argv[1]) == "--door-flight";
        const bool doorGroup = doorFlight || std::string_view(argv[1]) == "--door-group";
        const bool interrupt = doorGroup || fatal || std::string_view(argv[1]) == "--interrupt";
        const bool pressure = std::string_view(argv[1])=="--pressure";
        const bool retire = doorFlight || std::string_view(argv[1])=="--door-retire";
        const bool hostile = std::string_view(argv[1])=="--door-hostile";
        const bool doorAttack = hostile || doorGroup || retire || std::string_view(argv[1])=="--door-attack";
        const bool cycle = std::string_view(argv[1]) == "--attack-cycle";
        const bool volley = cycle || doorAttack || pressure || interrupt || std::string_view(argv[1]) == "--volley";
        const bool frames = volley || std::string_view(argv[1]) == "--actor-frames";
        if (frames || std::string_view(argv[1]) == "--wake") {
            set.clips[0].count = set.clips[0].framesPerDirection = 3;
            set.frames.resize(3);
            set.durationMs = {55,55,55};
            a.attackClip = 0;
            if (frames) {
                for (auto &cell : world.cells) cell.ceiling = 8;
                set.clips = {{0,24,45,3},{24,24,45,3}};
                set.frames.resize(48);
                for (int i=0; i<48; ++i) set.frames[i].width = 50+i;
                set.durationMs.assign(48,55);
                a.attackClip = 1;
            }
            Scene scene{};
            scene.lighting = &world.light;
            if (frames)
                for (auto &frame : set.frames) scene.materials.push_back({frame.width,100,{},{}});
            a.attackSound = "attack";
            set.projectiles[1].clip = 0;
            set.exits.resize(4096);
            set.traceLength = 12;
            set.sightBoundary.resize(4096);
            a.sound = "wake";
            int rd, distance, dy, heading, radius, blocked, ticks;
            while (std::cin >> rd >> distance >> dy >> heading >> radius >> blocked >> ticks) {
                set.raisingDead = rd;
                if (cycle) {
                    const std::vector<int> times = rd ? std::vector<int>(10,40) :
                                                       std::vector<int>{70,70,150,70,70,200};
                    set.clips[1] = {24,int(times.size()),0,int(times.size())};
                    std::copy(times.begin(),times.end(),set.durationMs.begin()+24);
                }
                a.yawDegrees = heading;
                int hiddenTicks = 0;
                if (frames) {
                    int mobile, drop, platform;
                    std::cin >> mobile >> hiddenTicks >> drop >> platform;
                    world.cells[20*64+20].floor = platform ? drop/512.f : 0;
                    a.baseZ = drop/512.f;
                    a.unitsPerPixel = 2.f/512;
                    a.moveStep = mobile ? 40.f/512 : 0;
                    a.burst = mobile && !platform ? 2 : 0;
                    a.patrolTicks = 3;
                }
                a.wakeDistance = radius/512.f;
                int flags = 74;
                int cover = 0, visible = 0, strike = -1, plate = -1;
                int offset = 0, shotHeight = 100, firstFree = 0, freePeriod = 1;
                if (volley) {
                    std::cin >> a.burst >> a.reload >> a.attackFrame >> cover >> visible;
                    a.moveStep = a.moveStep ? 20.f/512 : 0;
                    set.projectiles[1].step = 0;
                    set.projectiles[1].singleStep = false;
                    if (hostile) {
                        auto &p = set.projectiles[1];
                        p.step = 150.f/512;
                        p.damage = 3;
                        p.clip = p.wallImpact = p.actorImpact = 2;
                        set.clips.resize(3);
                        set.clips[2] = {48,3,0,3};
                        set.frames.resize(51);
                        set.durationMs.resize(48);
                        set.durationMs.insert(set.durationMs.end(),{41,82,41});
                        for (int i=48;i<51;++i) {
                            set.frames[i].width = 100;
                            set.frames[i].height = 300;
                        }
                    }
                    if (pressure) {
                        std::cin >> firstFree >> freePeriod;
                        set.reservedSymbols.set();
                    }
                    if (interrupt) {
                        std::cin >> strike >> plate;
                        a.symbol = 33;
                        set.projectiles[2].clip = 0;
                        set.projectiles[2].step = 12.f/512;
                        set.projectiles[2].damage = doorDeath ? 20 : fatal ? 10 : 3;
                        if (fatal) {
                            a.deathSound = "death";
                            a.deathClip = 2;
                            set.clips.resize(3);
                            set.clips[2] = {48,24,45,3};
                            if (a.burst!=1) set.clips[2] = {48,3,0,3};
                            set.frames.resize(72);
                            for (int i=48;i<72;++i) {
                                set.frames[i].width = 50+i;
                                set.frames[i].height = 100;
                            }
                            set.durationMs.resize(72,55);
                            a.drop = 66;
                            set.drops[66].clip = 0;
                            set.drops[66].action = 10;
                            set.drops[66].value = 2;
                            set.drops[66].kind = 3;
                            set.drops[66].sightFlags = 16;
                        }
                        set.encounterGroups[65] = set.encounterGroups[67] = "!";
                        for (auto &frame : set.frames) frame.height = 100;
                    }
                }
                world.cells[20*64+19].sightFlags = blocked ? 0 : 16;
                if (doorAttack) {
                    if (retire) {
                        if (doorFlight) std::cin >> offset >> shotHeight;
                        else std::cin >> strike;
                        const int effect = doorDeath ? 3 : 2;
                        const int first = doorDeath ? 72 : 48;
                        set.projectiles[2].clip = set.projectiles[2].wallImpact = effect;
                        set.projectiles[2].step = 12.f/512;
                        if (doorFlight) {
                            set.projectiles[2].step = 150.f/512;
                            set.projectiles[2].actorImpact = effect;
                        }
                        set.clips.resize(effect+1);
                        set.clips[effect] = {first,3,0,3};
                        set.frames.resize(first+3);
                        set.durationMs.resize(first);
                        set.durationMs.insert(set.durationMs.end(),{41,82,41});
                    }
                    world.doors = {};
                    world.doors.mapWidth = 64;
                    Door panel;
                    panel.x = 19; panel.y = 20; panel.type = 7; panel.symbol = 35;
                    panel.mask = 4; panel.mode = visible; panel.delayMs = 2000;
                    if (hostile) {
                        int corridor;
                        std::cin >> flags >> corridor;
                        for (int y=14;y<=26;++y) if (y!=20) {
                            auto &side = world.cells[y*64+19];
                            side.sightFlags = corridor ? 0 : 16;
                            side.solid = corridor!=0;
                        }
                    }
                    panel.objectFlags = flags;
                    world.doors.panels.push_back(panel);
                    world.cells[20*64+19].sightDoor = 35;
                }
                Gameplay game(world);
                View view{a.x-distance/512.f,a.y+dy/512.f,501.f/512,std::atan2(float(-dy),float(distance))};
                for (int tick = 0; tick < ticks; ++tick) {
                    if (pressure && tick>=firstFree && (tick-firstFree)%freePeriod==0)
                        set.reservedSymbols.reset(255-tick);
                    const bool away = tick > 0 && tick <= hiddenTicks;
                    if (doorAttack) {
                        if (retire && !doorFlight && tick==strike)
                            game.shots.push_back({4.5f,4.5f,-1.f/512,0,1,0,2});
                        game.keys = tick>=cover ? 4 : 0;
                        world.cells[20*64+19].sightFlags = flags;
                    } else if (volley)
                        world.cells[20*64+19].sightFlags = tick>=cover && tick<visible ? 0 : 8;
                    if (interrupt) {
                        auto &tile = world.cells[int(view.y)*64+int(view.x)];
                        tile.symbol = tick==plate ? 65 : 67;
                        tile.terrainType = plate>=0 && (tick==plate || tick==plate+5) ? 13 : 0;
                        if (afterDrop && tick==32 && game.actors.size()>1) {
                            if (a.attackFrame) {
                                View pickup = view;
                                pickup.x = game.actors[1].x;
                                game.update(world,pickup,{},0);
                                if (game.keys!=6 || game.active[1]) throw std::runtime_error("Missed key");
                            }
                            game.shots.push_back({19.5f,10090.f/512,100.f/512,0,1,0,2});
                        }
                        if (doorFlight && tick==strike)
                            game.shots.push_back({19.5f,(10090-offset)/512.f,shotHeight/512.f,0,1,0,2});
                        else if (tick==strike) {
                            const auto &target = game.actors.front();
                            game.shots.push_back({target.x,target.y,.1f,0,0,0,2});
                        }
                    }
                    view.yaw = away ? 3.14159265f : std::atan2(float(-dy),float(distance));
                    if (doorAttack) game.playFrame(world,view,{},.055f,480,false);
                    else game.update(world,view,{},.055f);
                    if (interrupt) {
                        for (const auto &event : game.soundEvents) {
                            if (event.name!="wake" && event.name!="attack" && event.name!="death") continue;
                            auto role = event.name=="wake" ? SoundSource::Wake :
                                        event.name=="attack" ? SoundSource::Attack : SoundSource::Death;
                            if (event.source.role!=role || event.source.id!=33)
                                throw std::runtime_error("Plate changed the actor voice");
                        }
                    }
                    if (volley) {
                        auto launches = std::count_if(game.shotEvents.begin(),game.shotEvents.end(),
                            [](const Shot &shot) { return shot.hostile; });
                        int displayed = -1;
                        for (const auto &pose : game.cellPoses)
                            if (pose.actor==0) { displayed=pose.frame; break; }
                        std::cout << displayed << ' ' << launches
                                  << ' ' << soundCount(game, "attack")
                                  << ' ' << std::lround(game.actors[0].x*512)
                                  << ' ' << std::lround(game.actors[0].y*512)
                                  << ' ' << game.actors[0].yawDegrees;
                        if (doorAttack) std::cout << ' ' << world.doors.states[35].frame;
                        if (hostile) {
                            std::cout << ' ' << game.health << ' ' << game.shots.size()+game.impacts.size();
                            std::vector<std::array<long,6>> live;
                            auto record = [&](const auto &obj, int impact, int frame) {
                                live.push_back({long(obj.flightId),impact,frame-48,std::lround(obj.x*512),
                                                std::lround(obj.y*512),std::lround(obj.z*512)});
                            };
                            for (const auto &shot : game.shots) record(shot,0,shot.frame(set,view));
                            for (const auto &hit : game.impacts) record(hit,1,hit.frame);
                            std::sort(live.begin(),live.end());
                            for (const auto &row : live) for (auto v : row) std::cout << ' ' << v;
                        }
                        if (doorFlight) {
                            auto position = [](const auto &obj) {
                                std::cout << ' ' << std::lround(obj.x*512) << ' ' << std::lround(obj.y*512)
                                          << ' ' << std::lround(obj.z*512);
                            };
                            if (!game.impacts.empty()) {
                                const auto &hit=game.impacts.front();
                                std::cout << ' ' << hit.frame-(doorDeath ? 72 : 48) << " 1";
                                position(hit);
                            } else {
                                auto shot=std::find_if(game.shots.begin(),game.shots.end(),[](const Shot &s){return s.type==2;});
                                if (shot==game.shots.end()) std::cout << " -1 -1 0 0 0";
                                else {
                                    std::cout << ' ' << shot->frame(set,view)-(doorDeath ? 72 : 48) << " 0";
                                    position(*shot);
                                }
                            }
                        } else if (retire) std::cout << ' ' << (game.impacts.empty() ? -1 : game.impacts.front().frame-48);
                        if (interrupt)
                            std::cout << ' ' << game.enemyHealth[0] << ' ' << game.kills << ' '
                                      << soundCount(game, "wake");
                        if (doorGroup) {
                            for (const auto &pose : game.cellPoses)
                                if (pose.actor==0) std::cout << ' ' << pose.frame << ' ' << std::lround(pose.x*512)
                                          << ' ' << std::lround(pose.y*512) << ' ' << std::lround(pose.baseZ*512);
                        }
                        if (pressure) {
                            std::cout << ' ' << game.cellPoses.size() << ' ' << game.enemyContactFrame(0);
                            for (const auto &p : game.shotEvents) {
                                int yaw = int(std::lround(std::atan2(p.dy,p.dx)*180/3.14159265359));
                                int pitch = int(std::lround(std::asin(p.dz)*180/3.14159265359));
                                std::cout << ' ' << (yaw+270)%360 << ' ' << (pitch+360)%360;
                            }
                        }
                        if (doorDeath) {
                            int sequence=0, aliases=0, firstCell=-1, lastCell=-1;
                            for (const auto &event : game.soundEvents) {
                                if (event.source.id!=33) continue;
                                if (event.source.role==SoundSource::Wake) sequence=10*sequence+1;
                                if (event.source.role==SoundSource::Attack)
                                    sequence=10*sequence+(event.action==SoundEvent::Stop ? 4 : 2);
                                if (event.source.role==SoundSource::Death) sequence=10*sequence+3;
                            }
                            for (int c=0;c<4096;++c) if (game.enemyAtCell(c)==0) {
                                if (!aliases++) firstCell=c;
                                lastCell=c;
                            }
                            std::cout << ' ' << sequence << ' ' << aliases << ' ' << firstCell << ' ' << lastCell
                                      << ' ' << game.enemyContactFrame(0) << ' ' << game.enemyRadius(0);
                            int keyX = -1, firstKey = -1, lastKey = -1, count = 0;
                            for (std::size_t n=1; n<game.actors.size(); ++n) {
                                if (!game.active[n]) continue;
                                int cell = int(game.actors[n].y)*64+int(game.actors[n].x);
                                if (cell/64==20) keyX=cell%64;
                                firstKey = count ? std::min(firstKey,cell) : cell;
                                lastKey = std::max(lastKey,cell);
                                ++count;
                            }
                            if (afterDrop) std::cout << ' ' << count << ' ' << firstKey << ' ' << lastKey;
                            if (keyX==19 && (!world.doors.panels.empty() || world.doors.blocks(19.5f,20.5f,0) ||
                                             !world.doors.replaced(20*64+19)))
                                throw std::runtime_error("Door still present after key drop");
                            std::cout << ' ' << keyX;
                        } else if (fatal) {
                            int stops=0;
                            for (std::size_t i=0; i<game.soundEvents.size(); ++i) {
                                const auto &e=game.soundEvents[i];
                                if (e.action!=SoundEvent::Stop) continue;
                                ++stops;
                                if (!i || e.name!="attack" || e.source.role!=SoundSource::Attack ||
                                    e.source.id!=33 || game.soundEvents[i-1].name!="death")
                                    throw std::runtime_error("Expected attack stop after death sound");
                            }
                            if (stops!=int(tick==strike)) throw std::runtime_error("Unexpected stop count");
                            std::cout << ' ' << (game.actors.size()>1);
                        }
                        std::cout << '\n';
                        continue;
                    }
                    const int event = game.soundEvents.empty() ? 0 : game.soundEvents.front().name == "wake" ? 1000 : 2000;
                    if (frames) {
                        beginSprites(scene);
                        addActors(scene,view,480,world,game);
                        if (scene.billboards.size() != game.cellPoses.size())
                            throw std::runtime_error("Missing or repeated pose in projected scene");
                        for (size_t i=0; i<game.cellPoses.size(); ++i)
                            if (scene.billboards[i].material != size_t(game.cellPoses[i].frame))
                                throw std::runtime_error("Wrong sprite in projected scene");
                        auto &enemy = game.actors.front();
                        std::cout << enemy.yawDegrees << ' ' << std::lround(enemy.x*512) << ' '
                                  << std::lround(enemy.y*512) << ' ' << game.enemyRadius(0)
                                  << ' ' << game.enemyContactFrame(0) << ' ' << std::lround(enemy.baseZ*512);
                        for (const auto &pose : game.cellPoses)
                            std::cout << ' ' << pose.frame << ' ' << std::lround(pose.x*512)
                                      << ' ' << std::lround(pose.y*512) << ' ' << std::lround(pose.baseZ*512);
                        std::cout << '\n';
                    } else std::cout << game.actors.front().yawDegrees + event << '\n';
                }
            }
            return 0;
        }
        if (std::string_view(argv[1]) == "--sight") {
            int rd, heading, height, flags, base, eye, phase;
            float dx,dy;
            auto &wall = world.cells[21*64+20];
            while (std::cin >> rd >> dx >> dy >> heading >> height >> flags >> base >> eye >> phase) {
                set.raisingDead = rd;
                a.baseZ = (height-a.sightHeight)/512.f;
                wall.sightFlags = flags;
                wall.sightHeight = base;
                wall.sightDoor = phase < 0 ? -1 : 35;
                if (phase >= 0) {
                    auto &door=world.doors.states[35];
                    door.phase=phase==0 ? DoorState::Closed : phase<=3 ? DoorState::Opening :
                               phase==4 ? DoorState::Open : DoorState::Closing;
                    door.frame=phase<2 ? 0 : phase==2 ? 1 : phase==3 ? 4 : phase==4 ? 8 : 3;
                    wall.sightFlags=66;
                }
                Gameplay game(world);
                View view{a.x+dx/512.f,a.y+dy/512.f,eye/512.f,0};
                std::cout << game.enemySeesPlayer(world,view,0,heading) << '\n';
            }
            return 0;
        }
        int rd, dx, dy, floor, eye;
        while (std::cin >> rd >> dx >> dy >> floor >> eye) {
            set.raisingDead = rd;
            Gameplay game(world);
            View view{a.x+dx/512.f,a.y+dy/512.f,(floor+eye+200)/512.f,0};
            view.stepPhase = (eye-501)/20;
            world.cells[int(view.y)*64+int(view.x)].floor = floor/512.f;
            std::cout << (game.enemyPitch(world,view,0)+360)%360 << '\n';
        }
        return 0;
    }
    int ox,oy,x,y,dx,dy;
    while (std::cin >> ox >> oy >> x >> y >> dx >> dy) {
        a.x = 20.5f+ox;
        a.y = 20.5f+oy;
        Gameplay game(world);
        View v{x/512.f,y/512.f,501.f/512,0};
        movePlayer(world,v,dx/512.f,-dy/512.f,0,&game);
        std::cout << std::lround(v.x*512) << ' ' << std::lround(v.y*512) << '\n';
    }
}
