#include "../../src/gameplay.hpp"
#include "../../src/input.hpp"
#include "../../src/scene.hpp"
#include "../../src/sound_bank.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <queue>
#include <stdexcept>

using namespace smutard;

// Find a walking route to the nearest weapon using the same clearance checks as the game.
static std::vector<int> route(const World &w, const Gameplay &game, int start) {
    std::vector<int> previous(w.cells.size(), -1);
    std::queue<int> queue;
    queue.push(start);
    previous[start] = start;
    while (!queue.empty()) {
        int cell = queue.front();
        queue.pop();
        if (std::any_of(game.actors.begin(), game.actors.end(), [&](const LevelObject &item) {
                return (item.kind == 10 || (item.kind == 3 && item.action >= 51 && item.action <= 59)) &&
                       int(item.y) * w.width + int(item.x) == cell;
            })) {
            std::vector<int> path;
            for (; cell != start; cell = previous[cell])
                path.push_back(cell);
            std::reverse(path.begin(), path.end());
            return path;
        }
        for (auto [dx, dy] : {std::pair{0, 1}, {0, -1}, {1, 0}, {-1, 0}}) {
            int x = cell % w.width + dx, y = cell / w.width + dy;
            if (x < 0 || y < 0 || x >= w.width || y >= w.height)
                continue;
            int next = y * w.width + x;
            if (previous[next] >= 0)
                continue;
            View probe{float(x - dx) + .5f, float(y - dy) + .5f, 0, std::atan2(float(dy), float(dx)), 0};
            for (int i = 0; i < 16; ++i)
                movePlayer(w, probe, 1.f / 16, 0);
            if (std::hypot(probe.x - x - .5f, probe.y - y - .5f) > .01f)
                continue;
            previous[next] = cell;
            queue.push(next);
        }
    }
    throw std::runtime_error("No walking route to a weapon");
}

static void walk(const std::filesystem::path &data, bool rd) {
    auto w = World::load(data, rd);
    Gameplay game(w);
    View camera{w.spawnX, w.spawnY, 0, 0, 0};
    auto path = route(w, game, int(camera.y) * w.width + int(camera.x));
    int steps = 0;
    for (int cell : path) {
        float x = cell % w.width + .5f, y = cell / w.width + .5f;
        for (int i = 0; i < 60; ++i) {
            float dx = x - camera.x, dy = y - camera.y;
            float distance = std::hypot(dx, dy);
            if (distance < .015f)
                break;
            camera.yaw = std::atan2(dy, dx);
            movePlayer(w, camera, std::min(w.moveSpeed * .041f, distance), 0);
            updateFloor(w, camera, .041f);
            w.doors.use(camera.x, camera.y, camera.yaw, game.keys);
            w.doors.update(.041f, camera.x, camera.y);
            game.update(w, camera, InputFrame{}, .041f);
            ++steps;
        }
        if (std::hypot(camera.x - x, camera.y - y) > .03f)
            throw std::runtime_error("Walking route obstructed");
    }
    if (!game.weapon || !game.owned[game.weapon] || game.ammo[game.weapon] <= 0 || game.health <= 0)
        throw std::runtime_error("Weapon pickup failed");
    std::cout << (rd ? "RD" : "Smuta") << " walked " << path.size() << " cells in " << steps << " ticks to ("
              << camera.x << ", " << camera.y << "), weapon " << game.weapon << ", ammo "
              << game.ammo[game.weapon] << ", HP " << game.health << "\n";
    for (int height : {240, 720}) {
        for (int direction : {-1, 1}) {
            auto shooter = game;
            camera.setHorizon(direction * height / 3, height);
            InputFrame trigger;
            trigger.fire = true;
            bool fired = false;
            for (int tick = 0; tick < 300 && !fired; ++tick) {
                shooter.update(w, camera, trigger, .01f);
                for (const auto &shot : shooter.shotEvents) {
                    if (shot.hostile)
                        continue;
                    if (direction * shot.dz < .49f || direction * shot.dz > .56f)
                        throw std::runtime_error("Vertical aim does not follow the center of the view");
                    fired = true;
                    break;
                }
            }
            if (!fired)
                throw std::runtime_error("Weapon did not fire");
        }
    }
    const auto &projectile = w.objects->projectiles.at(6);
    for (bool sameOwner : {false,true}) {
        Gameplay simulation(w);
        if(rd) {
            for (std::size_t sensor=0; sensor<w.cells.size(); ++sensor) {
                if(w.cells[sensor].terrainType!=13 || w.objects->encounterGroups[w.cells[sensor].symbol].empty())continue;
                View contact{float(sensor%w.width)+.5f,float(sensor/w.width)+.5f,0,0,0};
                simulation.update(w,contact,InputFrame{},0);
            }
        }
        std::size_t target=0;
        while(target<simulation.actors.size() && (!simulation.active[target] || simulation.actors[target].kind!=9))
            ++target;
        if(target==simulation.actors.size()) throw std::runtime_error("Missing actor for contact test");
        const auto &enemy = simulation.actors[target];
        Shot shot{enemy.x,enemy.y,enemy.baseZ+.01f,0,0,0,6,0,true};
        shot.owner = sameOwner ? int(target) : -1;
        simulation.shots.push_back(shot);
        int hp = simulation.enemyHealth[target];
        simulation.update(w,camera,InputFrame{},.0551f);
        bool hit = hp > simulation.enemyHealth[target];
        if(hit != (!rd && !sameOwner)) throw std::runtime_error("Same-kind projectile filter failed");
        if (!hit && !simulation.shots.empty()) {
            int expected = rd ? projectile.damage : (projectile.damage + projectile.damage/2)/2;
            if(simulation.shots.front().damage!=expected) throw std::runtime_error("Incorrect projectile damage after flight");
        }
    }
    {
        auto &type = w.objects->projectiles.at(6);
        const auto savedType = type;
        type.singleStep = false;
        type.hitsSameKind = false;
        int x = 0, y = 0;
        for (int i = w.width + 1; i < int(w.cells.size()); ++i) {
            const auto &cell = w.cells[i], &west = w.cells[i - 1];
            if (i % w.width == 0 || cell.solid || west.solid || cell.floor != west.floor ||
                std::min(cell.ceiling, west.ceiling) <= cell.floor + w.eyeHeight ||
                w.doors.hit(i % w.width - .02f, i / w.width + .5f)) continue;
            x = i % w.width;
            y = i / w.width;
            break;
        }
        if (!x) throw std::runtime_error("Missing adjacent open cells");
        View player{float(x)+.5f,float(y)+.5f,w.cells[y*w.width+x].floor+w.eyeHeight,0,0};
        Gameplay edge(w);
        edge.shots.push_back({float(x)-.02f,player.y,player.z,0,0,0,6,0,true});
        edge.update(w,player,{},.0551f);
        if ((edge.health < 100) != rd)
            throw std::runtime_error("Wrong cross-cell contact footprint");
        for (auto [speed,travel] : {std::pair{100,100},std::pair{128,64}}) {
            type.step = speed/w.cellSide;
            Gameplay flight(w);
            flight.shots.push_back({player.x,player.y,player.z,1,0,0,6,0});
            flight.update(w,player,{},.0411f);
            if (flight.shots.size() != 1 || flight.shots[0].x != player.x)
                throw std::runtime_error("Projectile moved before the scheduler tick");
            flight.update(w,player,{},.014f);
            if(flight.shots.size()!=1 || std::abs((flight.shots.front().x-player.x)*w.cellSide-travel)>.01f)
                throw std::runtime_error("Wrong flight distance per original tick");
        }
        type = savedType;
    }
    if (!w.soundBank->find(w.playerHurtSound))
        throw std::runtime_error("Player damage sample missing");
    for (int attempt = 5; attempt > 0; --attempt) {
        game.health = 0;
        const float floor = w.cells.at(int(camera.y) * w.width + int(camera.x)).floor;
        const float eye = camera.z - floor;
        for (int tick = 0; tick < 40; ++tick)
            game.updateDeath(w, camera, false, .055f, 480);
        if (game.lives != attempt || std::abs(camera.z - floor - eye * .25f) > 1.f / w.cellSide)
            throw std::runtime_error("Death sequence height or life count");
        game.updateDeath(w, camera, true, .055f, 480);
        if (game.lives != attempt - 1 ||
            (attempt > 1 && (game.health != game.maxHealth || camera.x != w.spawnX || camera.y != w.spawnY ||
                             camera.horizon || camera.aimPitch != 0 || !game.owned[1])))
            throw std::runtime_error("Respawn lost inventory or failed to restore player");
    }
    if (game.health != 0)
        throw std::runtime_error("Last life failed to end the game");
}
static void checkDiagonalAim(const std::filesystem::path &data, bool rd) {
    auto world = World::load(data, rd);
    auto &set = *world.objects;
    auto target = *std::find_if(set.items.begin(), set.items.end(), [](const LevelObject &item) {
        return item.kind == 9;
    });
    target.x = target.y = 5.5f;
    target.hidden = false;
    target.baseZ = 1.25f;
    set.clips[target.clip].angleStep = 0;
    target.unitsPerPixel = .5f / set.frames[set.clips[target.clip].firstFrame].height;
    set.items = {target};
    for (int y = 2; y <= 6; ++y)
        for (int x = 2; x <= 6; ++x)
            world.cells[y * world.width + x] = Cell{};
    world.cells[5*world.width+5].floor = target.baseZ;
    world.doors = {};
    auto &type = set.projectiles[1];
    type.singleStep = false;
    const auto &clip = set.clips[set.weaponClips[1]];
    set.durationMs[clip.firstFrame] = 1;
    set.fireFrame[1] = 1;
    View eye{3.5f, 3.5f, .5f + 100.f / world.cellSide, .7853981634f, 0};
    InputFrame fire;
    fire.fire = true;
    for (bool shortRange : {false, true}) {
        type.singleStep = shortRange;
        type.step = 1;
        Gameplay game(world);
        game.weapon = 1;
        game.ammo[1] = 5;
        game.update(world, eye, fire, .055f);
        if (shortRange && !game.shots.empty())
            throw std::runtime_error("Single-step action persisted past its launch tick");
        if (!shortRange && (game.shots.size() != 1 || game.shots[0].x <= eye.x || game.shots[0].y <= eye.y))
            throw std::runtime_error("Player shot did not move on its launch tick");
        const float correction = (rd ? (shortRange ? 0 : 19) : 27) * .01745329252f;
        const float expected = std::sin(correction - .01745329252f);
        if (game.shotEvents.size() != 1 || std::abs(game.shotEvents[0].dz - expected) > .0001f)
            throw std::runtime_error("Wrong diagonal target elevation or range: rd=" + std::to_string(rd) + " short=" + std::to_string(shortRange) + " expected=" + std::to_string(expected) + " actual=" + (game.shotEvents.empty() ? "missing" : std::to_string(game.shotEvents[0].dz)));
    }
    type.singleStep = false;
    for (int sign : {-1, 1}) {
        const int targetAngle = sign * (rd ? 19 : 27);
        set.items[0].baseZ = world.cells[5*world.width+5].floor = .25f + sign;
        for (auto mode : {VerticalAim::Original, VerticalAim::Unlimited, VerticalAim::Off}) {
            for (bool charge : {false,true}) for (bool blocked : {false,true}) {
                world.cells[4*world.width+4].sightFlags = blocked ? 0 : 16;
                for (int manual : {targetAngle - sign*29, targetAngle - sign*30, -sign*33}) {
                    Gameplay game(world);
                    game.rules.verticalAim = mode;
                    game.rules.poleaxeCharge = charge;
                    game.weapon = 1;
                    game.ammo[1] = 5;
                    eye.setHorizon(0, 480, manual*2);
                    game.update(world, eye, fire, .055f);
                    if (game.ammo[1] != (charge ? 4 : 5))
                        throw std::runtime_error("Aim mode changed poleaxe charge");
                    const bool correct = !blocked && (mode == VerticalAim::Unlimited ||
                        (mode == VerticalAim::Original && std::abs(targetAngle - manual) < 30));
                    const float expected = std::sin(((correct ? targetAngle : manual)-1)*.01745329252f);
                    if (game.shotEvents.size()!=1 || std::abs(game.shotEvents[0].dz-expected)>.0001f)
                        throw std::runtime_error("Vertical aim mode " + std::to_string(int(mode)) +
                            " manual " + std::to_string(manual) + " blocked " + std::to_string(blocked));
                }
            }
        }
    }

}

// Input in original world units. Keep the camera and the player's object
// height separate, as in a low passage or while falling.
static void checkIncomingDoorHits(const char *data, bool rd) {
    auto world = World::load(data,rd);
    auto &set = *world.objects;
    set.items.clear();
    set.initialEnemyAliases.clear();
    auto &type = set.projectiles.at(6);
    type.singleStep = false;
    type.step = 100.f / world.cellSide;
    type.damage = 10;
    auto &cell = world.cells[3*world.width+3];
    cell = Cell{};
    cell.ceiling = 3;
    world.cells[3*world.width+4] = Cell{};
    struct Case { int mode,mask,keys,flags,phase,hp,opened; };
    for (Case c : {Case{0,0,0,0,2,100,1},Case{1,1,0,0,2,100,0},Case{1,1,1,0,2,100,1},
                   Case{0,0,0,8,2,90,1},Case{0,0,0,8,3,90,0},Case{10,0,0,0,2,100,1},
                   Case{10,0,0,8,2,100,1},Case{10,0,0,8,3,90,0}}) {
        world.doors = {};
        Door door;
        door.x=4; door.y=3; door.symbol=35; door.type=7;
        door.mode=c.mode; door.mask=c.mask; door.objectFlags=c.flags;
        world.doors.panels.push_back(door);
        auto &state=world.doors.states[35];
        if (c.phase==3) state.phase=DoorState::Open;
        const auto before=state.phase;
        Gameplay game(world);
        game.keys=c.keys;
        View player{3.5f,3.5f,1,0};
        game.shots.push_back({player.x,player.y,.5f,1,0,0,6,0,true});
        game.update(world,player,{},.055f);
        if (game.health!=c.hp || (state.phase!=before)!=bool(c.opened))
            throw std::runtime_error("Incoming hit did not dispatch to the door ahead");
    }
    auto &front = world.cells[3*world.width+4];
    for (int kind : {2,4,7}) {
        for (int flags : {0,8,16,24}) {
            if (kind==7 && flags>=16) continue;
            world.doors = {};
            front = Cell{};
            front.ceiling = 3;
            if (kind==2) {
                front.solid = true;
                front.sightFlags = flags;
            } else {
                Door panel;
                panel.x=4; panel.y=3; panel.symbol=35; panel.type=kind;
                panel.mode=kind==7 ? 10 : 0;
                panel.objectFlags=kind==7 ? flags|64 : flags;
                world.doors.panels.push_back(panel);
            }
            for (int repeat=0; repeat<2; ++repeat) {
                View player{3.5f,3.5f,1,0};
                Gameplay direct(world);
                direct.shots.push_back({4.5f,3.5f,.5f,1,0,0,6});
                direct.update(world,player,{},.055f);
                const bool absorbed = kind==7 ? !repeat || !(flags&8) : !(flags&24);
                if (direct.shots.empty()!=absorbed)
                    throw std::runtime_error("Wrong surface response to direct hit");
                Gameplay incoming(world);
                incoming.shots.push_back({player.x,player.y,.5f,1,0,0,6,0,true});
                incoming.update(world,player,{},.055f);
                const bool shield = kind==7 ? !(flags&8) : absorbed;
                if (incoming.health!=(shield ? 100 : 90) ||
                    incoming.shieldedDamage!=(kind==2 && shield ? 10 : 0))
                    throw std::runtime_error("Wrong surface response to incoming damage");
            }
        }
    }
}

static void checkPassableWalls(const char *data) {
    for (int difficulty=1; difficulty<=3; ++difficulty) {
        auto world=World::load(data,false,4,difficulty);
        auto &set=*world.objects;
        auto target=*std::find_if(set.items.begin(),set.items.end(),[](const auto &a){ return a.kind==9; });
        set.items.clear();
        set.initialEnemyAliases.clear();
        auto &type=set.projectiles.at(6);
        type.singleStep=false;
        type.step=100.f/world.cellSide;
        for (int x : {20,35}) {
            const auto &wall=world.cells[44*world.width+x];
            if (!wall.solid || wall.sightFlags!=16 || wall.ceiling<=wall.floor || type.clip<0)
                throw std::runtime_error("Missing passable wall fixture");
            Gameplay game(world);
            View view{world.spawnX,world.spawnY,world.eyeHeight,0};
            game.shots.push_back({x+.5f,44.5f,(wall.floor+wall.ceiling)*.5f,1,0,0,6});
            game.update(world,view,{},.055f);
            if (game.shots.size()!=1 || game.shots.front().x<=x+.5f)
                throw std::runtime_error("Shot blocked in passable wall on level 4");
        }
        // Keep both actual wall cells. Place a raised target one cell beyond
        // each wall, and use the same height and range as the PE probes.
        set.encounterGroups.fill({});
        target.hidden=false;
        target.moveStep=0;
        target.health=100;
        set.clips[target.clip].angleStep=0;
        const int sprite=set.clips[target.clip].firstFrame;
        target.unitsPerPixel=.5f/set.frames[sprite].height;
        set.durationMs[set.clips[set.weaponClips[1]].firstFrame]=1;
        set.fireFrame[1]=1;
        for (int x : {20,35}) {
            const auto &wall=world.cells[44*world.width+x];
            const int base=std::max(0,wall.sightHeight);
            target.x=x+1.5f;
            target.y=44.5f;
            target.baseZ=(base+768)/512.f;
            world.cells[44*world.width+x+1].floor=target.baseZ;
            set.items={target};
            Gameplay game(world);
            game.weapon=1;
            game.ammo[1]=5;
            View player{x-.5f,44.5f,(base+501)/512.f,0,0};
            InputFrame fire;
            fire.fire=true;
            game.update(world,player,fire,.055f);
            auto shot=std::find_if(game.shotEvents.begin(),game.shotEvents.end(),[](const auto &s){return !s.hostile;});
            if (shot==game.shotEvents.end() || std::lround(std::asin(shot->dz)/.01745329252f)!=25)
                throw std::runtime_error("Missed raised target behind passable wall");
        }
    }
}

static void playerContacts(const char *data, bool rd) {
    auto world = World::load(data,rd);
    auto &set = *world.objects;
    set.items.clear();
    set.initialEnemyAliases.clear();
    world.doors = {};
    // The native height probe stops at callback entry, before a facing wall can absorb damage.
    world.cells[3*world.width+4] = Cell{};
    auto &type = set.projectiles.at(6);
    type.singleStep = false;
    type.step = 100.f / world.cellSide;
    type.damage = 10;
    int floor, ceiling, camera, eye, z;
    while (std::cin >> floor >> ceiling >> camera >> eye >> z) {
        auto &cell = world.cells[3*world.width+3];
        cell = Cell{};
        cell.floor = floor/world.cellSide;
        cell.ceiling = ceiling/world.cellSide;
        cell.terrainType = floor == (rd ? 896 : 156) ? 12 : 0;
        View player{3.5f,3.5f,camera/world.cellSide,0};
        player.stepPhase = (eye-501)/20;
        if (standingEye(world,player)!=eye) throw std::runtime_error("Unexpected step height");
        Gameplay game(world);
        game.shots.push_back({player.x,player.y,z/world.cellSide,1,0,0,6,0,true});
        game.update(world,player,{},.055f);
        std::cout << (game.health<100) << '\n';
    }
}

static void playerAim(const char *data, bool rd) {
    auto world = World::load(data,rd);
    auto &set = *world.objects;
    auto target = *std::find_if(set.items.begin(),set.items.end(),[](const auto &a){ return a.kind==9; });
    target.hidden = false;
    target.moveStep = 0;
    target.health = 100;
    set.initialEnemyAliases.clear();
    set.encounterGroups.fill({});
    set.items = {target};
    const int sprite = set.clips[target.clip].firstFrame;
    set.clips[target.clip].angleStep = 0;
    set.durationMs[set.clips[set.weaponClips[1]].firstFrame] = 1;
    set.fireFrame[1] = 1;
    set.sightBoundary.assign(world.cells.size(),0);
    world.doors = {};
    for (auto &cell : world.cells) {
        cell = Cell{};
        cell.ceiling = 4;
    }
    const int death=int(set.clips.size()), first=int(set.frames.size());
    set.clips.push_back({first,4,0,4});
    for (int i=0;i<4;++i) {
        auto image=set.frames[sprite];
        image.height=288-64*i;
        set.frames.push_back(image);
        set.durationMs.push_back(41);
    }
    int heading,dx,dy,base,height,range,phase,flags,edge,pixels,screen,age,alias,x,y,z;
    while (std::cin>>heading>>dx>>dy>>base>>height>>range>>phase>>flags>>edge>>pixels>>screen>>age>>alias>>x>>y>>z) {
        set.items.resize(1);
        set.initialEnemyAliases.clear();
        auto &a = set.items.front();
        a.x = (x+dx)/512.f;
        a.y = (y+dy)/512.f;
        a.unitsPerPixel = height/(512.f*set.frames[sprite].height);
        a.baseZ = base/512.f;
        auto &cell = world.cells[int(a.y)*64+int(a.x)];
        cell.floor = a.baseZ;
        auto &wall = world.cells[21*64+20];
        wall = Cell{};
        wall.sightFlags = flags;
        wall.sightHeight = edge;
        wall.solid = !phase && flags!=16;
        world.doors = {};
        if (phase) {
            Door panel;
            panel.x=20; panel.y=21; panel.symbol=35; panel.type=7;
            panel.objectFlags=flags;
            world.doors.panels.push_back(panel);
            wall.sightDoor=35;
            auto &state=world.doors.states[35];
            state.phase = phase==1 ? DoorState::Closed : phase==5 ? DoorState::Open :
                          phase==6 ? DoorState::Closing : DoorState::Opening;
            state.frame = phase==3 ? 1 : phase==4 ? 4 : phase>=5 ? 12 : 0;
        }
        auto &type=set.projectiles[1];
        type.singleStep=range!=0;
        type.step=(range ? range : 1024)/512.f;
        if (age>=0) {
            auto near=a;
            near.symbol=37;
            near.y=22.5f;
            near.baseZ=0;
            near.health=1;
            near.sightFlags=8;
            near.shotType=near.drop=0;
            near.unitsPerPixel=1.f/512;
            near.deathClip=death;
            const auto &idle=set.clips[near.clip];
            for (int i=0;i<idle.count;++i) set.frames[sprite+i].height=352;
            set.items.front().unitsPerPixel=height/(512.f*352);
            set.items.push_back(near);
            if (alias) set.initialEnemyAliases.emplace_back(21*64+20,1);
            set.drops[0].clip=-1;
            auto &hit=set.projectiles[2];
            hit.singleStep=false;
            hit.step=12.f/512;
            hit.damage=1;
            hit.actorImpact=hit.clip;
            set.traceLength=16;
        }
        Gameplay game(world);
        game.weapon=1;
        game.ammo[1]=5;
        View eye{x/512.f,y/512.f,z/512.f,(heading+90)*.01745329252f,0};
        eye.setHorizon(pixels,screen);
        if (age>0) {
            game.shots.push_back({20.5f,22.5f,.1f,0,0,0,2});
            for(int t=0;t<age;++t) {
                auto camera=eye;
                if (alias && t>=4) camera.yaw=-1.57079633f;
                game.update(world,camera,{},.055f);
            }
            if (game.enemyHealth[1] || game.active[1]!=(age<3) ||
                set.frames.at(game.enemyContactFrame(1)).height!=std::max(96,288-64*age))
                throw std::runtime_error("Unexpected death phase "+std::to_string(age));
        }
        InputFrame fire;
        fire.fire=true;
        game.update(world,eye,fire,.055f);
        auto shot=std::find_if(game.shotEvents.begin(),game.shotEvents.end(),[](const auto &s){return !s.hostile;});
        if (shot==game.shotEvents.end()) throw std::runtime_error("Missing launch");
        // Remove the first -1 degree vertical spread to compare with the neutral native index.
        std::cout << std::lround(std::asin(shot->dz)/.01745329252f)+1 << '\n';
        cell.floor=0;
    }
}

int main(int argc, char **argv) {
    if (argc==4 && std::string(argv[2])=="--aim") {
        playerAim(argv[1],std::stoi(argv[3])!=0);
        return 0;
    }
    if (argc==4 && std::string(argv[2])=="--contact") {
        playerContacts(argv[1],std::stoi(argv[3])!=0);
        return 0;
    }
    if (argc != 3)
        return 2;
    try {
        checkPassableWalls(argv[1]);
        checkIncomingDoorHits(argv[1], false);
        checkIncomingDoorHits(argv[2], true);
        walk(argv[1], false);
        walk(argv[2], true);
        checkDiagonalAim(argv[1], false);
        checkDiagonalAim(argv[2], true);
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
