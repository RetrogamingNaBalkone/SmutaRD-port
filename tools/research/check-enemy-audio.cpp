#include "sound-check.hpp"
#include "../../src/gameplay.hpp"
#include "../../src/input.hpp"
#include "../../src/render.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace smutard;

static View pose(const World &world, float x, float y) {
    return {x, y, world.cells.at(int(y) * world.width + int(x)).floor + world.eyeHeight, 0, 0};
}

static void checkSharedSpread(World &world, Gameplay fight, View view, std::size_t actor) {
    auto &objects = *world.objects;
    auto &type = objects.projectiles[fight.actors[actor].shotType];
    const auto savedType = type;
    // Keep the first flight active until the second launch even after the approach step.
    type.step = 8.f / world.cellSide;
    type.singleStep = false;
    for (int tick = 0; fight.shots.empty() && tick < 100; ++tick)
        fight.update(world, view, {}, .055f);
    if (fight.shots.size() != 1 || fight.shots.front().owner != int(actor))
        throw std::runtime_error("Missing first enemy shot for spread check");
    const auto &shot = fight.shots.front();
    if (fight.shotEvents.size() != 1 || std::hypot(shot.x - fight.shotEvents[0].x,
        shot.y - fight.shotEvents[0].y) * world.cellSide < 5)
        throw std::runtime_error("Enemy shot did not move on its launch tick");
    constexpr float rad = .01745329252f;
    const auto &enemy = fight.actors[actor];
    const float expectedYaw = (enemy.yawDegrees + 89) * rad;
    if (std::abs(std::remainder(std::atan2(shot.dy, shot.dx) - expectedYaw, 360 * rad)) > .0001f)
        throw std::runtime_error("Enemy did not receive the first spread angle");
    Gameplay volley = fight;
    for (int tick = 0; volley.shots.size() < 2 && tick < 100; ++tick)
        volley.update(world, view, {}, .055f);
    if (volley.shots.size() != 2 || volley.shotEvents.size() != 1 ||
        volley.shots[0].owner != int(actor) || volley.shots[0].dx != volley.shotEvents[0].dx ||
        volley.shots[0].dy != volley.shotEvents[0].dy || volley.shots[1].dy != shot.dy)
        throw std::runtime_error("Wrong call order for overlapping enemy attacks");
    type = savedType;

    // Fire away from the target before the enemy's next animation tick.
    view.yaw = 0;
    fight.weapon = 1;
    fight.ammo[1] = 5;
    const int first = objects.clips[objects.weaponClips[1]].firstFrame;
    const int delay = objects.durationMs[first], trigger = objects.fireFrame[1];
    objects.durationMs[first] = 1;
    objects.fireFrame[1] = 1;
    InputFrame fire;
    fire.fire = true;
    fight.update(world, view, fire, .055f);
    objects.durationMs[first] = delay;
    objects.fireFrame[1] = trigger;
    if (fight.shotEvents.empty() || fight.shotEvents.back().hostile || std::abs(fight.shotEvents.back().dy) > .0001f ||
        std::abs(fight.shotEvents.back().dz) > .0001f)
        throw std::runtime_error("Player did not receive the next shared spread angles");
}

// Compare the native registration sequence from trace-enemy-order.py.
static void checkWakeOrder(World world) {
    world.objects = std::make_shared<ObjectSet>(*world.objects);
    auto &set = *world.objects;
    auto enemy = *std::find_if(set.items.begin(),set.items.end(),[](const auto &a) {
        return a.kind == 9 && a.attackClip >= 0 && a.shotType > 0;
    });
    const auto attack = enemy.attackClip;
    enemy.attackClip = -1;
    enemy.moveStep = 0;
    enemy.patrolTicks = 0;
    enemy.wakeDistance = 4;
    enemy.hidden = false;
    enemy.baseZ = 0;
    enemy.sightHeight = 470;
    enemy.sightFlags = 16;
    enemy.x = 21.5f;
    auto &walk = set.clips.at(enemy.clip);
    if (walk.count < 3) throw std::runtime_error("Need three walking frames");
    walk.framesPerDirection = walk.count = 3;
    walk.angleStep = 0;
    set.durationMs[walk.firstFrame] = 55;
    set.durationMs[walk.firstFrame+1] = 0;
    set.durationMs[walk.firstFrame+2] = 100;
    set.items.assign(3,enemy);
    for (int i = 0; i < 3; ++i) {
        set.items[i].symbol = 33+i;
        set.items[i].y = 19.5f + i;
        set.items[i].yawDegrees = 45 + 45*i;
        set.items[i].attackSound = "attack-" + std::to_string(i);
    }
    set.initialEnemyAliases.clear();
    set.sightBoundary.assign(world.cells.size(),0);
    set.traceLength = 16;
    world.cells.assign(world.cells.size(),Cell{});
    world.doors = {};
    auto view = pose(world,20.5f,20.5f);
    // A sight-height boundary can delay the initial alert. Losing sight
    // and returning to the field of view must not start a second alert.
    {
        auto saved = set.items;
        auto watcher = enemy;
        watcher.x = 23.5f;
        watcher.y = 20.5f;
        watcher.yawDegrees = 90;
        watcher.wakeDistance = 1;
        watcher.sound = "alert";
        set.items = {watcher};
        Gameplay sentry(world);
        auto &wall = world.cells[20*world.width+22];
        for (int tick = 0; tick < 12; ++tick) {
            wall.sightHeight = (tick == 2 || tick >= 8) ? 469 : 470;
            auto camera = view;
            if (tick >= 4 && tick < 8) camera.yaw = 3.14159265f;
            camera.z += (tick % 3) * .5f;
            sentry.update(world,camera,{},.055f);
            if (soundCount(sentry, "alert") != int(tick == 2))
                throw std::runtime_error("Incorrect alert at sight boundary on tick " + std::to_string(tick));
        }
        // The player is still one quarter unit outside the sentry's row
        // when the first door frame opens. Only crossing into it can alert.
        {
            Gameplay behindDoor(world);
            auto &door=world.doors.states[35];
            auto original=wall;
            wall.sightDoor=35;
            wall.sightFlags=66;
            door.phase=DoorState::Opening;
            for (int tick=0;tick<6;++tick) {
                auto camera=view;
                door.frame=tick;
                camera.y=20.f-((tick==1 || tick==3) ? .25f/world.cellSide : 0.f);
                behindDoor.update(world,camera,{},.055f);
                if (soundCount(behindDoor,"alert")!=int(tick==2))
                    throw std::runtime_error("Doorway alert at tick "+std::to_string(tick));
            }
            wall=original;
            door={};
        }
        // Fractional SDL positions straddle the native integer boundary.
        // Block sight first so only the strict alert distance can wake it.
        wall.sightHeight = 470;
        set.items[0].wakeDistance = 3;
        for (float delta : {-.75f,-.25f,0.f,.25f,.75f}) {
            auto camera = view;
            camera.x += delta/world.cellSide;
            Gameplay test(world);
            test.update(world,camera,{},.055f);
            if (soundCount(test,"alert") != int(delta>.5f))
                throw std::runtime_error("Alert distance at "+std::to_string(delta));
        }
        wall.sightHeight = 0;
        auto &guard = set.items[0];
        guard.x = 22.f;
        guard.attackClip = attack;
        guard.attackSound = "close";
        guard.burst = 0;
        guard.reload = 100;
        for (float delta : {-.75f,-.25f,0.f,.25f,.75f}) {
            auto camera = view;
            camera.x += delta/world.cellSide;
            Gameplay test(world);
            bool attacked=false;
            for (int tick=0;tick<20;++tick) {
                test.update(world,camera,{},.055f);
                attacked |= soundCount(test,"close")>0;
            }
            if (attacked != (delta>-.5f))
                throw std::runtime_error("Melee distance at "+std::to_string(delta));
        }
        set.items = saved;
    }
    // Reverse the array so it cannot accidentally match the near-cell traversal.
    for (int i = 0; i < 3; ++i) set.items[i].sound = "wake-" + std::to_string(i);
    std::reverse(set.items.begin(),set.items.end());
    Gameplay visible(world);
    visible.update(world,view,{},.055f);
    if (soundNames(visible) != std::vector<std::string>{"wake-0","wake-1","wake-2"})
        throw std::runtime_error("Visible enemy alerts lost cell order");
    for (int i=0; i<3; ++i) {
        const auto source = visible.soundEvents[i].source;
        if (source.role!=SoundSource::Wake || source.id!=33+i)
            throw std::runtime_error("Wake source lost after reordering actors");
    }
    std::reverse(set.items.begin(),set.items.end());
    Gameplay game(world);
    game.active[0] = game.active[1] = false;
    game.update(world,view,{},.055f);
    game.active[0] = game.active[1] = true;
    game.update(world,view,{},.055f);
    auto walking = game;
    for (int phase : {0,0,0,1,2,2,2,0,0,1,2,2,2,0}) {
        walking.update(world,view,{},.055f);
        if (walking.spriteFrame[0] != walk.firstFrame + phase)
            throw std::runtime_error("Walk phase differs from native wake trace");
    }
    for (auto &a : game.actors) a.attackClip = attack;
    game.update(world,view,{},.055f);
    if (soundNames(game) != std::vector<std::string>{"attack-2","attack-0","attack-1"}) {
        for (const auto &s : game.soundEvents) std::cerr << s.name << " ";
        throw std::runtime_error("Simultaneous attacks lost wake order");
    }
    for (int i=0; i<3; ++i) {
        const auto source = game.soundEvents[i].source;
        if (source.role!=SoundSource::Attack || source.id!=33+(i+2)%3)
            throw std::runtime_error("Attack used another enemy voice");
    }
    // Same 55/0/100 ms sequence as the original PE fixture. The ranged
    // target returns on the second tick of frame zero, then leaves on tick 8.
    auto &strike = set.clips.at(attack);
    if (strike.count < 3) throw std::runtime_error("Need three attack frames");
    strike.framesPerDirection = strike.count = 3;
    strike.angleStep = 0;
    set.durationMs[strike.firstFrame] = 55;
    set.durationMs[strike.firstFrame+1] = 0;
    set.durationMs[strike.firstFrame+2] = 100;
    enemy.y = 20.5f;
    enemy.yawDegrees = 90;
    // Keep the flight or impact alive for the whole trace. The end of an
    // impact animation can independently rotate the scheduler.
    auto &projectile = set.projectiles[enemy.shotType];
    projectile.singleStep = false;
    enemy.muzzleHeight = .3f;
    enemy.attackFrame = 0;
    enemy.burst = 4;
    enemy.moveStep = 1;
    set.items = {enemy};
    for (bool contact : {false,true}) {
        projectile.step = contact ? 5.f : 12.f / world.cellSide;
        projectile.actorImpact = attack;
        // Hold the initial image long enough to keep the impact alive.
        const auto first = set.clips[projectile.clip].firstFrame;
        const int frame = first + 1 % set.clips[projectile.clip].framesPerDirection;
        set.durationMs[frame] = 1000;
        for (bool melee : {false,true}) {
            Gameplay trial(world);
            auto target = pose(world,melee ? 20.5f : 18.5f,20.5f);
            trial.update(world,target,{},.055f);
            trial.update(world,target,{},.055f); // load the magazine during walking
            auto &actor = trial.actors[0];
            actor.x = 21.5f;
            actor.baseZ = 0;
            actor.attackClip = attack;
            actor.moveStep = 0;
            std::vector<int> launches;
            for (int tick = 1; tick <= 12; ++tick) {
                if (melee && tick >= 8) target.x = 18.5f;
                actor.sightHeight = tick == 1 || (tick >= 4 && tick <= 7) ? 470 : 0;
                trial.update(world,target,{},.055f);
                if (!trial.shotEvents.empty()) launches.push_back(tick);
                const int expected = tick >= 8 ? walk.firstFrame + std::max(0,tick-10) :
                    strike.firstFrame + (tick < 5 ? 0 : tick == 5 ? 1 : 2);
                if (trial.spriteFrame[0] != expected)
                    throw std::runtime_error("Attack transition mismatch at tick " + std::to_string(tick) +
                        (melee ? " melee " : " ranged ") + std::to_string(trial.spriteFrame[0]) + " expected " + std::to_string(expected));
            }
            if (launches != std::vector<int>{melee ? 6 : 4})
                throw std::runtime_error("Wrong number or timing of enemy attacks");
            if (contact ? trial.impacts.size() != 1 || !trial.shots.empty() :
                          trial.shots.size() != 1 || !trial.impacts.empty())
                throw std::runtime_error("Expected a persistent flight or contact animation " +
                    std::to_string(contact) + "/" + std::to_string(melee) + " shots " +
                    std::to_string(trial.shots.size()) + " impacts " + std::to_string(trial.impacts.size()));
        }
    }
    // The first FL callback selects frame zero after the actor has already
    // run. Only the display pass sees the new trigger on this tick.
    set.durationMs[strike.firstFrame] = 0;
    projectile.step = 12.f / world.cellSide;
    Gameplay late(world);
    auto target = pose(world,18.5f,20.5f);
    late.update(world,target,{},.055f);
    late.update(world,target,{},.055f);
    auto &source = late.actors[0];
    source.x = 21.5f;
    source.baseZ = 0;
    source.attackClip = attack;
    source.moveStep = 0;
    late.update(world,target,{},.055f);
    if (late.shotEvents.size() != 1 || late.shots.size() != 1 ||
        late.shots.front().x != late.shotEvents.front().x)
        throw std::runtime_error("Display-pass flight moved before the next scheduler pass");
    const auto start = late.shots.front().x;
    late.update(world,target,{},.055f);
    if (!late.shotEvents.empty() || late.shots.size() != 1 || late.shots.front().x >= start)
        throw std::runtime_error("Display-pass flight missed the next scheduler pass");
}

// These decisions are also exercised against the original PE sight routine in trace-sight.py.
static void checkSight(World world) {
    world.objects = std::make_shared<ObjectSet>(*world.objects);
    auto &objects = *world.objects;
    auto enemy = *std::find_if(objects.items.begin(),objects.items.end(),[](const auto &a) { return a.kind == 9; });
    enemy.x = 20.5f;
    enemy.y = 20.5f;
    enemy.baseZ = 0;
    enemy.hidden = false;
    enemy.wakeDistance = 0;
    enemy.sound = "test-alert";
    objects.initialEnemyAliases.clear();
    objects.sightBoundary.assign(world.cells.size(),0);
    world.cells.assign(world.cells.size(),Cell{});
    world.doors = {};
    struct Case { int heading, dx, dy, flags, height, base; bool actor, seen; };
    for (auto c : {Case{0,0,1536,16,470,0,false,true}, {0,0,1536,2,470,0,false,false},
                   {0,0,1536,8,470,0,false,true}, {0,0,1536,16,470,470,false,false},
                   {0,0,1536,16,470,469,false,true}, {0,0,1536,1,470,0,true,false},
                   {0,0,1536,8,470,0,true,true}, {0,0,1536,16,0,0,false,false},
                   {0,513,1536,16,470,0,false,false}, {330,583,1024,2,470,0,false,false}}) {
        enemy.yawDegrees = c.heading;
        enemy.sightHeight = c.height;
        objects.items = {enemy};
        auto &wall = world.cells[21*world.width + (c.heading ? 21 : 20)];
        wall.sightFlags = c.actor ? 16 : c.flags;
        wall.sightHeight = c.base;
        if (c.actor) {
            auto blocker = enemy;
            blocker.y += 1;
            blocker.sightFlags = c.flags;
            blocker.sightHeight = c.base;
            blocker.sound.clear();
            objects.items.push_back(blocker);
        }
        Gameplay fight(world);
        auto view = pose(world,enemy.x+c.dx/world.cellSide,enemy.y+c.dy/world.cellSide);
        view.yaw = std::atan2(enemy.y-view.y,enemy.x-view.x);
        fight.update(world,view,{},.056f);
        const bool seen = soundCount(fight, enemy.sound) != 0;
        if (seen != c.seen) throw std::runtime_error("Enemy sight differs from native player-cell trace");
        wall = {};
    }
    auto &doorCell = world.cells[21*world.width+20];
    doorCell.sightDoor = 33;
    doorCell.sightFlags = 66;
    enemy.yawDegrees = 0;
    enemy.sightHeight = 470;
    objects.items = {enemy};
    for (auto phase : {DoorState::Closed,DoorState::Opening,DoorState::Open,DoorState::Closing}) {
        for (int frame : {0,1,3,4,12,13}) {
            if ((phase == DoorState::Closed && frame != 0) || (phase == DoorState::Open && frame != 13))
                continue;
            auto &state = world.doors.states[33];
            state.phase = phase;
            state.frame = frame;
            Gameplay fight(world);
            auto view = pose(world,enemy.x,enemy.y+3);
            view.yaw = -1.570796327f;
            fight.update(world,view,{},.056f);
            const bool seen = soundCount(fight, enemy.sound) != 0;
            const bool expected = phase != DoorState::Closed && !(phase == DoorState::Opening && frame == 0);
            if (seen != expected) throw std::runtime_error("Door phase did not match enemy alert");
        }
    }
    doorCell = {};
    world.doors = {};
    for (int dx : {213,216}) {
        enemy.yawDegrees = 0;
        enemy.sightHeight = 470;
        enemy.wakeDistance = 10;
        objects.items = {enemy};
        Gameplay fight(world);
        auto view = pose(world,enemy.x+dx/world.cellSide,enemy.y+512/world.cellSide);
        view.yaw = std::atan2(enemy.y-view.y,enemy.x-view.x);
        fight.update(world,view,{},.056f);
        if (fight.actors[0].yawDegrees != (dx == 213 ? 338 : 356))
            throw std::runtime_error("Enemy snapped outside the original 22-degree sector");
    }
    // A surviving hit records an alert. The sleeping actor exits idle on its next visibility pass.
    enemy.yawDegrees = 0;
    enemy.wakeDistance = 0;
    enemy.health = 100;
    objects.items = {enemy};
    Gameplay hit(world);
    auto view = pose(world,enemy.x-4,enemy.y);
    view.yaw = 3.14159265f;
    hit.shots.push_back({enemy.x,enemy.y,0.1f,0,1,0,2});
    hit.shots.back().damage = 1;
    hit.update(world,view,{},.056f);
    if (hit.enemyHealth[0] != 99 || !hit.soundEvents.empty())
        throw std::runtime_error("Off-screen damage did not preserve the pending alert");
    hit.update(world,view,{},.056f);
    if (!hit.soundEvents.empty()) throw std::runtime_error("Off-screen hit woke enemy prematurely");
    view.yaw = 0;
    hit.update(world,view,{},.056f);
    if (soundCount(hit, enemy.sound) != 1)
        throw std::runtime_error("Missing one-shot wake sound after surviving a hit");

}
static void checkPursuit(World world, bool wall = false, bool corner = false, bool probe = false) {
    world.objects = std::make_shared<ObjectSet>(*world.objects);
    auto &objects = *world.objects;
    auto enemy = *std::find_if(objects.items.begin(),objects.items.end(),[](const auto &a) { return a.kind == 9; });
    enemy.x = enemy.y = 25.5f;
    enemy.yawDegrees = 30;
    enemy.patrolTicks = 10;
    enemy.baseZ = 0;
    enemy.hidden = false;
    enemy.wakeDistance = 32;
    enemy.moveStep = 40.f/world.cellSide;
    enemy.burst = 0;
    objects.items = {enemy};
    objects.initialEnemyAliases.clear();
    objects.sightBoundary.assign(world.cells.size(),0);
    world.cells.assign(world.cells.size(),Cell{});
    world.doors = {};
    // This trace isolates a single movement callback per tick.
    objects.durationMs[objects.clips[enemy.clip].firstFrame] = 5000;
    if (wall) {
        // Seven unobstructed ticks bring the actor to the native wall fixture at full speed.
        enemy.x = (10336.f + 72) / world.cellSide;
        enemy.y = (10600.f - 129) / world.cellSide;
        enemy.patrolTicks = probe ? 6 : 100;
        enemy.unitsPerPixel = 2.f/world.cellSide;
        objects.items = {enemy};
        const auto &walk = objects.clips[enemy.clip];
        for (int frame = 0; frame < walk.count; ++frame)
            objects.frames[walk.firstFrame+frame].width = 64;

    }
    Gameplay fight(world);
    auto view = pose(world,enemy.x-4.6f,enemy.y+8);
    view.yaw = std::atan2(enemy.y-view.y,enemy.x-view.x);
    fight.update(world,view,{},.056f);
    // Keep only the scheduled actor pass after waking. Turn the target away for the last two samples.
    const std::pair<int,int> expected[] = {
        {-3,6}, {-9,18}, {-18,33}, {-30,54}, {-42,75}, {-57,102}, {-72,129}, {-90,153}, {-105,171}
    };
    for (int tick = 0; tick < (wall ? 19 : 9); ++tick) {
        if (wall && tick == 7) {
            for (int y = 0; y < world.height; ++y)
                for (int x = 0; x < world.width; ++x)
                    world.cells[y*world.width+x].solid = x == 19 || (corner && y == 21);
        }
        const auto &a = fight.actors[0];
        view.x = a.x - ((wall || tick < 7) ? 4.6f : 8.f);
        view.y = a.y + ((wall || tick < 7) ? 8.f : -4.6f);
        view.yaw = std::atan2(view.y-a.y,view.x-a.x);
        fight.update(world,view,{},.05501f);
        const int x = int(std::lround((a.x-enemy.x)*world.cellSide));
        const int y = int(std::lround((a.y-enemy.y)*world.cellSide));
        if (probe && tick == 7) {
            const bool rd = objects.raisingDead;
            const int heading = rd ? (corner ? 20 : 16) : (corner ? 30 : 8);
            const int tx = rd ? (corner ? 10324 : 10327) : (corner ? 10321 : 10330);
            const int ty = (!rd && corner) ? 10627 : 10630;
            if (a.yawDegrees != heading || std::lround(a.x*world.cellSide) != tx || std::lround(a.y*world.cellSide) != ty)
                throw std::runtime_error("Patrol obstacle probe differs from native turn and movement");
            break;
        }
        if (wall && tick >= 7) {
            const int sample = tick - 6;
            const int tx = std::max(10304,10336-15*sample);
            const int ty = corner ? std::min(10687,10600+27*sample) : 10600+27*sample;
            if (std::lround(a.x*world.cellSide) != tx || std::lround(a.y*world.cellSide) != ty)
                throw std::runtime_error("Enemy wall slide differs from native coordinate trace");
        } else if (std::pair{x,y} != expected[tick])
            throw std::runtime_error("Enemy displacement differs from native acceleration or coasting trace");
    }
}
static void checkEnemyHeight(World world) {
    world.objects = std::make_shared<ObjectSet>(*world.objects);
    auto &set = *world.objects;
    auto enemy = *std::find_if(set.items.begin(),set.items.end(),[](const auto &a) { return a.kind == 9; });
    enemy.x = 10496.f/world.cellSide;
    enemy.y = 10462.f/world.cellSide;
    enemy.baseZ = 512.f/world.cellSide;
    enemy.sightHeight = 470;
    enemy.hidden = false;
    enemy.yawDegrees = 0;
    enemy.moveStep = 40.f/world.cellSide;
    enemy.unitsPerPixel = 2.f/world.cellSide;
    enemy.wakeDistance = 32;
    enemy.burst = 0;
    enemy.patrolTicks = 100;
    const auto &walk = set.clips[enemy.clip];
    // The reference height trace calls the movement method once per sample.
    // Hold the initial image to exclude the extra turn on the last walk image.
    set.durationMs[walk.firstFrame] = 5000;
    for (int i = 0; i < walk.count; ++i) set.frames[walk.firstFrame+i].width = 64;
    set.items = {enemy};
    set.initialEnemyAliases.clear();
    set.sightBoundary.assign(world.cells.size(),0);
    world.doors = {};
    struct Case { int rise, gap, kind, flags = 16, base = 0; bool blocked = false, moving = false, door = false; };
    for (const auto c : {Case{300,1024,0}, {-300,1024,0}, {-471,1024,0}, {470,1024,0}, {0,579,0}, {0,1024,12},
                         {0,1024,0,8,0,true}, {0,1024,0,16,981}, {0,1024,0,16,982,true},
                         {0,1024,0,16,-19018}, {0,1024,0,16,-19019,true},
                         {0,1024,0,8,0,true,true}, {0,1024,0,16,981,false,true},
                         {0,1024,0,16,982,true,true},
                         {0,1024,0,66,982,true,false,true}, {0,1024,0,66,981,false,false,true}}) {
        world.cells.assign(world.cells.size(),Cell{});
        for (auto &tile : world.cells) {
            tile.floor = enemy.baseZ;
            tile.ceiling = tile.floor + 1024.f/world.cellSide;
        }
        set.items = {enemy};
        if (c.moving) {
            auto blocker = enemy;
            blocker.y = 21.5f;
            blocker.moveStep = 0;
            blocker.sightFlags = c.flags;
            blocker.sightHeight = c.base;
            set.items.push_back(blocker);
        }
        Gameplay fight(world);
        auto view = pose(world,enemy.x,enemy.y+8);
        view.yaw = -1.570796327f;
        fight.update(world,view,{},.056f);
        view.yaw = 1.570796327f;
        for (int tick = -6; tick <= 14; ++tick) {
            if (tick == 1) {
                for (int y = 21; y < world.height; ++y)
                    for (int x = 0; x < world.width; ++x) {
                        auto &tile = world.cells[y*world.width+x];
                        tile.floor = float(512+c.rise)/world.cellSide;
                        tile.ceiling = tile.floor + float(c.gap)/world.cellSide;
                        tile.terrainType = c.kind;
                        tile.sightFlags = c.moving ? 16 : c.flags;
                        tile.sightHeight = c.moving ? 0 : c.base;
                        if (c.door) {
                            tile.sightDoor = 33;
                            world.doors.states[33].phase = DoorState::Open;
                        }
                    }
            }
            fight.update(world,view,{},.05501f);
            if (tick < 1) continue;
            const auto &a = fight.actors[0];
            int y = tick*30, z = 512;
            if (c.rise > 0 && tick >= 2) z += c.rise;
            if (c.rise == -300) z = tick < 9 ? 512 : tick == 9 ? 362 : 212;
            if (c.rise == -471 || c.blocked) y = std::min(y,87);
            if (c.gap == 579) z = tick == 1 ? 287 : 159;
            if (c.kind == 12) z = tick < 11 ? 512 : tick == 11 ? 362 : 159;
            if (std::lround(a.y*world.cellSide) != 10600+y || std::lround(a.baseZ*world.cellSide) != z)
                throw std::runtime_error("Enemy step or vertical position differs from native height trace");
        }
    }
    // Two passable actors cross successive cell boundaries on the same tick.
    // Probe the moving layer through the door timer without moving either actor.
    world.doors = {};
    world.cells.assign(world.cells.size(),Cell{});
    for (auto &tile : world.cells) {
        tile.floor = enemy.baseZ;
        tile.ceiling = tile.floor + 2;
    }
    enemy.sightFlags = 16;
    enemy.y = 10594.f/world.cellSide;
    auto leader = enemy;
    leader.y = 11102.f/world.cellSide;
    for (int i = 0; i < walk.count; ++i) set.frames[walk.firstFrame+i].height = 100;
    set.items = {enemy,leader};
    Gameplay pair(world);
    // The overlap fixture steps the rear actor before the leader. Wake both
    // through the near 3x3 scan, which visits row 20 before row 21.
    set.traceLength = 16;
    auto view = pose(world,enemy.x,21.9f);
    view.yaw = -1.570796327f;
    pair.update(world,view,{},.056f);
    view = pose(world,enemy.x,enemy.y+8);
    view.yaw = 1.570796327f;
    for (int tick = -6; tick <= 2; ++tick) {
        pair.update(world,view,{},.05501f);
        if (tick < 0) continue;
        for (int i = 0; i < 2; ++i)
            if (std::lround(pair.actors[i].y*world.cellSide) != 10732+508*i+30*tick)
                throw std::runtime_error("Overlapping enemy motion differs from native trace");
        // Freeze movement in this snapshot without changing the mobile actor class.
        // Match trace-overlap.py before movement and after each pair of callbacks.
        auto &type = set.projectiles[2];
        type.singleStep = false;
        type.step = 1.f/world.cellSide;
        for (int floor : {512,600}) {
            world.cells[21*world.width+20].floor = floor/world.cellSide;
            for (int y : {10496,10687,10688,10751,10752,10815,10816,11008,11199,11200,11263,11264,11327,11328,11520}) {
                int target = -1;
                for (int dy : {0,-64,64}) {
                    if (dy && !set.raisingDead) continue;
                    const int row = (y+dy)/512;
                    if (row == (tick == 0 ? 20 : 21) && tick != 1) target = 0;
                    if (row == (tick == 0 ? 21 : 22)) target = 1;
                    if (target >= 0) break;
                }
                for (int z : {711,712,799,800}) {
                    Gameplay check = pair;
                    for (auto &a : check.actors) a.moveStep = .01f/world.cellSide;
                    check.shots = {{enemy.x,y/world.cellSide,z/world.cellSide,1,0,0,2}};
                    check.shots[0].damage = 1;
                    check.update(world,view,{},.055f);
                    const int hit = z < (y/512 == 21 ? floor : 512)+200 ? target : -1;
                    for (int i = 0; i < 2; ++i)
                        if (check.enemyHealth[i] != pair.enemyHealth[i] - int(i==hit))
                            throw std::runtime_error("Overlap hit mismatch at tick " + std::to_string(tick)
                                + " y=" + std::to_string(y) + " z=" + std::to_string(z)
                                + " floor=" + std::to_string(floor));
                    if ((hit >= 0) != check.shots.empty() ||
                        (hit >= 0 && (check.impacts.empty() || check.impacts.back().clip != type.actorImpact)))
                        throw std::runtime_error("Overlap collision effect mismatch");
                }
            }
        }
        world.cells[21*world.width+20].floor = enemy.baseZ;
        for (int y : {20,21,22}) {
            Door panel;
            panel.x = 20;
            panel.y = y;
            panel.type = 7;
            panel.mode = 1;
            panel.symbol = 33;
            world.doors.panels = {panel};
            auto &state = world.doors.states[33];
            state = {};
            state.phase = DoorState::Open;
            state.closeScheduled = true; // Probe an expiring closing callback.
            state.frame = 13;
            pair.updateDoors(world,view,.055f);
            const bool occupied = tick == 0 ? y != 22 : (y == 22 || (tick == 2 && y == 21));
            if ((state.phase == DoorState::Open) != occupied)
                throw std::runtime_error("Moving layer occupancy differs after overlapping enemy steps");
        }
        world.doors = {};
    }
    world.eyeHeight = 300.f/world.cellSide;
    world.cells[21*world.width+20].floor = 600.f/world.cellSide;
    set.items.clear();
    view = {enemy.x,11008.f/world.cellSide,1200.f/world.cellSide,0};
    for (int phase : {0,2,8}) {
        view.stepPhase = phase;
        for (int y : {10751,10752,11008,11263,11264}) {
            const bool center = y/512 == 21;
            const int threshold = (center ? 600 : 512) + 300 + 20*phase + 220;
            for (int z : {threshold-1,threshold}) {
                Gameplay g(world);
                g.shots = {{enemy.x,y/world.cellSide,z/world.cellSide,1,0,0,2}};
                g.shots[0].hostile = true;
                g.shots[0].damage = 1;
                g.update(world,view,{},.055f);
                const bool hit = (center || set.raisingDead) && z < threshold;
                if (g.health != 100-int(hit) || g.shots.empty()!=hit)
                    throw std::runtime_error("Player hit differs at floor boundary");
            }
        }
    }
}
static void check(World &world, bool rd) {
    auto view = pose(world, world.spawnX, world.spawnY);
    view.yaw = (world.spawnYawDegrees + 90.f) * .01745329252f;
    Gameplay game(world);
    int attacks = 0;
    for (int tick = 0; tick < 600; ++tick) {
        game.update(world, view, InputFrame{}, .055f);
        for (const auto &[name, source, action] : game.soundEvents)
            if (rd || name != "s1_008.wav")
                throw std::runtime_error("Unexpected sample at spawn");
        attacks += int(game.soundEvents.size());
    }
    std::cout << (rd ? "RD" : "Smuta") << " spawn: " << attacks << " sounds in 33 s, HP " << game.health
              << '\n';
    if (attacks != (rd ? 0 : 1) || game.health != 100)
        throw std::runtime_error("Unexpected attack at spawn");

    // Isolate one real level-1 actor to distinguish its WAV from another actor using the same sample.
    Gameplay fight(world);
    const auto &objects = *world.objects;
    const auto it = std::find_if(fight.actors.begin(), fight.actors.end(), [rd](const LevelObject &a) {
        return a.kind == 9 && a.x == (rd ? 9.5f : 20.5f) && a.y == 61.5f;
    });
    if (it == fight.actors.end())
        throw std::runtime_error("Missing level-1 test actor");
    const auto n = std::size_t(it - fight.actors.begin());
    if (it->hidden) {
        const auto trigger = std::find_if(world.cells.begin(), world.cells.end(), [&](const Cell &c) {
            return c.terrainType == 13 &&
                   objects.encounterGroups[c.symbol].find(char(it->symbol)) != std::string::npos;
        });
        if (trigger == world.cells.end() || fight.active[n])
            throw std::runtime_error("Missing encounter sensor");
        int cell = int(trigger - world.cells.begin());
        fight.update(world, pose(world, cell % world.width + .5f, cell / world.width + .5f), InputFrame{}, 0);
        if (!fight.active[n])
            throw std::runtime_error("Trigger left enemy dormant");
    }
    for (std::size_t i = 0; i < fight.actors.size(); ++i)
        if (fight.actors[i].kind == 9 && i != n)
            fight.active[i] = false;

    const auto &clip = objects.clips[it->attackClip];
    int cycle = 0;
    for (int j = 0; j < clip.framesPerDirection; ++j)
        cycle += 1 + objects.durationMs[clip.firstFrame + j] * 24 / 1000;

    view = pose(world, it->x + 1, it->y);
    view.yaw = 3.14159265359f;
    checkSharedSpread(world, fight, view, n);
    int alerts = 0;
    std::vector<int> calls, hits;
    fight.health = 10000;
    for (int tick = 1; tick <= 220; ++tick) {
        int prior = fight.health;
        fight.update(world, view, InputFrame{}, .055f);
        for (const auto &[name, source, action] : fight.soundEvents) {
            if (name == it->sound)
                ++alerts;
            if (name == it->attackSound)
                calls.push_back(tick);
        }
        if (fight.health < prior)
            hits.push_back(tick);
    }
    std::cout << (rd ? "RD " : "Smuta ") << it->attackSound << " voice calls " << calls.size()
              << ", damage ticks";
    for (int hit : hits)
        std::cout << " " << hit;
    std::cout << ", expected cycle " << cycle << " x 55 ms\n";
    if (alerts != 1 || calls.size() != 1 || hits.size() < 3)
        throw std::runtime_error("Unexpected repeated attack audio or missing hits");
    for (std::size_t j = 1; j < hits.size(); ++j)
        if (hits[j] - hits[j - 1] != cycle)
            throw std::runtime_error("Attack cycle mismatch");

    // Back away down an unobstructed corridor. The actor must leave melee, walk, and call out on re-entry.
    bool corridor = false;
    for (int dir = 0; dir < 4 && !corridor; ++dir) {
        const int dx[] = {1, -1, 0, 0}, dy[] = {0, 0, 1, -1};
        corridor = true;
        for (int d = 1; d <= 3; ++d) {
            const int x = int(it->x) + dx[dir] * d, y = int(it->y) + dy[dir] * d;
            if (x < 0 || y < 0 || x >= world.width || y >= world.height ||
                world.cells[y * world.width + x].solid || world.doors.blocks(x + .5f, y + .5f, 0))
                corridor = false;
        }
        if (corridor)
            view = pose(world, it->x + 3 * dx[dir], it->y + 3 * dy[dir]);
    }
    if (!corridor)
        throw std::runtime_error("No retreat corridor found");
    view.yaw = std::atan2(it->y - view.y, it->x - view.x);
    const float originalX = it->x, originalY = it->y;
    // The RD retreat ends on a sensor that summons two more enemies using the same sample.
    // Isolate this encounter after the separate real-map sensor assertion above.
    world.objects = std::make_shared<ObjectSet>(*world.objects);
    world.objects->encounterGroups.fill({});
    int returns = 0;
    for (int tick = 0; tick < 240; ++tick) {
        fight.update(world, view, InputFrame{}, .055f);
        returns += int(soundCount(fight, it->attackSound));
    }
    if (std::hypot(it->x - originalX, it->y - originalY) < 1.f || returns != 1)
        throw std::runtime_error("Enemy failed to pursue and re-enter melee once");
}

// Reuse the campaign FL timings, but isolate one opponent, with no walls,
// extra actors or terminating flights that could rotate the scheduler.
static void sustained(const char *dir, bool rd, int level, int difficulty, int index) {
    auto world = World::load(dir,rd,level,difficulty);
    auto &set = *world.objects;
    auto enemy = set.items.at(index);
    if (enemy.kind!=9 || enemy.attackClip<0 || !enemy.shotType)
        throw std::runtime_error("Missing campaign actor");
    const auto &attack = set.clips.at(enemy.attackClip);
    std::cout << "clip " << rd << ' ' << level << ' ' << difficulty << ' ' << index << ' '
              << (enemy.moveStep==0) << ' ' << enemy.attackSound;
    for (int i=0;i<attack.framesPerDirection;++i)
        std::cout << ' ' << set.durationMs.at(attack.firstFrame+i);
    std::cout << '\n';
    enemy.x=21.5f;
    enemy.y=20.5f;
    enemy.yawDegrees=90;
    enemy.baseZ=0;
    enemy.hidden=false;
    enemy.patrolTicks=0;
    enemy.wakeDistance=4;
    enemy.muzzleHeight=.3f;
    set.items={enemy};
    set.initialEnemyAliases.clear();
    set.sightBoundary.assign(world.cells.size(),0);
    set.traceLength=16;
    world.cells.assign(world.cells.size(),Cell{});
    world.doors={};
    auto &type=set.projectiles[enemy.shotType];
    type.singleStep=false;
    type.step=1.f/world.cellSide;
    auto player=pose(world,20.5f,20.5f);
    Gameplay game(world);
    game.update(world,player,{},.055f);
    for(int tick=1;tick<=100;++tick) {
        game.update(world,player,{},.055f);
        const auto count=soundCount(game, enemy.attackSound);
        if (count || !game.shotEvents.empty())
            std::cout << "event " << tick << ' ' << count << ' ' << game.shotEvents.size() << '\n';
    }
}

int main(int argc, char **argv) {
    if (argc==4 && std::string(argv[3])=="--sustained") {
        sustained(argv[1],false,2,1,68);
        sustained(argv[1],false,2,1,77);
        sustained(argv[1],false,7,1,76);
        sustained(argv[1],false,8,2,62);
        sustained(argv[1],false,1,1,0);
        sustained(argv[2],true,1,1,3);
        sustained(argv[1],false,5,1,89);
        sustained(argv[2],true,11,1,36);
        return 0;
    }
    if (argc != 3)
        return 2;
    try {
        for (int rd = 0; rd < 2; ++rd) {
            auto world = World::load(argv[rd + 1], rd != 0);
            checkEnemyHeight(world);
            checkPursuit(world);
            checkPursuit(world,true);
            checkPursuit(world,true,true);
            checkPursuit(world,true,false,true);
            checkPursuit(world,true,true,true);
            checkSight(world);
            checkWakeOrder(world);
            check(world, rd != 0);
        }
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
