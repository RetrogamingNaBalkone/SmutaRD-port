#include "sound-check.hpp"
#include "../../src/gameplay.hpp"
#include "../../src/input.hpp"
#include "../../src/scene.hpp"
#include <algorithm>
#include <cmath>
#include <string_view>
#include <iostream>
#include <stdexcept>

using namespace smutard;

// Feed the installed group strings through the same event as portal arrival.
// No time elapses between calls, so each repeated mobile enemy is still alive.
static void checkGroups(const char *dir, bool rd) {
    int deaths = 0, directional = 0;
    int refs = 0, repeats = 0, maxStationary = 0, maxMobile = 0;
    for (int difficulty = 1; difficulty <= (rd ? 1 : 3); ++difficulty) {
        for (int level = 1; level <= (rd ? 11 : 10); ++level) {
            auto world = World::load(dir,rd,level,difficulty);
            auto &set = *world.objects;
            Gameplay game(world);
            View view{world.spawnX,world.spawnY,.5f,0};
            for (const auto &actor : set.items) {
                if (actor.kind != 9 || actor.deathClip < 0) continue;
                ++deaths;
                directional += set.clips[actor.deathClip].angleStep > 0;
            }
            int calls[256]{};
            int expected = 0;
            for (int sensor = 0; sensor < 256; ++sensor) {
                const auto &group = set.encounterGroups[sensor];
                if (group.empty()) continue;
                world.floors.activatedPortal = sensor;
                game.update(world,view,{},0);
                for (unsigned char symbol : group) {
                    const auto it = std::find_if(set.items.begin(),set.items.end(),[&](const auto &a) {
                        return a.kind == 9 && a.symbol == symbol;
                    });
                    if (it == set.items.end() || game.enemyHealth[it-set.items.begin()] != it->health)
                        throw std::runtime_error("Missing or damaged sensor actor");
                    if (calls[symbol] && it->moveStep > 0) ++expected;
                    auto &peak = it->moveStep > 0 ? maxMobile : maxStationary;
                    peak = std::max(peak,++calls[symbol]);
                    ++refs;
                }
                if (game.kills != expected) throw std::runtime_error("Unexpected sensor kill count");
            }
            repeats += expected;
        }
    }
    std::cerr << (rd ? "RD" : "Smuta") << " directional death clips " << directional << "/" << deaths
              << ", group references " << refs
              << ", live mobile repeats " << repeats << ", max calls stationary/mobile " << maxStationary << "/" << maxMobile << '\n';
}

static void checkReplacedDoor() {
    Doors doors;
    Door panel{};
    panel.type = 7;
    panel.symbol = 35;
    panel.x = 19;
    panel.y = 20;
    panel.mode = 1;
    panel.delayMs = 2000;
    panel.sound = "open";
    doors.panels.push_back(panel);
    doors.useAt(19,20,0);
    for (int i=0; i<10; ++i) doors.update(.055f,0,0);
    doors.takeSounds();
    doors.replaceWithKey(20*64+19);
    for (int i=0; i<120; ++i) doors.update(.055f,0,0);
    const auto events = doors.takeSounds();
    const auto &state = doors.states[panel.symbol];
    if (state.frame!=13 || state.phase!=DoorState::Open || !doors.faces().empty() ||
        doors.blocks(19.5f,20.5f,0) || events.size()!=4 || events.back().action!=DoorSound::Stop)
        throw std::runtime_error("Replacing the final panel interrupted its opening timer");
}

static void cameraFall(const char *dir, bool rd) {
    auto world=World::load(dir,rd);
    const auto floor=world.cells.at(int(world.spawnY)*world.width+int(world.spawnX)).floor;
    const auto eye=std::lround(world.eyeHeight*world.cellSide);
    for (int h : {200,480,768,1080,2160}) for (int start : {-h/3,0,h/3}) {
        auto map=world;
        Gameplay game(map);
        game.health=0;
        View view{map.spawnX,map.spawnY,floor+map.eyeHeight,0};
        view.setHorizon(start,h);
        InputFrame input{};
        input.yawDelta=1;
        input.horizon=-start;
        std::cout << rd << ' ' << h << ' ' << start << ' ' << eye;
        for (int i=0;i<40;++i) {
            int play=0, stop=0;
            for (float dt:{.040f,.015f}) {
                game.playFrame(map,view,input,dt,h,false);
                for (const auto &event:game.soundEvents) {
                    if (event.name!=world.playerHurtSound || !(event.source==SoundSource{})) continue;
                    play += event.action==SoundEvent::Play;
                    stop += event.action==SoundEvent::Stop;
                }
            }
            if (view.yaw!=0 || game.health) throw std::runtime_error("Input while falling");
            std::cout << ' ' << std::lround((view.z-floor)*map.cellSide) << ' ' << view.horizon << ' ' << play << ' ' << stop;
        }
        std::cout << '\n';
        game.playFrame(map,view,{},.055f,480,false);
        if (view.horizon!=160) throw std::runtime_error("Wrong horizon after resizing");
        input.use=true;
        if (!game.playFrame(map,view,input,.055f,480,false) || view.horizon || game.lives!=4 || game.health!=100)
            throw std::runtime_error("Failed to revive");
    }
}

// Keep the initial and destination cells in view across the return. Object
// 33 occupies the destination, 35 represents a stale occupant at the old cell.
static void respawnCells(const char *dir, bool rd) {
    auto w=World::load(dir,rd);
    auto &set=*w.objects;
    auto it=std::find_if(set.items.begin(),set.items.end(),[](auto &a){return a.kind==9;});
    if (it==set.items.end()) throw std::runtime_error("Need a monster");
    auto enemy=*it;
    enemy.moveStep=enemy.wakeDistance=0;
    enemy.attackClip=-1;
    enemy.patrolTicks=0;
    enemy.baseZ=0;
    enemy.health=29;
    enemy.sightFlags=0;
    enemy.hidden=false;
    set.initialEnemyAliases.clear();
    w.cells.assign(w.cells.size(),Cell{});
    for (auto &c:w.cells) c.ceiling=8;
    set.exits.assign(w.cells.size(),false);
    set.sightBoundary.assign(w.cells.size(),0);
    set.traceLength=16;
    w.doors={};
    const int side=int(w.cellSide), old=20*w.width+20;
    for (int delta : {0,1,2,-1,64,-64}) for (int flags=0;flags<4;++flags)
    for (int lives : {1,2,5}) for (int fraction : {0,256,511}) {
        const int dest=old+delta;
        w.spawnX=dest%w.width+float(fraction)/side;
        w.spawnY=dest/w.width+float(511-fraction)/side;
        w.spawnYawDegrees=-90;
        w.floors={};
        set.items.clear();
        for (auto [cell,slot] : {std::pair{dest,33},{old,35},{old+4,36}}) {
            if ((slot==33 && !(flags&1)) || (slot==35 && (!(flags&2) || dest==old))) continue;
            enemy.x=cell%w.width+.5f;
            enemy.y=cell/w.width+.5f;
            enemy.symbol=slot;
            set.items.push_back(enemy);
        }
        set.initialEnemyAliases.clear();
        if (flags&1) set.initialEnemyAliases.emplace_back(old+3,0);
        auto key=enemy;
        key.kind=3;
        key.action=10;
        key.value=2;
        key.symbol=37;
        key.x=w.spawnX;
        key.y=w.spawnY;
        set.items.push_back(key);
        Gameplay g(w);
        View v{20.5f,20.5f,w.eyeHeight,0};
        g.health=0;
        g.lives=lives;
        g.playFrame(w,v,{},.055f,480,false);
        InputFrame use{};
        use.use=true;
        const bool returned=g.playFrame(w,v,use,.055f,480,false);
        auto layer=[&](int cell) {
            const int n=g.enemyAtCell(cell);
            if (n>=0) return int(g.actors[n].symbol);
            return cell==int(v.y)*w.width+int(v.x) ? 34 : 32;
        };
        std::cout << rd << ' ' << delta << ' ' << flags << ' ' << lives << ' ' << fraction << ' '
                  << returned << ' ' << g.health << ' ' << g.lives << ' ' << std::lround(v.x*side)
                  << ' ' << std::lround(v.y*side) << ' ' << layer(old) << ' ' << layer(dest)
                  << ' ' << layer(old+3) << ' ' << layer(old+4) << ' ' << g.kills << '\n';
        if (!returned) continue;
        for (size_t n=0;n+1<g.actors.size();++n)
            if (g.enemyHealth[n]!=29 || !g.active[n]) throw std::runtime_error("Spawn changed enemy");
        // When start and death coincide, the scheduled callback already
        // sampled this key at zero HP, before the use edge.
        if (g.keys!=(old==dest ? 2 : 0) || g.active.back()!=(old!=dest))
            throw std::runtime_error("Key contact at the wrong tick");
        if ((flags&1) && g.enemyAtCell(old+3)!=0) throw std::runtime_error("Lost alias");
        if (!g.movingLayerAllows(dest,470) || !g.movingLayerAllows(old,470,true))
            throw std::runtime_error("Occupied after respawn");
        std::vector<Gameplay::CellPose> temp;
        for (auto &p:g.posesForView(w,v,temp))
            if ((p.cell==old || p.cell==dest) && g.actors[p.actor].kind==9)
                throw std::runtime_error("Cached pose after respawn");
        g.playFrame(w,v,{},.055f,480,false);
        if (g.keys!=2 || g.active.back()) throw std::runtime_error("Key lost on respawn");
    }
}

static void healDuringFall(const char *dir, bool rd, Input &input) {
    auto w=World::load(dir,rd);
    auto &set=*w.objects;
    auto found=std::find_if(set.items.begin(),set.items.end(),[](auto &a) {
        return a.kind==3 && !a.action && a.value>0;
    });
    if (found==set.items.end()) throw std::runtime_error("Need healing pickup");
    auto item=*found;
    item.hidden=false;
    item.x=item.y=20.5f;
    w.cells.assign(w.cells.size(),Cell{});
    for (auto &tile:w.cells) tile.ceiling=4;
    set.initialEnemyAliases.clear();
    set.sightBoundary.assign(w.cells.size(),0);
    set.exits.assign(w.cells.size(),false);
    w.doors={};
    w.spawnX=w.spawnY=10.5f;
    w.eyeHeight=501.f/512;
    w.moveSpeed=0;
    auto &type=set.projectiles[2];
    type.singleStep=false;
    type.damage=1;
    type.step=12.f/512;
    for (int height:{200,480,768,1080,2160}) for (int initial:{-66,0,53})
    for (int fall:{0,1,3,7,23,40}) for (int heal:{10,40,100}) for (bool use:{false,true}) {
        w.floors={};
        item.value=heal;
        set.items={item};
        Gameplay game(w);
        game.health=0;
        game.lives=3;
        View v{20.5f,20.5f,w.eyeHeight,0};
        input.sample(0,height,false);
        input.restoreLook(initial,initial);
        v.setHorizon(initial,height,initial);
        for (int i=0;i<fall;++i) game.updateDeath(w,v,false,.055f,height);
        if (game.playFrame(w,v,{},.055f,height,false) || game.health!=heal)
            throw std::runtime_error("Missed healing during fall");
        for (int i=0;i<3;++i) {
            const bool waiting=game.awaitingUse();
            auto in=input.sample(.055f,height,!waiting);
            in.use=i==1 && use;
            in.forward=!in.use;
            if (i==2) game.shots.push_back({v.x,v.y,.2f,0,1,0,2,0,true});
            game.playFrame(w,v,in,.055f,height,false);
            if (waiting && !game.awaitingUse()) input.restoreLook(v.horizon,v.pitchHalfDegrees);
            if (game.awaitingUse()!=(fall && !(use && i>=1)))
                throw std::runtime_error("Wrong control state after healing");
            std::cout << rd << ' ' << fall << ' ' << heal << ' ' << use << ' ' << game.health
                      << ' ' << standingEye(w,v) << ' ' << v.horizon << ' ' << v.pitchHalfDegrees << ' ' << game.lives << '\n';
        }
        game.health=0;
        const bool returned=game.playFrame(w,v,{},.055f,height,false);
        std::cout << rd << ' ' << fall << ' ' << heal << ' ' << use << ' '
                  << returned << ' ' << game.lives << '\n';
    }
}

static void checkSpawnViews(const char *dir, bool rd) {
    int cases=0;
    for (int level=1;level<=(rd?11:10);++level) for (int difficulty=1;difficulty<=(rd?1:3);++difficulty) {
        auto w=World::load(dir,rd,level,difficulty);
        const auto initialDoors=w.doors;
        const auto initialFloors=w.floors;
        const int cell=int(w.spawnY)*w.width+int(w.spawnX);
        const auto floor=w.cells.at(cell).floor;
        auto checkPose=[&](const View &v) {
            if (v.x!=w.spawnX || v.y!=w.spawnY || v.z!=floor+w.eyeHeight ||
                std::abs(std::remainder(v.yaw-(w.spawnYawDegrees+90.f)*.01745329252f,6.28318530718f))>1.e-6f ||
                v.walking || v.stepPhase ||
                v.tickStart || v.movementTime || v.horizon || v.pitchHalfDegrees || v.stepBias)
                throw std::runtime_error("Invalid spawn pose on level "+std::to_string(level));
        };
        for (int parts:{1,2,3,4,5,7,11}) {
            w.doors=initialDoors;
            w.floors=initialFloors;
            Gameplay g(w);
            View v=spawnView(w);
            checkPose(v);
            // Smuta can carry zero HP to another level. For RD this is
            // an injected death at spawn, not a saved inventory value.
            g.health=0;
            g.lives=2;
            const int eye=std::lround(w.eyeHeight*w.cellSide);
            const int stopTick=(eye-eye/4)/16+1;
            for (int tick=1;tick<=stopTick+1;++tick) {
                int starts=0,stops=0;
                for (int i=0;i<parts;++i) {
                    g.playFrame(w,v,{},.055f/parts,480,false);
                    for (const auto &event:g.soundEvents) if (event.name==w.playerHurtSound) {
                        starts+=event.action==SoundEvent::Play;
                        stops+=event.action==SoundEvent::Stop;
                    }
                }
                if (starts!=(tick==1) || stops!=(tick==stopTick))
                    throw std::runtime_error("Invalid entry voice on level "+std::to_string(level)+
                                             " tick "+std::to_string(tick));
                if (std::lround((v.z-floor)*w.cellSide)!=std::max(eye/4,eye-16*tick))
                    throw std::runtime_error("Invalid entry fall on level "+std::to_string(level));
            }
            InputFrame use;
            use.use=true;
            if (!g.playFrame(w,v,use,.055f,480,false) || g.health!=g.maxHealth || g.lives!=1)
                throw std::runtime_error("Missing respawn");
            checkPose(v);
            for (int i=0;i<parts;++i) g.playFrame(w,v,{},.055f/parts,480,false);
            checkPose(v);
            ++cases;
        }
    }
    std::cout<<(rd?"RD":"Smuta")<<" spawn and respawn "<<cases<<" cases\n";
}

int main(int argc, char **argv) {
    if (argc==4 && std::string_view(argv[3])=="--spawn") {
        for (int rd:{0,1}) checkSpawnViews(argv[rd+1],rd!=0);
        return 0;
    }
    if (argc==4 && std::string_view(argv[3])=="--heal") {
        SDL_SetMainReady();
        SDL_setenv("SDL_VIDEODRIVER","dummy",1);
        if (SDL_Init(SDL_INIT_VIDEO)) throw std::runtime_error(SDL_GetError());
        auto *window=SDL_CreateWindow("heal",0,0,320,240,SDL_WINDOW_HIDDEN);
        if (!window) throw std::runtime_error(SDL_GetError());
        {
            Input input(window,false);
            for (int rd : {0,1}) healDuringFall(argv[rd+1],rd!=0,input);
        }
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 0;
    }
    if (argc==4 && std::string_view(argv[3])=="--respawn") {
        for (int rd : {0,1}) respawnCells(argv[rd+1],rd!=0);
        return 0;
    }
    if (argc==4 && std::string_view(argv[3])=="--camera") {
        for (int rd : {0,1}) cameraFall(argv[rd+1],rd!=0);
        return 0;
    }
    checkReplacedDoor();
    const bool keyContact = argc == 4 && std::string_view(argv[3]) == "--key-contact";
    const bool shared = keyContact || (argc == 4 && std::string_view(argv[3]) == "--shared");
    const bool drops = argc == 4 && std::string_view(argv[3]) == "--drops";
    const bool layer = argc == 4 && std::string_view(argv[3]) == "--static";
    const bool barrels = argc == 4 && std::string_view(argv[3]) == "--barrels";
    if (!shared && !drops && !layer && !barrels && argc != 3) return 2;
    for (int rd : {0,1}) {
        if (layer && rd!=int(std::string_view(argv[2])=="1")) continue;
        if (!shared && !drops && !layer && !barrels) checkGroups(argv[rd+1],rd != 0);
        auto world = World::load(argv[layer ? 1 : rd+1],rd != 0);
        auto &set = *world.objects;
        auto it = std::find_if(set.items.begin(),set.items.end(),[&](const auto &a) {
            return a.kind == 9 && a.moveStep && a.deathClip >= 0 &&
                   set.clips[a.deathClip].count >= 3;
        });
        if (it == set.items.end()) throw std::runtime_error("No test actor");
        auto enemy = *it;
        enemy.x = 24.5f;
        enemy.y = 20.5f;
        enemy.baseZ = 0;
        enemy.health = 1;
        enemy.hidden = false;
        enemy.wakeDistance = 10;
        auto &drop = set.drops[enemy.drop];
        drop.kind = 3;
        drop.action = 0;
        drop.clip = enemy.clip;
        drop.value = 10;
        set.items = {enemy};
        set.initialEnemyAliases.clear();
        set.sightBoundary.assign(world.cells.size(),0);
        set.traceLength = 16;
        world.cells.assign(world.cells.size(),Cell{});
        world.doors = {};
        auto &death = set.clips[enemy.deathClip];
        death.count = death.framesPerDirection = 3;
        death.angleStep = 0;
        auto &parent = set.projectiles[2];
        parent.singleStep = false;
        parent.step = 12.f/world.cellSide;
        parent.damage = 10;
        parent.actorImpact = parent.clip;
        auto &flight = set.clips[parent.clip];
        for (int i = 0; i < flight.count; ++i) set.durationMs[flight.firstFrame+i] = 1000;
        for (auto id : {enemy.clip,enemy.deathClip}) {
            int first = set.clips[id].firstFrame;
            set.durationMs[first] = 55;
            set.durationMs[first+1] = 0;
            set.durationMs[first+2] = 100;
        }
        if (shared) {
            for (auto &tile:world.cells) tile.ceiling=4;
            world.spawnX=enemy.x;
            world.spawnY=enemy.y;
            world.eyeHeight=501.f/512;
            world.moveSpeed=0;
            set.exits.assign(world.cells.size(),false);
            parent.damage=7;
            auto &plate=world.cells[20*64+24];
            if (keyContact) {
                set.items[0].symbol=33;
                set.items[0].wakeDistance=0;
                set.items[0].moveStep=.00001f;
                set.items[0].attackClip=-1;
                drop.action=10;
                drop.value=2;
                // Same 300-pixel sprite at two units per pixel as the PE fixture.
                drop.unitsPerPixel=2.f/512;
                const auto &clip=set.clips[drop.clip];
                for (int i=0;i<clip.count;++i) set.frames[clip.firstFrame+i].height=300;
                set.encounterGroups[35]="!";
            }
            // Arrive after removal, during death, or immediately before
            // the next flight. Odd arrivals respawn, even ones use a portal.
            for (int parts:{1,3,5}) for (int item:{2,10,-10}) for (int hp:{100,7,5,0}) for (int arrival:{0,1,2,3,4}) for (int move:{0,1,2,3,4})
            for (int z:{100,299,300,500,700,720,721,722,740,741,742,750}) {
                if (!keyContact && (hp!=100 || item!=2 || parts!=1)) continue;
                if (arrival>=3 && move) continue;
                if (keyContact && (arrival>1 || move>1 || (!hp && move))) continue;
                plate={};
                plate.ceiling=4;
                world.floors={};
                Gameplay game(world);
                View view{20.5f,20.5f,world.eyeHeight,0};
                game.shots.push_back({enemy.x,enemy.y,.2f,0,0,0,2});
                game.update(world,view,{},.055f);
                if (game.enemyHealth[0] || !game.active[0]) throw std::runtime_error("Need pending death");
                auto arrive=[&] {
                    if (!(arrival%2) && arrival) {
                        view.x=enemy.x;
                        view.y=enemy.y;
                        world.floors.activatedPortal=0;
                        game.update(world,view,{},0);
                    } else {
                        game.health=0;
                        game.lives=2;
                        game.updateDeath(world,view,true,.055f,480);
                    }
                };
                if (arrival) arrive();
                if (arrival<3) {
                    for (int t=0;t<10 && game.active[0];++t) game.update(world,view,{},.055f);
                    if (game.active[0]) throw std::runtime_error("Death did not finish");
                }
                // Drain the first impact and outstanding animation timers
                // while the player is still away from the pickup.
                if (keyContact && !arrival)
                    for (int t=0;t<12;++t) game.update(world,view,{},.055f);
                if (!arrival) arrive();
                InputFrame input{};
                input.keyboardMovement=true;
                input.forward=(move==1)-(move==3);
                input.right=move==4;
                if (keyContact) {
                    plate.terrainType=13;
                    plate.symbol=35;
                    game.keys=4;
                    game.health=hp;
                    if (item!=2) {
                        game.actors.at(1).action=0;
                        game.actors.at(1).value=item;
                    }
                    if (game.actors.size()!=2 || !game.active[1]) throw std::runtime_error("No dropped key");
                    game.shots.push_back({view.x,view.y,z/512.f,0,1,0,2,0,true});
                    for (int part=0;part<parts;++part) {
                        game.playFrame(world,view,input,.055f/parts,480,false);
                        if (part+1<parts && (game.keys!=4 || !game.active[1] ||
                            game.health!=hp || game.enemyHealth[0]!=0))
                            throw std::runtime_error("Partial frame consumed a death contact");
                    }
                    std::cout << rd << ' ' << item << ' ' << hp << ' ' << arrival << ' ' << move << ' ' << z << ' '
                              << game.health << ' ' << game.shots.size() << ' ' << game.keys
                              << ' ' << game.active[1] << ' ' << game.enemyHealth[0]
                              << ' ' << (game.enemyAtCell(20*64+24)==0) << '\n';
                    continue;
                }
                if (move) game.playFrame(world,view,input,.055f,480,false);
                game.shots.push_back({view.x,view.y,z/512.f,0,1,0,2,0,true});
                game.update(world,view,{},.055f);
                std::cout << rd << ' ' << arrival << ' ' << move << ' ' << z << ' '
                          << game.health << ' ' << game.shots.size() << '\n';
            }
            continue;
        }
        if (barrels) {
            for (auto &tile : world.cells) tile.ceiling = 2;
            parent.wallImpact = enemy.deathClip;
            parent.impactSound = "wall";
            View away{18.5f,20.5f,501.f/512,3.14159265f};
            for (int height : {150,301,512})
            for (int x : {10496,10724})
            for (int rise : {0,48})
            for (int pitch : {-30,0,30})
            for (int delta : {-1,0,1,32,48}) {
                auto item = drop;
                item.x = item.y = 20.5f;
                item.unitsPerPixel = height / (512.f * set.frames[set.clips[item.clip].firstFrame].height);
                item.value = -30;
                set.items = {item};
                item.x++;
                set.items.push_back(item);
                world.cells[20*64+21].floor = rise/512.f;
                Gameplay game(world);
                const int z = std::max(100,height/2)+delta;
                game.shots.push_back({x/512.f,20.5f,z/512.f,1,0,float(std::tan(pitch*3.14159265/180)),2});
                game.update(world,away,{},.055f);
                if (!game.active[1] || game.health!=100 || game.shots.size()+game.impacts.size()!=1 ||
                    (!game.impacts.empty() && game.impacts.front().clip!=parent.wallImpact) ||
                    (!game.soundEvents.empty() && game.soundEvents.front().name!="wall"))
                    throw std::runtime_error("Unexpected barrel impact");
                std::cout << rd << ' ' << height << ' ' << x << ' ' << rise << ' ' << pitch << ' ' << z
                          << ' ' << !game.active[0] << ' ' << game.impacts.size() << ' ' << game.soundEvents.size()
                          << ' ' << (game.impacts.empty()?0:std::lround(game.impacts.front().x*512)) << '\n';
            }
            continue;
        }
        if (layer) {
            world.doors.playerRadius = 238.f/512;
            for (auto &tile : world.cells) tile.ceiling = 4;
            const int cell = 20*64+21;
            enemy.x = 21.5f;
            enemy.moveStep = .00001f;
            enemy.attackClip = -1;
            drop.sightFlags = 2072;
            drop.sightHeight = 0;
            drop.action = 10;
            drop.value = 4;
            View away{18.5f,20.5f,501.f/512,3.14159265f};
            View pickup{21.5f,20.5f,501.f/512,0};
            int kind, flags, base, phase, x;
            while (std::cin >> kind >> flags >> base >> phase >> x) {
                auto item = drop;
                item.kind = kind;
                item.x = enemy.x;
                item.y = enemy.y;
                item.unitsPerPixel = 1.f/512;
                item.action = 0;
                item.value = -30;
                world.cells[cell].sightFlags = flags;
                world.cells[cell].sightHeight = base;
                set.items = {item};
                if (phase==2 || phase==3) set.items.push_back(enemy);
                Gameplay game(world);
                if (phase==2 || phase==3) {
                    game.shots.push_back({enemy.x,enemy.y,.3f,0,0,0,2});
                    for (int tick=0; tick<10; ++tick) game.update(world,away,{},.055f);
                    if (game.kills!=1 || game.active[0] || game.actors.size()!=3)
                        throw std::runtime_error("Key replacement failed");
                }
                if (phase==1 || phase==3) game.update(world,pickup,{},0);
                if (phase==4) {
                    game.shots.push_back({enemy.x,enemy.y,.05f,0,0,0,2});
                    game.update(world,away,{},.055f);
                }
                if (phase && game.active[0]) throw std::runtime_error("Item not removed");
                if (phase==3 && game.keys!=4) throw std::runtime_error("Key pickup failed");
                View v{x/512.f,20.5f,501.f/512,0};
                for (int i=0; i<3; ++i) movePlayer(world,v,50.f/512,0,.055f/3,&game);
                std::cout << std::lround(v.x*512) << ' ' << game.stationaryLayerAllows(world,cell,470)
                          << ' ' << game.stationaryLayerAllows(world,cell,470,true) << '\n';
            }
            // The caller supplies one input stream per game.
            break;
        }
        if (drops) {
            enemy.symbol = 65;
            enemy.moveStep = .00001f;
            enemy.attackClip = -1;
            set.encounterGroups[100] = "A";
            auto &plate = world.cells[20*64+20];
            View view{20.5f,20.5f,.5f,3.14159265f};
            for (int key : {0,1,2,4}) for (int water : {0,1})
                for (int floor : {0,128,768}) for (int fall : {0,75,768,2304}) {
                    drop.action = key ? 10 : 0;
                    drop.value = key ? key : 10;
                    for (int j=0; j<2; ++j) {
                        auto &tile = world.cells[20*64+24+j];
                        tile.floor = (floor+128*j)/512.f;
                        tile.ceiling = tile.floor+8;
                        tile.terrainType = water==j ? 12 : 0;
                    }
                    plate = {};
                    enemy.x = 24+181.f/512;
                    enemy.y = 20+371.f/512;
                    enemy.baseZ = (floor+fall)/512.f;
                    set.items = {enemy};
                    Gameplay game(world);
                    for (int j=0; j<2; ++j) {
                        if (j) {
                            // A plate restores the same symbol at the second spawn.
                            set.items.front().x += 1;
                            set.items.front().baseZ += 128.f/512;
                            plate.terrainType = 13;
                            plate.symbol = 100;
                            game.update(world,view,{},0);
                        }
                        game.shots.push_back({enemy.x+j,enemy.y,(floor+128*j)/512.f+.3f,0,0,0,2});
                        for (int tick=0; tick<10; ++tick) game.update(world,view,{},.055f);
                        if (game.active.front() || game.kills!=j+1) throw std::runtime_error("Missed drop death");
                        std::cout << rd << ' ' << key << ' ' << water << ' ' << floor << ' ' << fall << ' ' << j;
                        for (int x : {24,25}) {
                            int n = -1;
                            for (size_t i=1; i<game.actors.size(); ++i)
                                if (game.active[i] && int(game.actors[i].x)==x) n=int(i);
                            if (n<0) std::cout << " -";
                            else {
                                const auto &item = game.actors[n];
                                std::cout << ' ' << std::lround(item.x*512) << ',' << std::lround(item.y*512)
                                          << ',' << std::lround(item.baseZ*512);
                            }
                        }
                        std::cout << '\n';
                    }
                    if (key) {
                        const int initial = floor==0 ? 0 : floor==128 ? key : (7^key);
                        game.keys = initial;
                        for (int j : {water,1-water}) {
                            View pickup{24.5f+j,20.5f,(floor+128*j+125)/512.f,0};
                            game.update(world,pickup,{},0);
                            if (game.keys!=(initial|key) || game.active[1+j])
                                throw std::runtime_error("Incorrect key pickup");
                            if (j==water && !game.active[2-j])
                                throw std::runtime_error("Other copy of key removed");
                        }
                    }
                }
            continue;
        }
        for (int awake : {0,1}) for (int visible : {0,1}) for (int item : {0,1,2}) {
            set.items = {enemy};
            if (item) {
                auto occupied = drop;
                occupied.x = enemy.x;
                occupied.y = enemy.y;
                occupied.action = 0;
                occupied.value = -10;
                occupied.unitsPerPixel = 1.f/world.cellSide;
                occupied.hidden = false;
                set.items.push_back(occupied);
            }
            drop.action = item==2 ? 10 : 0;
            drop.value = item==2 ? 4 : 10;
            Gameplay game(world);
            View view{20.5f,20.5f,.5f,0};
            if (awake) game.update(world,view,{},.055f);
            if (!visible) view.yaw = 3.14159265f;
            game.shots.push_back({enemy.x,enemy.y,.3f,0,0,0,2});
            for (int tick=1; tick<=10; ++tick) {
                game.update(world,view,{},.055f);
                const bool present = game.active[0];
                const bool placed = game.actors.size()==set.items.size()+1 && game.active.back();
                const bool previous = item && game.active[1];
                if (game.kills != int(!present) || game.enemyHealth[0])
                    throw std::runtime_error("Incorrect death or drop");
                int shown = -1, stationary = 32;
                for (const auto &pose : game.cellPoses) {
                    if (pose.actor==0) shown = pose.frame-death.firstFrame;
                    else {
                        if (shown>=0 || stationary!=32) throw std::runtime_error("Wrong layer order");
                        stationary = pose.actor==int(set.items.size()) ? 66 : 67;
                    }
                }
                std::vector<Gameplay::CellPose> scratch;
                View shifted = view;
                shifted.yaw += .02f;
                const auto &poses = game.posesForView(world,shifted,scratch);
                if (poses.size()!=game.cellPoses.size()) throw std::runtime_error("Layer lost between ticks");
                for (size_t j=0; j<poses.size(); ++j)
                    if (poses[j].actor!=game.cellPoses[j].actor || poses[j].frame!=game.cellPoses[j].frame)
                        throw std::runtime_error("Layer changed between ticks");
                std::cout << rd << ' ' << awake << ' ' << visible << ' ' << item << ' ' << tick << ' '
                          << (present ? game.spriteFrame[0]-death.firstFrame : -1) << ' ' << placed << ' ' << previous << ' '
                          << shown << ' ' << stationary << '\n';
            }
            if (item==2) {
                view.x = enemy.x;
                game.update(world,view,{},0);
                if (game.keys!=4 || game.health!=100)
                    throw std::runtime_error("Key did not replace the hazard");
            }
        }
        // A second panel shares the original symbol. Keep it in the map
        // when a key takes the first panel's place in the stationary layer.
        for (int awake : {0,1}) for (int visible : {0,1}) for (int item : {1,2}) {
            set.items = {enemy};
            drop.action = item==2 ? 10 : 0;
            drop.value = item==2 ? 4 : 10;
            world.doors = {};
            Door door{};
            door.x = 24;
            door.y = 20;
            door.symbol = 67;
            world.doors.playerRadius = 238.f/world.cellSide;
            world.cells[20*world.width+24].sightDoor = door.symbol;
            door.type = 7;
            door.mode = 1;
            door.horizontal = true;
            door.width = door.height = 1;
            world.doors.panels.push_back(door);
            ++door.y;
            world.doors.panels.push_back(door);
            auto &state = world.doors.states[67];
            state.phase = DoorState::Open;
            state.frame = 13;
            state.closeScheduled = true;
            Gameplay game(world);
            View view{20.5f,20.5f,.5f,0};
            if (awake) game.update(world,view,{},.055f);
            if (!visible) view.yaw = 3.14159265f;
            game.shots.push_back({enemy.x,enemy.y,.3f,0,0,0,2});
            for (int tick=1; tick<=10; ++tick) {
                game.updateDoors(world,view,.055f);
                game.update(world,view,{},.055f);
                std::cout << "door " << rd << ' ' << awake << ' ' << visible << ' ' << item << ' '
                          << tick << ' ' << game.active[0] << ' ' << (game.actors.size()==2) << ' '
                          << (world.doors.panels.size()==2) << ' ' << state.frame << '\n';
            }
            // Only a key can replace the panel. A normal drop leaves both
            // panels in place and the repeated closing steps finish.
            for (int step=0; step<16; ++step) game.updateDoors(world,view,.055f);
            if (item==1) {
                if (state.phase!=DoorState::Closed || world.doors.faces().size()!=2 ||
                    !world.doors.blocks(enemy.x,enemy.y,0))
                    throw std::runtime_error("Door failed to close after ordinary death");
            } else {
                if (state.phase!=DoorState::Open || world.doors.panels.front().y!=21)
                    throw std::runtime_error("Other panel lost shared occupancy");
                View crossing{23.5f,20.5f,501.f/world.cellSide,0};
                for (int step=0; step<20; ++step) {
                    movePlayer(world,crossing,.1f,0,.055f,&game);
                    game.update(world,crossing,{},.055f);
                }
                if (crossing.x<25.4f || game.keys!=4 || game.active[1] ||
                    world.doors.blocks(enemy.x,enemy.y,0))
                    throw std::runtime_error("Cannot collect key while crossing doorway");
            }
        }
        world.cells[20*world.width+24].sightDoor = -1;
        world.doors = {};
        // Model the first incarnation one cell east of the restored position.
        // The native fixture sets its current and saved coordinates separately.
        enemy.x = 25.5f;
        enemy.hidden = true;
        enemy.symbol = 65;
        enemy.health = 40;
        enemy.sightFlags = 0;
        enemy.sightHeight = 470;
        enemy.sound = "test-wake";
        enemy.wakeDistance = 0;
        enemy.yawDegrees = 0;
        drop.action = 0;
        drop.value = 10;
        parent.damage = 40;
        set.encounterGroups.fill({});
        set.encounterGroups[100] = set.encounterGroups[101] = "A";
        const int start = 20*world.width + 24;
        auto &plate = world.cells[20*world.width+20];
        plate.terrainType = 13;
        plate.value = 0;
        View away{20.5f,20.5f,.5f,3.14159265f};
        // Different plates can summon the same stationary enemy on
        // consecutive ticks even while the old walk timers remain active.
        const auto savedClip = set.clips[enemy.clip];
        auto &walk = set.clips[enemy.clip];
        walk.angleStep = 0;
        walk.count = walk.framesPerDirection = 3;
        for (int count=1; count<=6; ++count) {
            set.items = {enemy};
            auto &fixed = set.items[0];
            fixed.x = 24.5f;
            fixed.moveStep = 0;
            fixed.wakeDistance = 20;
            fixed.attackClip = -1;
            Gameplay game(world);
            View toward = away;
            toward.yaw = 0;
            for (int tick=1; tick<=20; ++tick) {
                plate.symbol = 100+std::min(tick,count);
                set.encounterGroups[plate.symbol] = "A";
                game.update(world,toward,{},.055f);
                std::cout << "plates " << rd << ' ' << count << ' ' << tick << ' '
                          << game.spriteFrame[0]-walk.firstFrame << ' '
                          << soundCount(game, enemy.sound) << '\n';
            }
        }
        walk = savedClip;
        for (int test = 0; test < 5; ++test) for (int blocked : {0,1}) {
            const int repeat = test == 0 ? 1 : test == 2 ? 5 : 2;
            const char *scenario = test == 3 ? "second" : test == 4 ? "move" : "idle";
            set.items = {enemy};
            if (blocked) {
                auto occupant = enemy;
                occupant.hidden = false;
                occupant.symbol = 67;
                occupant.x = 24.5f;
                set.items.push_back(occupant);
            }
            set.items[0].sightFlags = blocked ? 8 : 0;
            Gameplay game(world);
            plate.symbol = 100;
            game.update(world,away,{},0);
            set.items[0].x = 24.5f;
            // The idle fixture omits the native walk command. Keep the
            // mobile type for kill accounting but suppress its probe.
            set.items[0].moveStep = .00001f;
            set.items[0].attackClip = -1;
            if (test == 4) {
                set.items[0].yawDegrees = 90;
                set.items[0].moveStep = 8.f/world.cellSide;
                set.items[0].unitsPerPixel = 1.f/world.cellSide;
            }
            if (repeat == 1) game.enemyHealth[0] = 12;
            else game.shots.push_back({enemy.x,enemy.y,.3f,0,0,0,2});
            auto symbol = [&](int cell) {
                const int n = game.enemyAtCell(cell);
                return n < 0 ? 32 : int(game.actors.at(n).symbol);
            };
            for (int tick=1; tick<=10; ++tick) {
                if (tick==repeat) plate.symbol = 101;
                if (test==3 && tick==4)
                    game.shots.push_back({enemy.x,enemy.y,.3f,0,0,0,2});
                game.update(world,away,{},.055f);
                std::cout << "repeat " << rd << ' ' << repeat << ' ' << scenario << ' ' << blocked << ' ' << tick << ' '
                          << game.kills << ' ' << game.enemyHealth[0] << ' '
                          << int((game.actors[0].x-24)*512) << ' ' << symbol(start) << ' ' << symbol(start+1)
                          << ' ' << (game.actors.size()>set.items.size())
                          << ' ' << soundCount(game, enemy.sound) << '\n';
            }
            if (test == 3) {
                auto toward = away;
                toward.yaw = 0;
                auto scene = makeScene(world);
                auto checkTurn = [&] {
                    const auto oldFrame = game.spriteFrame[0];
                    const auto contact = game.enemyContactFrame(0);
                    const int last = death.firstFrame+2;
                    for (int height : {240,480,720}) for (bool show : {true,false,true}) {
                        const auto &camera = show ? toward : away;
                        std::vector<Gameplay::CellPose> temp;
                        int count = 0;
                        for (const auto &pose : game.posesForView(world,camera,temp)) {
                            if (pose.actor != 0) continue;
                            if (pose.cell != start+1 || pose.frame != last || pose.x != 24.5f || pose.y != 20.5f)
                                throw std::runtime_error("Wrong retained death image");
                            ++count;
                        }
                        if (count != int(show)) throw std::runtime_error("Missing or repeated death pose on turn");
                        beginSprites(scene);
                        addActors(scene,camera,height,world,game);
                        const auto material = scene.spriteStart+last;
                        int images = 0;
                        for (const auto &b : scene.billboards) if (b.material == material) ++images;
                        if (images != count || scene.materials.at(material).triangles.size() != 6u*count)
                            throw std::runtime_error("Death billboard lost on turn");
                        if (game.active[0] || game.spriteFrame[0] != oldFrame || game.enemyContactFrame(0) != contact ||
                            game.kills != 1 || symbol(start) != 32 || symbol(start+1) != 65)
                            throw std::runtime_error("Camera advanced the death callback");
                    }
                };
                checkTurn();
                game.update(world,toward,{},.055f);
                checkTurn();
                if (game.spriteFrame[0] != death.firstFrame+2 || game.active[0] || game.kills != 1)
                    throw std::runtime_error("Old symbol did not retain the last death frame");
                for (int h : {470,471,501})
                    if (game.movingLayerAllows(start+1,h) != (h>470) ||
                        game.movingLayerAllows(start+1,h,true) != (blocked || h>470))
                        throw std::runtime_error("Incorrect dead actor height boundary");
                game.update(world,away,{},.055f);
                if (game.spriteFrame[0] != -1 || game.kills != 1)
                    throw std::runtime_error("Death frame survived outside the visible cells");
                checkTurn();
                set.encounterGroups[102] = "A";
                plate.symbol = 102;
                game.update(world,away,{},0);
                if (game.enemyHealth[0] != 40 || game.kills != 1 ||
                    game.actors[0].sightFlags != (blocked ? 24 : 16))
                    throw std::runtime_error("Actor flags lost on third summons");
            }
        }
        // A moving object blocks entry from outside. If it appears
        // under the player, both the centre and the trailing radius can leave.
        world.doors.playerRadius = 238.f / world.cellSide;
        enemy.hidden = false;
        set.items = {enemy};
        Gameplay contact(world);
        View approach{24.5f,20.5f,501.f/world.cellSide,0};
        for (int step=0; step<12; ++step) movePlayer(world,approach,.1f,0,0,&contact);
        if (approach.x <= 24.5f || approach.x+world.doors.playerRadius >= 25.f)
            throw std::runtime_error("Player entered an occupied cell");
        View escape{25.5f,20.5f,501.f/world.cellSide,0};
        for (int step=0; step<12; ++step) movePlayer(world,escape,.1f,0,0,&contact);
        if (escape.x < 26.6f) throw std::runtime_error("Player trapped by overlapping actor");
        enemy.hidden = true;
        // A duplicate reference in one group has the same effect as a second
        // plate calling a live actor. The group itself is consumed just once.
        set.items = {enemy};
        set.encounterGroups[100] = "AA";
        plate.symbol = 100;
        Gameplay duplicate(world);
        duplicate.update(world,away,{},0);
        duplicate.update(world,away,{},0);
        if (!duplicate.active[0] || duplicate.kills != 1)
            throw std::runtime_error("Incorrect repeated symbol in plate group");
    }
}
