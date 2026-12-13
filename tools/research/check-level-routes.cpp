#include "../../src/gameplay.hpp"
#include "../../src/checkpoint.hpp"
#include "../../src/input.hpp"
#include "../../src/scene.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <fstream>
#include <queue>
#include <stdexcept>

namespace {
using namespace smutard;
bool frameMode = false, traceDamage = false;
void (*routeBranch)(const struct Run &,int,int)=nullptr;
constexpr int frameHeight = 480;
void (*recordFrame)(const InputFrame &, const Gameplay &, const View &, const World &) = nullptr;
void (*recordSlot)(int) = nullptr;
// Optional raw-device round trip for check-campaign across map transitions.
InputFrame (*sampleFrame)(InputFrame,const View &,const Gameplay &,bool)=nullptr;
Input *routeInput=nullptr;
bool smutaPadRoute=false,keyboardRoute=false;
float toleranceSDL=0.f;
int delaySDL=0;
void (*sampleSlot)(Gameplay &,int)=nullptr;
constexpr float dt = .041f;
struct Run {
    World world;
    Gameplay game;
    View player;
    float acceleration = 0;
    int ticks = 0, travelled = 0;
    int horizonFrames = 6;
    float dodgeLimit = 1.6f;
    bool firstDifficulty = false, firstBridge = false, passage = false;
    float aimScale = 0.f;
    bool useAngle = false;
    float standOff = 0;
    bool crossing = false, crawl = false, commitToCrossing = false;
    bool straight=false,resupply=false,lure=false;
    bool tightPassage = false, finalLedge = false;
    bool holdPosition() const { return tightPassage && !(finalLedge && game.keys); }
    void ensureAmmo() {
        if (game.weapon && game.ammo[game.weapon])
            return;
        for (int id = 5; id > 0; --id)
            if (game.owned[id] && game.ammo[id]) {
                select(id);
                break;
            }
    }
    bool fire = true, allowDeath = false, bossOnly = false;
    explicit Run(const char *dir, bool rd, int level = 1, int difficulty = 1)
        : world(World::load(dir, rd, level, difficulty)), game(world),
          player{world.spawnX, world.spawnY, 0, (world.spawnYawDegrees + 90) * .01745329252f, 0} {}
    int cell(float x, float y) const { return int(y) * world.width + int(x); }

    std::vector<int> pathTo(int target, bool runningStep = false, int start = -1,
                            bool allowDanger = false) const {
        if (start < 0)
            start = cell(player.x, player.y);
        // Prefer a detour to breaking a barrel. Scenery cannot be cleared.
        std::vector<bool> obstacles(world.cells.size());
        for (std::size_t n = 0; n < game.actors.size(); ++n) {
            const auto &a = game.actors[n];
            if (!game.active[n]) continue;
            const int i = cell(a.x, a.y);
            if ((a.kind == 6 && !(world.cells[i].sightFlags & 16)) ||
                (!allowDanger && a.kind == 3 && !a.action && a.value < 0))
                obstacles[i] = true;
        }
        std::queue<int> pending;
        std::vector<int> prev(world.cells.size(), -1);
        pending.push(start);
        prev[start] = start;
        while (!pending.empty() && prev[target] < 0) {
            int i = pending.front();
            pending.pop();
            for (auto [dx, dy] : {std::pair{0, -1}, {1, 0}, {0, 1}, {-1, 0}}) {
                int x = i % world.width + dx, y = i / world.width + dy;
                if (x < 0 || y < 0 || x >= world.width || y >= world.height)
                    continue;
                int next = cell(float(x), float(y));
                const auto &c = world.cells[next];
                float rise = world.eyeHeight + (runningStep ? 160.f / world.cellSide : 0.f);
                if (world.cells[i].terrainType == 12)
                    rise = int(rise * world.cellSide) / 4 / world.cellSide;
                if (prev[next] >= 0 || obstacles[next] || (c.solid && !c.passableWall) ||
                    c.floor - world.cells[i].floor >= rise || c.ceiling - c.floor <= world.eyeHeight / 4)
                    continue;
                bool blocked = false;
                for (const auto &door : world.doors.panels) {
                    if (door.x != x || door.y != y || !world.doors.blocks(x + .5f, y + .5f, 0))
                        continue;
                    if (world.doors.states[door.symbol].phase != DoorState::Closed)
                        continue;
                    if (door.type != 7 || door.mode == 10 || (door.mask && !(door.mask & game.keys)))
                        blocked = true;
                }
                if (blocked)
                    continue;
                prev[next] = i;
                pending.push(next);
            }
        }
        if (prev[target] < 0 && !allowDanger)
            return pathTo(target, runningStep, start, true);
        if (prev[target] < 0)
            throw std::runtime_error("No route to " + std::to_string(target % world.width) + "," +
                                     std::to_string(target / world.width) + " from " +
                                     std::to_string(player.x) + "," + std::to_string(player.y));
        std::vector<int> path;
        for (int i = target; i != start; i = prev[i])
            path.push_back(i);
        std::reverse(path.begin(), path.end());
        return path;
    }

    int aimAtEnemy(int preferred = -1) const {
        int target = -1;
        float best = game.weapon == 1 ? 2.f : 18.f;
        for (std::size_t n = 0; n < game.actors.size(); ++n) {
            const auto &a = game.actors[n];
            if (a.kind != 9 || !game.active[n] || !game.enemyHealth[n])
                continue;
            if (!frameMode && bossOnly && world.objects->drops[a.drop].action != 10)
                continue;
            float dx = a.x - player.x, dy = a.y - player.y, distance = std::hypot(dx, dy);
            if (distance < .001f ||
                distance >= (int(n) == preferred ? (game.weapon == 1 ? 2.f : 18.f) : best))
                continue;
            bool visible = true;
            for (float k = .15f; k < distance; k += .2f) {
                float x = player.x + dx * k / distance, y = player.y + dy * k / distance;
                if (world.cells[cell(x, y)].solid || world.doors.blocks(x, y, 0)) {
                    visible = false;
                    break;
                }
            }
            if (visible) {
                if (int(n) == preferred)
                    return int(n);
                best = distance;
                target = int(n);
            }
        }
        return target;
    }

    // Try short sidesteps on copies. Only the chosen command is recorded.
    void dodge(InputFrame &input, float goalX, float goalY) {
        if (!game.health || world.floors.teleporting() || game.exitReached)
            return;
        bool danger = false;
        for (const auto &shot : game.shots)
            if (shot.hostile && std::hypot(shot.x - player.x, shot.y - player.y) < 5.f)
                danger = true;
        for (std::size_t n = 0; !danger && n < game.actors.size(); ++n) {
            const auto &a = game.actors[n];
            if (a.kind == 9 && game.active[n] && game.enemyHealth[n] &&
                std::hypot(a.x - player.x, a.y - player.y) < 2.8f)
                danger = true;
        }
        if (!danger)
            return;
        const auto doors = world.doors;
        const auto floors = world.floors;
        auto score = [&](InputFrame choice) {
            auto g = game;
            auto v = player;
            // Do not plan to rely on wall protection. The aim can change on
            // the next command and expose the player before the predicted hit.
            int shielded = 0;
            for (int t = 0; t < horizonFrames && g.health > shielded && !g.exitReached; ++t) {
                if (t && std::hypot(v.x - goalX, v.y - goalY) < .18f)
                    choice.forward = choice.right = 0;
                auto projected=choice;
                if (sampleFrame && crawl && game.keys && game.keys!=7) {
                    if (smutaPadRoute) {
                        const float angle=std::clamp(choice.yawDelta,-2.8f*dt,2.8f*dt);
                        const float diff=choice.yawDelta-.5f*angle;
                        projected.right=choice.right*std::cos(diff)+choice.forward*std::sin(diff);
                        projected.forward=choice.forward*std::cos(diff)-choice.right*std::sin(diff);
                        projected.yawDelta=angle;
                        projected.yawRate=angle/dt;
                    } else {
                        const float length=std::hypot(choice.forward,choice.right);
                        float right=std::abs(choice.right)>.38f*length?std::copysign(1.f,choice.right):0.f;
                        float forward=std::abs(choice.forward)>.38f*length?std::copysign(1.f,choice.forward):0.f;
                        const float scale=std::max(1.f,std::hypot(right,forward));
                        projected.right=right/scale;
                        projected.forward=forward/scale;
                        projected.run=choice.run && length>.65f;
                        projected.yawDelta=std::round(choice.yawDelta*400)*.0025f;
                    }
                }
                g.playFrame(world, v, projected, dt, frameHeight, false);
                shielded += g.shieldedDamage;
                choice.yawDelta = 0;
            }
            world.doors = doors;
            world.floors = floors;
            return std::pair{std::max(0,g.health-shielded), -std::hypot(v.x - goalX, v.y - goalY)};
        };
        auto best = score(input);
        if (best.first >= game.health)
            return;
        auto alt = input;
        alt.run = true;
        for (int k = 0; k < 8; ++k) {
            alt.forward = std::cos(k * .78539816f);
            alt.right = std::sin(k * .78539816f);
            const auto candidate = score(alt);
            if (candidate > best && candidate.first > 0 && candidate.second >= best.second - dodgeLimit) {
                best = candidate;
                input = alt;
            }
        }
    }
    bool frame(InputFrame input) {
        const int before = game.health;
        const auto count = game.actors.size();
        const bool waiting=game.awaitingUse();
        if (sampleFrame) input=sampleFrame(input,player,game,!world.floors.teleporting());
        const bool revived = game.playFrame(world, player, input, dt, frameHeight, false);
        if (routeInput) {
            if (revived) routeInput->centerView();
            else if (waiting && !game.awaitingUse()) routeInput->restoreLook(player.horizon,player.pitchHalfDegrees);
        }
        if (traceDamage) {
            for (auto n = count; n < game.actors.size(); ++n) {
                const auto &a = game.actors[n];
                if (a.kind == 3 && a.action == 0 && a.value < 0)
                    std::cerr << "Trap " << ticks << " at " << a.x << "," << a.y << " value " << a.value << '\n';
            }
            if (game.health < before)
                std::cerr << "Damage " << ticks << " at " << player.x << "," << player.y
                          << " HP " << before << " -> " << game.health << '\n';
        }
        if (recordFrame)
            recordFrame(input, game, player, world);
        return revived;
    }
    void select(int slot) {
        if (frameMode && game.exitReached)
            return;
        if (sampleSlot) return sampleSlot(game,slot);
        // The simulation route records accepted native changes only. The SDL
        // routes above send all physical requests, including retries.
        if (game.selectWeapon(slot) && recordSlot)
            recordSlot(slot);
    }
    void tick(float x, float y, int preferred = -1, int hazard = -1) {
        if (frameMode && game.exitReached)
            return;
        if((smutaPadRoute || (sampleFrame && passage)) && allowDeath && game.weapon && !game.ammo[game.weapon]) ensureAmmo();
        const bool trapApproach = ((keyboardRoute || (smutaPadRoute && player.x>16)) && game.keys == 3 && player.y > 51) ||
                                  (smutaPadRoute && game.keys == 1 && player.x < 31 && player.y > 40);
        if (sampleFrame && crawl && trapApproach && hazard < 0 && !crossing) {
            for(int n=int(game.actors.size())-1; n>=0;--n){
                const auto &obj=game.actors[n];
                if(!game.active[n] || obj.kind!=3 || obj.action!=0 || obj.value>=0)continue;
                const float range=std::hypot(obj.x-player.x,obj.y-player.y);
                if(range>.5f && range<2.f &&
                   std::hypot(obj.x-x,obj.y-y)<std::hypot(player.x-x,player.y-y)) {
                    hazard=n;
                    x=player.x;
                    y=player.y;
                    break;
                }
            }
        }
        const int from = cell(player.x, player.y);
        const float dx = x - player.x, dy = y - player.y, distance = std::hypot(dx, dy);
        const float direction = std::atan2(dy, dx);
        const bool doorAhead = distance > .001f && world.doors.blocks(player.x + std::cos(direction),
                                                                      player.y + std::sin(direction), .01f);
        int target = game.weapon && !doorAhead && !straight ? aimAtEnemy(preferred) : -1;
        View aim = player;
        aim.yaw = target >= 0 ? std::atan2(game.actors[target].y - player.y, game.actors[target].x - player.x)
                              : direction;
        InputFrame input;
        const int height = frameMode ? frameHeight : 200;
        aim.setHorizon(0, height);
        if (aimScale > 0 && target >= 0 && hazard < 0) {
            const auto &a = game.actors[target];
            const float top = a.unitsPerPixel * world.objects->frames[game.spriteFrame[target]].height;
            const float dz = a.baseZ + top * aimScale - (player.z - 100.f / world.cellSide);
            const float range = std::max(.01f, std::hypot(a.x - player.x, a.y - player.y));
            if (dz < 0) {
                const float pixels = useAngle ? std::atan2(dz, range) * 57.29578f * (2.f * (height / 40) / 5)
                                              : dz * height * .53333f / range;
                aim.setHorizon(std::max(-height / 3, int(std::lround(pixels))), height);
            }
        }
        // The last carrier stands on the higher step, above the automatic aim limit.
        if (finalLedge && firstDifficulty && !game.keys && int(player.x) == 41 &&
            int(player.y) == 4 && target >= 0)
            aim.setHorizon(height / 5, height);
        if (hazard >= 0) {
            const auto &item = game.actors[hazard];
            const float dx = item.x - player.x, dy = item.y - player.y;
            const float dz = item.baseZ + 145.f / world.cellSide - player.z;
            aim.yaw = std::atan2(dy, dx);
            aim.setHorizon(std::clamp(int(std::lround(height * (4.f / 3.f) * .4f * dz /
                                                      std::max(.01f, std::hypot(dx, dy)))),
                                      -height / 3, height / 3),
                           height);
        }
        const auto destructible = [&](const Door &d) {
            return d.mode == 10 && d.x == int(player.x + std::cos(direction)) &&
                   d.y == int(player.y + std::sin(direction));
        };
        input.fire =
            fire &&
            (hazard >= 0 || target >= 0 ||
             (doorAhead && std::any_of(world.doors.panels.begin(), world.doors.panels.end(), destructible)));
        // Do not set off the stationary enemies beside the last plate.
        if (crawl && game.keys == 7 && player.y < 12 && player.x < 12)
            aim.yaw = (firstDifficulty ? 30.f : 45.f) * .01745329252f;
        if (crawl && game.keys == 7 && player.y < 14)
            input.fire = false;
        if (smutaPadRoute && crawl && game.keys==3 && player.y<24 && hazard<0 &&
            std::abs(std::remainder(player.yaw-aim.yaw,6.28318530718f)) > 1.20f)
            input.fire=false;
        input.use = doorAhead;
        input.run = distance > .001f;
        acceleration =
            std::clamp(acceleration + (input.run ? 1 : -1) * dt * (41.f / (250 * .055f)), 0.f, 1.f);
        const float length = std::min(distance, world.moveSpeed * 2 * dt * acceleration);
        if (frameMode) {
            input.horizon = aim.horizon;
            input.yawDelta = std::remainder(player.yaw - aim.yaw, 6.28318530718f);
            if (input.run) {
                const float stick = length / (world.moveSpeed * 2 * dt * acceleration);
                input.forward = std::cos(direction - aim.yaw) * stick;
                input.right = -std::sin(direction - aim.yaw) * stick;
            }
            if (world.floors.teleporting())
                acceleration = 0;
            if (!crossing && !holdPosition() && target >= 0 && hazard < 0 && game.weapon > 1) {
                const auto &a = game.actors[target];
                const float top =
                    a.baseZ + a.unitsPerPixel * world.objects->frames[game.spriteFrame[target]].height;
                const float r = std::hypot(a.x - player.x, a.y - player.y);
                if (r < 3 && player.z - 100.f / world.cellSide - top > (r - .45f) * .55f) {
                    input.run = true;
                    input.forward = -1;
                    input.right = 0;
                }
            }
            // Keep away from enemies in the low passages while firing.
            if (crawl && target >= 0 && hazard < 0 && game.weapon > 1 && !lure) {
                const auto &a = game.actors[target];
                const float r = std::hypot(a.x - player.x, a.y - player.y);
                if (player.x > 29 && player.x < 42 && int(player.y) == 25 && int(a.y) == 25) {
                    const float limit = 1.95f;
                    if (r < limit) {
                        input.run = true;
                        input.forward = r < limit - .35f ? -1.f : 0.f;
                        input.right = 0;
                    }
                }
                const bool south = (player.x > 13 && player.x < 22 && int(player.y) == 53 && int(a.y) == 53) ||
                                   (game.keys && player.y > 49 && player.x > 18);
                const bool north = game.keys >= 3 && player.y < 20 && player.x > 26;
                if (crawl && ((south && r < 2.45f) || (north && r < 1.65f))) {
                    input.run = true;
                    input.forward = -1;
                    input.right = 0;
                }
            }
            // Keep space to retreat at the first encounter and the exit on level 6.
            const float distanceLimit = game.keys == 7 ? 4.6f : standOff;
            if (standOff &&
                (resupply || (game.keys == 7 && player.x > 40 && player.x < 50 && player.y > 14 && player.y < 19) ||
                 (firstBridge && game.keys == 1 && player.x < 13 && player.y > 30 && player.y < 38)) &&
                target >= 0 && hazard < 0 && game.weapon > 1 && game.ammo[game.weapon]) {
                const auto &a = game.actors[target];
                const float r = std::hypot(a.x - player.x, a.y - player.y);
                if (r < distanceLimit && a.baseZ + .3f >= world.cells[from].floor) {
                    input.run = true;
                    input.forward = r < distanceLimit - .35f ? -1.f : 0.f;
                    input.right = 0;
                }
            }
            const auto &here = world.cells[from];
            if (!crossing && ((sampleFrame && crawl && game.keys && game.keys!=7) || !(crawl && here.ceiling - here.floor < 1.2f)))
                dodge(input, x, y);
            frame(input);
        } else {
            player = aim;
            if (length > 0) {
                int steps = int(std::ceil(length / .12f));
                const float forward = std::cos(direction - player.yaw) * length / steps;
                const float right = -std::sin(direction - player.yaw) * length / steps;
                for (int n = 0; n < steps; ++n)
                    movePlayer(world, player, forward, right, dt / steps);
            } else
                movePlayer(world, player, 0, 0, dt);
            updateFloor(world, player, dt);
            world.doors.use(player.x, player.y, player.yaw, game.keys);
            game.updateDoors(world, player, dt);
            game.update(world, player, input, dt);
        }
        ++ticks;
        if (cell(player.x, player.y) != from)
            ++travelled;
        if (frameMode && !allowDeath && !game.health) {
            frame({});
            InputFrame use{};
            use.use = true;
            if (!frame(use))
                throw std::runtime_error("Out of lives on first level");
            acceleration = 0;
        }
        if (!allowDeath && game.health <= 0)
            throw std::runtime_error("Player killed at " + std::to_string(player.x) + "," +
                                     std::to_string(player.y));
    }
    // Keep aiming while approaching a waypoint or waiting for the group.
    void defend(float x, float y, int frames) {
        for (int t = 0; t < frames && game.health; ++t) {
            ensureAmmo();
            tick(x, y);
        }
    }
    void clearBarrel(int cellIndex) {
        for (std::size_t n=0; n<game.actors.size(); ++n) {
            const auto &item = game.actors[n];
            if (!game.active[n] || item.kind != 3 || item.action != 0 || item.value >= 0 ||
                cell(item.x,item.y) != cellIndex)
                continue;
            if (game.owned[1] && game.ammo[1]) select(1);
            for (int step=0; step<50 && game.active[n] && game.health; ++step)
                tick(player.x,player.y,-1,int(n));
            break;
        }
    }
    void go(int x, int y, bool runningStep = false, int retries = 3) {
        auto route = pathTo(y * world.width + x, runningStep);
        int previous=cell(player.x,player.y);
        for (int i : route) {
            clearBarrel(i);
            float tx = i % world.width + .5f, ty = i / world.width + .5f;
            float tolerance = world.cells[i].terrainType == 12 ? .10f : .005f;
            tolerance=std::max(tolerance,toleranceSDL);
            const bool inCanal = frameMode && world.objects->raisingDead && world.cells[i].terrainType == 12;
            // Give the player time to finish a fight at the canal exit as well.
            const int limit = sampleFrame || finalLedge || crawl ||
                              (frameMode && world.objects->raisingDead) ? 2000 : 250;
            for (int k = 0;
                 k < limit && std::hypot(tx - player.x, ty - player.y) > tolerance; ++k) {
                if (frameMode && game.exitReached)
                    return;
                if (allowDeath && !game.health)
                    return;
                // A trap can spawn in the next cell after the path was planned.
                if (sampleFrame && world.objects->raisingDead && k==1000) clearBarrel(i);
                // Dodging may take us down a ledge or behind another actor.
                if (sampleFrame && world.objects->raisingDead && retries > 0 && (k == 400 || k == 1550)) {
                    const int here = cell(player.x, player.y);
                    const float rise = world.cells[i].floor - world.cells[here].floor;
                    if (here != previous && here != i && (k == 1550 || rise >= world.eyeHeight + 160.f / world.cellSide))
                        return go(x, y, runningStep, retries - 1);
                }
                const int lives = game.lives;
                if (holdPosition() && k == 75 && game.owned[1] && game.ammo[1])
                    select(1);
                if(resupply && game.owned[4] && game.ammo[4] && game.weapon!=4) select(4);
                if (resupply || (sampleFrame && k>=250) || (finalLedge && game.keys))
                    ensureAmmo();
                // Stop dodging when the current repeatedly pushes us out of the doorway.
                crossing = (commitToCrossing && k >= 75) || (smutaPadRoute && allowDeath && k>=180);
                const auto &flow = world.cells[cell(player.x,player.y)];
                float aimX = tx, aimY = ty;
                // In RD 10 the current turns at a corner inside the canal.
                const bool inChannel = inCanal && flow.terrainType == 12;
                if (commitToCrossing && k >= 35 && flow.terrainType == 12 &&
                    (world.cells[i].terrainType != 12 || (inChannel && k >= 100))) {
                    if (flow.action == 100) aimX -= float(flow.value/24)*2/world.cellSide;
                    if (flow.action == 102) aimY -= float(flow.value/24)*2/world.cellSide;
                }
                const bool wasStraight = straight;
                if (inChannel && k >= 200) straight = true;
                tick(aimX, aimY, crossing && smutaPadRoute ? game.enemyAtCell(i) : -1);
                straight = wasStraight;
                crossing = false;
                if (game.lives < lives)
                    return go(x, y, runningStep);
            }
            previous=i;
            if (std::hypot(tx - player.x, ty - player.y) > tolerance)
                throw std::runtime_error("Obstructed at " + std::to_string(player.x) + "," +
                                         std::to_string(player.y) + " heading to " + std::to_string(tx) + "," +
                                         std::to_string(ty) + " enemy=" + std::to_string(game.enemyAtCell(i)) +
                                         " destination=" + std::to_string(x) + "," + std::to_string(y));
        }
        std::cout << "reached " << x << "," << y << " tick=" << ticks << " HP=" << game.health
                  << " keys=" << game.keys << " weapon=" << game.weapon << " ammo=" << game.ammo[game.weapon]
                  << "\n";
    }
};

// Test player strategy for 41 ms commands. Rows are Smuta difficulties 1-3 and RD.
constexpr int frameDetours[][12] = {
    {0, 0, 10, 9, 5, 15, 7, 9, 10, 9, 6},
    {0, 0, 5, 8, 7, 14, 7, 8, 5, 7, 6},
    {0, 0, 4, 10, 12, 11, 14, 5, 7, 14, 7},
    {0, 0, 7, 5, 9, 12, 9, 15, 7, 5, 10, 14},
};
constexpr int lookahead[][12] = {
    {0, 7, 4, 6, 5, 5, 7, 5, 5, 7, 4},
    {0, 10, 6, 7, 5, 4, 4, 7, 5, 4, 7},
    {0, 3, 4, 7, 6, 4, 3, 5, 8, 8, 7},
    {0, 3, 3, 12, 6, 5, 6, 4, 6, 4, 7, 5},
};
constexpr float retreatLimit[][12] = {
    {1.6f, 1.6f, 2.0f, 2.0f, 1.6f, 2.0f, 1.6f, 1.6f, 2.0f, 1.6f, 1.6f},
    {1.6f, 1.6f, 1.6f, 0.75f, 1.6f, 2.0f, 2.0f, 0.75f, 2.0f, 1.6f, 2.0f},
    {1.6f, 0.75f, 0.75f, 0.75f, 2.0f, 1.6f, 0.75f, 1.6f, 1.6f, 1.6f, 1.6f},
    {1.6f, 0.75f, 0.75f, 1.6f, 1.6f, 0.75f, 1.6f, 1.6f, 1.6f, 0.75f, 0.75f, 2.0f},
};
// Allow the first encounter to develop before moving on each map.
// Normalized and SDL recordings reach the same obstacles at different times.
static int entranceWait(bool rd, int difficulty, int level) {
    constexpr int replay[][12] = {
        {0, 1, 3, 1, 3, 5, 13, 1, 3, 34, 11},
        {0, 44, 0, 13, 13, 2, 5, 2, 9, 30, 16},
        {0, 8, 13, 40, 19, 3, 5, 19, 0, 4, 4},
        {0, 0, 3, 7, 40, 100, 3, 17, 30, 11, 22, 5},
    };
    constexpr int device[][12] = {
        {0, 19, 1, 1, 1, 32, 0, 4, 13, 34, 0}, // Smuta keyboard
        {0, 4, 0, 7, 1, 3, 13, 3, 7, 5, 5}, // Smuta twin-stick
        {0, 0, 3, 7, 40, 1, 0, 17, 30, 0, 0, 1}, // RD keyboard
        {0, 0, 3, 7, 40, 4, 3, 17, 30, 11, 0, 1}, // RD twin-stick
    };
    if (sampleFrame) return device[(rd ? 2 : 0) + !keyboardRoute][level];
    return replay[rd ? 3 : difficulty - 1][level];
}

Gameplay firstLevel(const char *data, bool rd, int difficulty = 1) {
    Run run(data, rd, 1, difficulty);
    run.aimScale = frameMode || !rd ? .55f : 0.f;
    run.horizonFrames = difficulty == 3 ? 3 : 8;
    run.dodgeLimit = difficulty == 1 ? 2.f : .75f;
    if (frameMode) {
        run.player = spawnView(run.world);
        const int row = rd ? 3 : difficulty - 1;
        run.horizonFrames = lookahead[row][1];
        run.dodgeLimit = retreatLimit[row][1];
        const int wait = entranceWait(rd,difficulty,1);
        for (int i = 0; i < wait; ++i)
            run.tick(run.player.x, run.player.y);
    }
    if (rd) {
        run.fire = frameMode;
        run.go(3, 60); // Starting halberd.
        if (routeBranch) routeBranch(run,1,run.cell(3,60));
        if (frameMode)
            run.go(17, 57);
        run.go(22, 58);
    } else {
        run.go(32, 61); // Starting platform, beside the ammunition.
        run.go(29, 56); // Halberd on the starting platform.
        run.go(45, 44); // Remote opening of the side passage.
        // Reaching a waypoint may precede the player callback that activates it.
        if (sampleFrame) for (int i=0;i<4;++i) run.frame({});
        run.go(36, 60); // Firearm.
        if (routeBranch) routeBranch(run,1,run.cell(36,60));
        const int settle[] = {0, 64, 98, 69};
        for (int tick = 0; tick < (frameMode ? settle[difficulty] : 3); ++tick)
            run.tick(run.player.x, run.player.y);

        run.go(8, 52);  // Yellow key.
        if (sampleFrame) for (int i=0;i<delaySDL;++i) run.frame({});
        run.go(23, 55); // Blue key.
        if (sampleFrame) for (int i=0;i<4;++i) run.frame({});
        run.go(18, 55);
        run.go(18, 57); // Restorative pickup in the blue-key chamber.
        for (int tick = 0; tick < 35; ++tick)
            run.tick(run.player.x, run.player.y);
        run.go(28, 41); // Activate the group containing the green-key carrier.
        const auto &actors = run.game.actors;
        if (difficulty == 1) {
            auto enemy =
                std::find_if(actors.begin(), actors.end(), [](const auto &a) { return a.symbol == 0xc1; });
            if (enemy == actors.end())
                throw std::runtime_error("Missing green-key carrier");
            int i = int(enemy - actors.begin());
            for (int t = 0; t < 400; ++t) {
                if (!run.game.active[i] && run.game.enemyHealth[i] == 0)
                    break;
                if (!run.game.enemyHealth[i] || run.aimAtEnemy(i) == i)
                    run.tick(run.player.x, run.player.y, i);
                else {
                    const int next = run.cell(actors[i].x, actors[i].y);
                    const auto route = run.pathTo(next);
                    if (route.empty())
                        run.tick(run.player.x, run.player.y, i);
                    else
                        run.tick(route.front() % run.world.width + .5f, route.front() / run.world.width + .5f,
                                 i);
                }
            }
        }
        const auto key = std::find_if(actors.begin(), actors.end(), [](const auto &a) {
            return a.kind == 3 && a.action == 10 && a.value == 4;
        });
        if (key == actors.end())
            throw std::runtime_error("Missing green key");
        run.go(int(key->x), int(key->y));
        if (sampleFrame) for (int i=0;i<4 && !(run.game.keys & 4);++i) run.frame({});
        if (!(run.game.keys & 4))
            throw std::runtime_error("Green key not collected");
        run.go(30, 38);
    }
    for (int step = 0; step < 40 && !run.game.exitReached; ++step)
        run.tick(run.player.x, run.player.y);
    if (!run.game.exitReached)
        throw std::runtime_error("Exit did not activate");
    std::cout << (rd ? "RD" : "Smuta") << " exit, " << run.travelled << " cells, " << run.ticks << " ticks\n";
    return run.game;
}
Gameplay followRoute(const char *dir, bool rd, int level, int difficulty, const std::filesystem::path &path,
                     const Gameplay &previous) {
    Run run(dir, rd, level, difficulty);
    run.allowDeath = true;
    run.commitToCrossing = frameMode && level >= (rd ? 7 : (sampleFrame ? 5 : 4));
    run.passage = frameMode && !rd && level == 8;
    run.finalLedge = frameMode && !rd && level == 10;
    run.tightPassage = frameMode && !rd && ((level == 6 && difficulty != 3) || level == 10);
    if (frameMode && !rd && difficulty == 2 && level == 6)
        run.standOff = 4.6f;
    run.crawl = frameMode && !rd && level == 7 && difficulty != 3;
    if (frameMode) {
        // Aim height as a fraction of the current target sprite.
        constexpr float aimHeight[][12] = {
            {0, 0, .35f, 1.f, .55f, .55f, .75f, .55f, .55f, .35f, 0.55f},
            {0, 0, 1.f, 1.f, 0.55f, 1.0f, 1.0f, 0.9f, 1.0f, .55f, 0.55f},
            {0, 0, .35f, .9f, 1.0f, 0.55f, 0.3f, 0.55f, 1.f, .55f, .55f},
            {0, 0, .55f, .75f, .55f, .5f, .55f, .35f, .55f, .5f, .6f, 0.35f},
        };
        run.aimScale = aimHeight[rd ? 3 : difficulty - 1][level];
        run.useAngle = rd ? level == 9 || level == 10 || level == 11 :
            (difficulty == 1 && level == 5) ||
            (difficulty == 2 && (level == 3 || level == 7 || level == 10)) ||
            (difficulty == 3 && (level == 2));
    }
    run.firstDifficulty = difficulty == 1;
    run.firstBridge = frameMode && !rd && level == 6 && difficulty == 1;
    if (run.firstBridge)
        run.standOff = 2.6f;
    run.bossOnly = (rd && level == 11) || (!rd && ((level == 3 && difficulty != 1) || level == 4));
    restoreInventory(Checkpoint{level, previous.health, previous.maxHealth, previous.weapon, previous.ammo,
                                previous.capacity, previous.owned, difficulty, 5},
                     run.game);
    run.player = spawnView(run.world);
    // Maximum detour for supplies by Smuta difficulty and level.
    constexpr int detours[3][11] = {
        {0, 0, 11, 7, 6, 9, 4, 4, 20, 3, 16},
        {0, 5, 4, 5, 5, 5, 5, 3, 4, 5, 9},
        {0, 5, 9, 5, 5, 5, 5, 7, 5, 5, 9},
    };
    const int routeIndex = rd ? 3 : difficulty - 1;
    run.horizonFrames = lookahead[routeIndex][level];
    run.dodgeLimit = retreatLimit[routeIndex][level];

    int supplyRadius = frameMode ? frameDetours[routeIndex][level]
                       : rd      ? (level == 11 ? 7 : 5)
                                 : detours[difficulty - 1][level];
    if (frameMode && !rd) {
        // Normalized input can turn instantly. Keep its supply trips separate
        // from the keyboard and pad paths around the bridges and portals.
        constexpr int supplyTrips[3][11] = {
            {0, 0, 10, 9, 3, 15, 5, 7, 7, 9, 6},
            {0, 0, 5, 8, 8, 14, 9, 8, 9, 7, 9},
            {0, 0, 4, 10, 12, 5, 14, 5, 7, 14, 9},
        };
        if (!sampleFrame) supplyRadius = supplyTrips[difficulty - 1][level];
        if (smutaPadRoute && level == 6) {
            supplyRadius = 6;
            // Anticipate damage over the longer approach to the broken bridge.
            run.horizonFrames = 25;
        }
        if (smutaPadRoute && level == 8) {
            supplyRadius = 13;
            run.horizonFrames = 6;
        }
    }
    const bool keyboardPillars=sampleFrame && rd && level==5 && keyboardRoute;
    if (keyboardPillars) supplyRadius=9;
    if (sampleFrame && rd && level == 8 && !keyboardRoute) {
        // Keep the stick route near the main corridor during the large ambush.
        run.horizonFrames = 7;
        supplyRadius = 5;
    }
    if (sampleFrame && !rd && level==2) {
        // Avoid long return trips through the crowded starting corridor.
        supplyRadius=smutaPadRoute?8:5;
        if(smutaPadRoute) run.aimScale=.55f;
    }
    if (smutaPadRoute && level==3) {
        run.horizonFrames=5;
        run.dodgeLimit=1.6f;
        run.aimScale=.7f;
    }
    if (sampleFrame && rd && level == 4) supplyRadius = keyboardRoute ? 6 : 5;
    if (sampleFrame && keyboardRoute && run.firstBridge) supplyRadius = 5;
    bool supplied=false;
    auto gather = [&] {
        const int start = run.cell(run.player.x, run.player.y);

        if (run.world.cells[start].terrainType == 13 && run.world.cells[start].value < 0)
            return;
        std::vector<int> best;
        float rating = 0;
        for (std::size_t n = 0; n < run.game.actors.size(); ++n) {
            const auto &item = run.game.actors[n];
            if (!run.game.active[n] || (item.kind != 3 && item.kind != 10))
                continue;
            if(sampleFrame && run.crawl && !run.game.keys && run.cell(item.x,item.y)==run.cell(32,30))continue;
            int gain = 0;
            if (item.action == 0)
                gain = std::min(item.value, run.game.maxHealth - run.game.health);
            if (item.action >= 52 && item.action <= 59 && item.value > 0)
                gain = 40;
            if (item.action >= 62 && item.action <= 69 && run.game.owned[item.action % 10] &&
                run.game.ammo[item.action % 10] < 5)
                gain = 25;
            // Top off before the long western corridor even with only a small deficit.
            const int minimum = frameMode && rd && level == 7 && start == run.cell(14,24) ? 1 : 8;
            if (gain < minimum || std::hypot(item.x - run.player.x, item.y - run.player.y) > supplyRadius)
                continue;
            std::vector<int> path;
            try {
                path = run.pathTo(run.cell(item.x, item.y));
            } catch (const std::runtime_error &) {
                continue;
            }
            if (path.empty() || path.size() > std::size_t(supplyRadius))
                continue;
            int last = start;
            bool reversible = true;
            for (int i : path) {
                if (std::abs(run.world.cells[last].floor - run.world.cells[i].floor) >= run.world.eyeHeight)
                    reversible = false;
                last = i;
            }
            if (!reversible)
                continue;
            if (std::any_of(path.begin(), path.end(), [&](int i) {
                    const auto &c = run.world.cells[i];
                    return (c.terrainType == 13 && c.value < 0) || run.world.objects->exits[i];
                }))
                continue;
            float score = float(gain) / (1 + path.size());
            if (score > rating) {
                best = path;
                rating = score;
            }
        }
        if (!best.empty()) {
            run.go(best.back() % run.world.width, best.back() / run.world.width);
            if (!run.game.health)
                return;
            run.go(start % run.world.width, start / run.world.width);
        }
    };
    if (run.crawl)
        for (int j = 0; j < 7; ++j)
            run.tick(run.player.x, run.player.y);
    int wait = !rd && difficulty == 1 && level == 10 ? 16 : 0;
    if (frameMode) wait = entranceWait(rd,difficulty,level);
    for (int tick = 0; tick < wait; ++tick)
        run.tick(run.player.x, run.player.y);
    std::ifstream route(path);
    if (!route)
        throw std::runtime_error("Missing route " + path.string());
    int resumeAt = -1;
    int entered, destination, portals = 0, portalsAtRestart = 0;
    while (route >> entered >> destination) {
        if (routeBranch && run.game.health) routeBranch(run,level,entered);
        if (entered < 0 || entered >= int(run.world.cells.size()) || destination < 0 ||
            destination >= int(run.world.cells.size()))
            throw std::runtime_error("Invalid route cell");
        if (run.game.health == 0) {
            std::cerr << "Death on level " << level << " at " << run.player.x << "," << run.player.y
                      << " keys=" << run.game.keys << "\n";
            if (frameMode) {
                // Release Use before requesting a fresh press after a fatal door interaction.
                constexpr int respawnWait[][12] = {
                    {1, 1, 3, 17, 17, 30, 17, 12, 17, 17, 10, 1},
                    {1, 1, 1, 1, 1, 1, 9, 6, 6, 1, 9, 1},
                    {1, 1, 1, 1, 1, 1, 1, 1, 2, 1, 1, 1},
                    {1, 1, 1, 1, 1, 19, 1, 7, 1, 19, 1, 1},
                };
                const int pause = respawnWait[routeIndex][level];
                for (int i = 0; i < pause; ++i)
                    run.frame({});
                InputFrame use{};
                use.use = true;
                const bool revived = run.frame(use);
                run.ticks += pause + 1;
                if (run.game.lives && (!revived || !run.game.health || run.player.horizon))
                    throw std::runtime_error("Failed to respawn through playFrame");
            } else
                run.game.updateDeath(run.world, run.player, true, dt, 480);
            if (!run.game.lives)
                throw std::runtime_error("Out of lives");
            run.acceleration = 0;
            route.clear();
            resumeAt = -1;
            // The route starts over on respawn. Keep the total for diagnostics.
            portalsAtRestart = portals;
            route.seekg(0);
            continue;
        }
        if (run.game.exitReached)
            break;
        // A supply detour can rejoin the path several waypoints later.
        if (resumeAt >= 0) {
            if (entered != resumeAt) continue;
            resumeAt = -1;
        }
        // Stay on course while running across a gap.
        const bool careful = run.firstBridge || run.crawl;
        const bool nearGap =
            (run.crawl && run.game.keys == 7 && run.player.y < 10 && run.player.x > 15) ||
            (run.passage && ((entered % run.world.width >= 50 && entered / run.world.width == 5) ||
                             entered == run.cell(45, 56) || (run.player.y > 26 && run.player.y < 36))) ||
            (run.firstBridge && entered == run.cell(14, 46)) ||
            careful && ((level == 6 && int(run.player.y) == 41 && run.player.x > 14 && run.player.x < 41) ||
                        (level == 7 && run.player.y >= 46 && run.player.y < 51 && run.player.x < 16));
        // Hold the high platform before crossing to the plate at (35,3).
        if (run.firstBridge && sampleFrame && keyboardRoute && entered==run.cell(33,9))
            run.horizonFrames=4;
        if (run.firstBridge && sampleFrame && entered==run.cell(54,4)) {
            supplyRadius=0;
            run.horizonFrames=7;
            run.go(52,4,true);
            if(!run.game.health)continue;
            const int defend=smutaPadRoute?5:320;
            for(int j=0;j<defend && run.game.health && run.aimAtEnemy()>=0;++j){
                run.ensureAmmo();
                run.tick(52.5f,4.5f);
            }
            if(!run.game.health)continue;
        }
        if (run.firstBridge && smutaPadRoute && entered==run.cell(10,41) && run.game.keys==3) {
            for(int j=0;j<15 && run.game.health;j++) {
                run.ensureAmmo();
                run.tick(10.5f,40.5f);
            }
            if(!run.game.health)continue;
        }
        if (smutaPadRoute && run.firstBridge && entered==run.cell(27,41)) {
            for(int j=0;j<40 && run.game.health;j++) {
                run.ensureAmmo();
                run.crossing=true;
                run.tick(31.5f,41.5f);
                run.crossing=false;
            }
            if(!run.game.health)continue;
        }
        // Save supplies for the guards beyond the third key door.
        if (smutaPadRoute && run.firstBridge && entered==run.cell(52,4)) run.fire=false;
        if (smutaPadRoute && run.firstBridge && entered==run.cell(58,13)) run.fire=true;
        if (smutaPadRoute && run.firstBridge && entered==run.cell(52,12) && run.player.x>53) {
            run.horizonFrames=7;
            run.go(52,16,true);
            if(!run.game.health)continue;
            for(int j=0;j<4 && run.game.health;j++)run.frame({});
        }
        if(smutaPadRoute && run.firstBridge && entered==run.cell(45,16)){
            for(int j=0;j<12 && run.game.health;j++) {
                if(run.game.ammo[2] && run.game.weapon!=2) run.select(2);
                run.crossing=true;
                run.tick(46.5f,15.5f);
                run.crossing=false;
            }
            if(!run.game.health)continue;
            run.go(46,16,true);
            if(!run.game.health)continue;
            for(int j=0;j<4 && run.game.health;j++)run.frame({});
        }
        // Approach the broken bridge from the southeast before crossing.
        if (run.firstBridge && entered == run.cell(35, 41) && run.game.health) {
            for (int j = 0; j < 9 && run.game.health; j++) {
                run.ensureAmmo();
                run.crossing = true;
                run.tick(37.5f, 42.5f);
                run.crossing = false;
            }
        }
        // Engage the last group before turning toward the exit.
        if (run.crawl && difficulty == 2 && entered == run.cell(10, 10)) {
            for (int j = 0; j < 20 && run.game.health; j++)
                run.tick(run.player.x, run.player.y);
        }
        if (sampleFrame && keyboardRoute && run.passage && entered==run.cell(20,47) && run.game.keys==1) {
            run.defend(21.5f,47.5f, 20);
            if (!run.game.health) continue;
        }
        if (sampleFrame && keyboardRoute && run.finalLedge && entered==run.cell(31,29) && run.game.keys==1) {
            run.defend(31.5f,27.5f, 20);
            if (!run.game.health)continue;
        }
        if (sampleFrame && run.finalLedge && entered==run.cell(31,37) && run.game.keys==1)
            supplyRadius=3;
        if (sampleFrame && keyboardRoute && run.finalLedge && entered==run.cell(25,34) && run.game.keys==5)
            supplyRadius=9;
        if(sampleFrame && keyboardRoute && run.finalLedge && entered==run.cell(30,36) && run.game.keys==7)
            supplyRadius=0;
        if(smutaPadRoute && run.passage && entered==run.cell(3,35) && !run.game.keys){
            run.go(8,36,true);
            if(run.game.health)run.go(6,36,true);
            if(!run.game.health)continue;
            run.horizonFrames=9;
        }
        if(smutaPadRoute && run.passage && entered==run.cell(31,17) && run.game.keys==3)
            supplyRadius=5;
        // Cross the plate before returning along the east side of the hall.
        if(smutaPadRoute && run.passage && entered==run.cell(54,9) && run.game.keys==7){
            supplyRadius=0;
            run.go(54,9,true);
            if(!run.game.health)continue;
            for(int t=0;t<4 && run.game.health;t++)run.frame({});
            if(!run.game.health)continue;
            run.go(55,10,true);
            if(run.game.health)run.go(55,15,true);
            if(run.game.health)run.go(54,17,true);
            resumeAt = run.cell(53, 18);
            continue;
        }
        if(smutaPadRoute && level==9 && entered==run.cell(35,23) && run.game.keys==7)
            supplyRadius=0;
        if(smutaPadRoute && level==9 && entered==run.cell(34,18) && run.game.keys==7){
            run.defend(35.5f,18.5f, 55);
            if(!run.game.health)continue;
        }
        if(smutaPadRoute && run.finalLedge && entered==run.cell(30,33) && !run.game.keys) {
            for(int t=0;t<140 && run.game.health;t++){
                if(run.game.weapon!=2 && run.game.ammo[2])run.select(2);
                run.ensureAmmo();
                run.tick(30.5f,33.5f,run.game.enemyAtCell(run.cell(30,30)));
            }
            if(!run.game.health)continue;
        }
        if(smutaPadRoute && run.finalLedge && entered==run.cell(31,42) && run.game.keys==1) {
            for(int t=0;t<30 && run.game.health;t++){
                if(run.game.weapon!=2 && run.game.ammo[2])run.select(2);
                run.ensureAmmo();
                run.tick(30.5f,41.5f,run.game.enemyAtCell(run.cell(30,43)));
            }
            if(!run.game.health)continue;
        }
        if(smutaPadRoute && run.finalLedge && entered==run.cell(25,34) && run.game.keys==5)
            supplyRadius=2;
        if(smutaPadRoute && run.finalLedge && entered==run.cell(24,36) && run.game.keys==7)
            supplyRadius=9;
        if(smutaPadRoute && run.finalLedge && entered==run.cell(25,36) && run.game.keys==7) {
            supplyRadius=0;
            run.go(28,41,true);
            if(run.game.health)run.go(32,32,true);
            if (run.game.health) run.go(35,34,true);
            const int n = run.game.enemyAtCell(run.cell(36,36));
            // Strafe across the east hall while aiming at the sentry in the doorway.
            constexpr int slot = 3, strafeFrames = 17;
            run.horizonFrames = 5;
            for (int t = 0; t < 340 && run.game.health && n >= 0 && run.game.enemyHealth[n]; ++t) {
                if (run.game.ammo[slot] && run.game.weapon != slot) run.select(slot);
                run.ensureAmmo();
                const float offset = (t / strafeFrames) % 2 ? 1.8f : -1.8f;
                run.tick(33.5f, 36.5f + offset, n);
            }
            resumeAt = run.cell(36,36);
            continue;
        }
        if(smutaPadRoute && run.finalLedge && entered==run.cell(53,44) && run.game.keys==7)
            run.defend(55.5f, 44.5f, 10);
        // Follow each arm of the three cross-shaped bridges. A diagonal
        // shortcut to the next waypoint can drop the player into the pit.
        if (run.passage) {
            for (int center : {7, 19, 31}) {
                if (entered != run.cell(center, 34) && entered != run.cell(center + 2, 31))
                    continue;
                // Let the enemies approach before crossing the last bridge.
                if (center == 31 && difficulty == 1)
                    for (int j = 0; j < 40 && run.game.health; ++j)
                        run.tick(run.player.x,run.player.y);
                for (int j = 0; j < 90 && run.game.health &&
                     std::hypot(run.player.x - center - .5f, run.player.y - 31.5f) > .1f; ++j) {
                    run.crossing = true;
                    run.tick(center + .5f, 31.5f);
                    run.crossing = false;
                }
            }
        }
        // Collect the restorative below the last bridge before taking the
        // portal. Fight from cover after clearing the return pad.
        if (run.passage && entered == run.cell(26, 36) && run.game.health)
            run.go(29, 33);
        if (run.passage && entered == run.cell(47, 6) && run.game.keys == 7) {
            for (int j = 0; j < (smutaPadRoute ? 20 : difficulty == 1 ? 60 : 17) && run.game.health; ++j)
                run.tick(run.player.x, run.player.y);
        }
        if (sampleFrame && run.firstBridge && entered==run.cell(54,59) && run.game.health<50) {
            run.go(54,56,true);
            if(!run.game.health) continue;
            for(int j=0;j<4 && run.game.health;++j) run.frame({});
        }
        // Pick up the large restorative after crossing the broken bridge.
        if (smutaPadRoute && run.firstBridge && entered == run.cell(24, 42))
            run.horizonFrames = 7;
        if (run.firstBridge && entered == run.cell(24, 42) && run.game.health < 80) {
            if (sampleFrame) {
                const int pause=keyboardRoute?45:23;
                for (int j=0;j<pause && run.game.health;++j) {
                    run.ensureAmmo();
                    run.tick(25.5f,42.5f);
                }
                if (!run.game.health) continue;
            }
            run.go(28, 52);
            run.go(25, 42);
            supplyRadius = 9;
            run.horizonFrames = 5;
            run.dodgeLimit = 1.6f;
            for (int j = 0; j < 2 && run.game.health; ++j)
                run.tick(run.player.x, run.player.y);
        }
        if (run.crawl && sampleFrame && entered==run.cell(34,25) && !run.game.keys) {
            // Draw the guards out before collecting the nearby health pickup.
            run.lure=true;
            for(int j=0;j<650 && run.game.health>(smutaPadRoute?30:20);j++) {
                run.ensureAmmo();
                run.crossing=true;
                run.tick(34.5f,j<6?25.5f:28.5f);
                run.crossing=false;
            }
            run.lure=false;
            if(!run.game.health)continue;
            run.go(32,30,true);
            if(!run.game.health)continue;
            for(int j=0;j<4 && run.game.health;j++)run.frame({});
            for(int j=0;j<(smutaPadRoute ? 160 : 25) && run.game.health;j++) {
                run.ensureAmmo();
                run.tick(32.5f,28.5f);
            }
            if(!run.game.health)continue;
            run.go(34,27,true);
            if(!run.game.health)continue;
        }
        if (run.crawl) {
            if (entered == run.cell(35, 25) && !run.game.keys)
                for (int j = 0; j < 24 && run.game.health; ++j)
                    run.tick(run.player.x, run.player.y);
            if(smutaPadRoute && entered==run.cell(43,31) && !run.game.keys) {
                run.defend(42.5f,31.5f, 40);
                if(!run.game.health)continue;
            }
            if (sampleFrame && entered==run.cell(45,31) && run.game.keys==1) {
                run.horizonFrames=10;
                if(smutaPadRoute) {
                    supplyRadius=0;
                    for(int t=0;t<3 && run.game.health;t++){
                        run.ensureAmmo();
                        run.crossing=true;
                        run.tick(45.5f,31.5f);
                        run.crossing=false;
                    }
                    if(!run.game.health)continue;
                }
            }
            if(sampleFrame && keyboardRoute && entered==run.cell(16,53))
                run.horizonFrames=12;
            if (entered == run.cell(28, 39) && run.game.keys == 1) {
                if(!sampleFrame)run.horizonFrames=5;
                run.dodgeLimit=1.6f;
                supplyRadius=11;
            }
            if(smutaPadRoute && entered==run.cell(30,48) && run.game.keys==3)
                run.horizonFrames=10;
            if(sampleFrame && entered==run.cell(29,45) && run.game.keys==3) {
                run.horizonFrames=10;
                run.go(30,44,true);
                continue;
            }
            if(sampleFrame && entered==run.cell(24,42) && run.game.keys==3) {
                run.go(24,41,true);
                continue;
            }
            if(sampleFrame && entered==run.cell(23,42) && run.game.keys==3) {
                supplyRadius=0;
                run.go(22,41,true);
                continue;
            }
            if(smutaPadRoute && entered==run.cell(43,31) && run.game.keys==1) {
                run.horizonFrames=12;
            }
            // The western passage has four health pickups behind the guards.
            if(sampleFrame && entered==run.cell(14,33) && run.game.keys==3) {
                run.go(8,34,true);
                if(run.game.health)run.go(10,34,true);
                if(run.game.health)run.go(10,27,true);
                if(run.game.health)run.go(4,24,true);
                run.horizonFrames=10;
                if(run.game.health)run.go(7,26,true);
                run.defend(7.5f,keyboardRoute ? 26.5f : 24.5f, (keyboardRoute?130:120));
                if(run.game.health)run.go(12,27,true);
                resumeAt = run.cell(12, 26);
                continue;
            }
            if(sampleFrame && entered==run.cell(30,17) && run.game.keys==3) {
                run.defend(29.5f,17.5f, 165);
                if (!run.game.health)continue;
                run.clearBarrel(entered);
                if (!run.game.health)continue;
            }
            if(sampleFrame && entered==run.cell(27,19) && run.game.keys==3) {
                run.defend(25.5f,19.5f, 10);
                if (!run.game.health) continue;
            }
            if(smutaPadRoute && run.game.keys==7 && entered==run.cell(26,18)) {
                run.horizonFrames=5;
                run.go(24,20,true);
                if(run.game.health)run.go(20,20,true);
                if (run.game.health) run.go(20,13,true);
                resumeAt = run.cell(23,16);
                continue;
            }
            // Return to the side of the pillar, then approach the exit straight on.
            if (smutaPadRoute && entered == run.cell(22,15) && run.game.keys == 7) {
                resumeAt = run.cell(20,13);
                continue;
            }
            if(sampleFrame && entered==run.cell(25,16) && run.game.keys==7) {
                run.defend(26.5f,17.5f, 20);
                if(run.game.health) run.go(26,14,true);
                if(run.game.health) run.go(23,14,true);
                continue;
            }
            if (sampleFrame && entered == run.cell(24,16) && run.game.keys == 7) continue;
            if(sampleFrame && entered==run.cell(10,10) && run.game.keys==7) {
                run.go(13,10,true);
                if (!run.game.health)continue;
            }
            if(sampleFrame && entered==run.cell(9,11) && run.game.keys==7) {
                for (int t=0;t<20 && run.game.health;t++)run.frame({});
                if(!run.game.health) continue;
            }
            if(smutaPadRoute && entered==run.cell(18,50) && run.game.keys==3) {
                run.horizonFrames=7;
                supplyRadius=0;
            }
            if (entered == run.cell(39, 52) && run.game.keys == 3) {
                run.horizonFrames = 3;
                run.dodgeLimit = .75f;
                supplyRadius = difficulty == 1 ? 12 : 14;
                for (int j = 0; j < (difficulty == 1 ? 25 : 10) && run.game.health; ++j)
                    run.tick(run.player.x, run.player.y);
            }
        }
        if (run.passage && difficulty == 1 && entered == run.cell(45, 58)) {
            run.horizonFrames = 9;
            run.dodgeLimit = .75f;
            supplyRadius = 7;
        }
        if (frameMode && !rd && difficulty == 1 && level == 9 && entered == run.cell(31, 60) && run.game.keys == 7) {
            run.go(28, 61);
            run.go(31, 61);
        }
        // Let the group on the first bridge approach before crossing.
        if (run.passage && difficulty == 1 && !run.game.keys && entered == run.cell(7,26))
            for (int j = 0; j < 25 && run.game.health; ++j)
                run.tick(run.player.x,run.player.y);
        // Plate 86 opens the eastern supply room (door 66). Restock after
        // collecting the blue key and let each pickup reach its floor tick.
        if (sampleFrame && !rd && level==4 && !supplied && entered==run.cell(28,27) && (run.game.keys&2)) {
            for(auto [tx,ty]:{std::pair{20,21},std::pair{39,30},std::pair{41,37},std::pair{43,37},std::pair{28,27}}) {
                run.go(tx,ty,true);
                if(!run.game.health) break;
                for(int t=0;t<3 && run.game.health;++t) run.frame({});
            }
            if(!run.game.health) continue;
            supplied=true;
        }
        // The two gaps between the pillars cannot be climbed from below.
        const bool pillars=keyboardPillars && entered==run.cell(34,53);
        // Stock up west of the five guards before approaching the switch.
        if(sampleFrame && !rd && level==5 && !supplied && entered==run.cell(54,9)) {
            supplied=true;
            run.horizonFrames=smutaPadRoute?7:9;
            run.resupply=true;
            run.go(35,6,true);
            if(!run.game.health)continue;
            for(int t=0;t<3;++t) run.frame({});
            run.go(34,9,true);
            run.go(34,10,true);
            run.go(34,12,true);
            if(!run.game.health)continue;
            run.standOff=smutaPadRoute?3:6;
            for(int x : {39,44}) {
                if(!run.game.health) break;
                run.go(x,9,true);
                for(int t=0;t<500 && run.game.health && run.aimAtEnemy()>=0;++t)
                    run.tick(x+.5f,9.5f);
            }
            run.standOff=0;
            run.resupply=false;
            if(!run.game.health)continue;
        }
        if(sampleFrame && !rd && level==5 && supplied && entered==run.cell(55,14)) {
            if(smutaPadRoute) supplyRadius=4;
            else run.horizonFrames=5;
        }
        if(sampleFrame && !rd && level==5 && !smutaPadRoute && entered==run.cell(43,38)){
            run.horizonFrames=5;
            run.go(46,36,true);
            if(!run.game.health)continue;
        }
        // Cross the last room via the restorative and face the exit guard from the east.
        if(sampleFrame && !rd && level==5 && entered==run.cell(16,23)){
            run.go(14,24,true);
            if(!run.game.health)continue;
            const int settle=smutaPadRoute?20:8;
            for(int j=0;j<settle && run.game.health;++j)run.frame({});
            if(run.game.ammo[4])run.select(4);
            run.horizonFrames=5;
            run.resupply=true;
            run.go(25,20,true);
            if(!run.game.health)continue;
            for(int t=0;t<3;++t)run.frame({});
            run.resupply=false;
            supplyRadius=0;
            run.go(22,24,true);
            if(!run.game.health)continue;
            for(int t=0;t<4;++t)run.frame({});
            run.resupply=true;
            run.go(21,17,true);
            if(!run.game.health)continue;
            for(int j=0;j<int(run.game.actors.size());++j) {
                if(run.game.actors[j].kind!=9 || run.game.actors[j].symbol!=133)continue;
                for(int t=0;t<600 && run.game.health && run.game.enemyHealth[j] && run.game.active[j];++t){
                    run.ensureAmmo();
                    run.tick(21.5f,17.5f,j);
                }
            }
            run.resupply=false;
            if(!run.game.health)continue;
        }
        if (!nearGap && !pillars)
            gather();
        if (run.game.exitReached)
            break;
        run.clearBarrel(entered);
        for (int id = 5; id > 0; --id)
            if (run.game.owned[id] && run.game.ammo[id] > 0) {
                run.select(id);
                break;
            }
        // Circle the final carrier. Break off for supplies more often on the
        // stick route, where the camera cannot turn to the target in one tick.
        if (sampleFrame && rd && level == 11 && entered % run.world.width == 10 &&
            entered >= run.cell(10, 51) && entered <= run.cell(10, keyboardRoute ? 51 : 56)) {
            const float orbit = keyboardRoute ? -.2f : .095f;
            const int duration = keyboardRoute ? 3000 : 700;
            for (int n = 0; n < int(run.world.objects->items.size()); ++n) {
                const auto &spawn = run.world.objects->items[n];
                if (spawn.kind != 9 || run.world.objects->drops[spawn.drop].action != 10)
                    continue;
                for (int t = 0; t < duration && run.game.health && run.game.active[n] && run.game.enemyHealth[n]; ++t) {
                    run.ensureAmmo();
                    const auto &enemy = run.game.actors[n];
                    const float angle = std::atan2(run.player.y - enemy.y, run.player.x - enemy.x) + orbit;
                    const float dist = run.game.weapon == 1 ? 1.85f : 3.2f;
                    run.tick(enemy.x + dist * std::cos(angle), enemy.y + dist * std::sin(angle), n);
                }
            }
            if (!run.game.health) continue;
        }
        // Stay on the high corner while fighting the carrier. Walking
        // straight at its occupied cell drops the player into the pit.
        if (run.finalLedge && entered == run.cell(42, 5)) {
            for (std::size_t n = 0; n < run.world.objects->items.size(); ++n) {
                const auto &spawn = run.world.objects->items[n];
                if (spawn.kind != 9 || int(spawn.x) != 42 || int(spawn.y) != 5)
                    continue;
                for (int j = 0; j < 4300 && run.game.health && run.game.active[n] && run.game.enemyHealth[n];
                     ++j) {
                    run.ensureAmmo();
                    run.tick(41.5f, 4.5f, int(n));
                }
            }
        }
        const bool landing = frameMode && !rd && level == 4 && entered == run.cell(40,14);
        if (landing) {
            // Clear the landing before crossing the water in one run.
            const int wait=smutaPadRoute?65:(!sampleFrame && difficulty==3?0:120);
            for(int t=0;t<wait && run.game.health;++t) {
                run.crossing=true;
                run.tick(run.player.x,run.player.y);
                run.crossing=false;
            }
        }
        float x = entered % run.world.width + .5f, y = entered / run.world.width + .5f;
        for (int step = 0; step < 100; ++step) {
            if (!run.game.health || run.world.floors.teleporting() || run.game.exitReached)
                break;
            if (std::hypot(x - run.player.x, y - run.player.y) < .10f)
                break;
            if (run.holdPosition() && step == 75 && run.game.owned[1] && run.game.ammo[1])
                run.select(1);
            run.straight=(smutaPadRoute && run.crawl && run.game.keys==3 && (entered==run.cell(11,47) || entered==run.cell(11,50) || entered==run.cell(13,50))) || pillars || (landing && run.player.x < 39);
            run.crossing = run.straight || nearGap || (run.passage && step >= 75);
            run.tick(x, y);
            run.straight=false;
            run.crossing = false;
        }
        if (!run.game.health)
            continue;
        // Crossing the boundary can precede the next floor sample by one tick.
        if (frameMode && entered != destination && run.cell(run.player.x,run.player.y) == entered) {
            for (int tick=0; tick<3 && run.game.health && !run.world.floors.teleporting(); ++tick)
                run.frame({});
        }
        if (run.world.floors.teleporting()) {
            ++portals;
            for (int tick = 0; tick < 200 && run.world.floors.teleporting(); ++tick) {
                run.acceleration = 0;
                if (frameMode) {
                    if (!run.game.health)
                        break;
                    run.frame({});
                } else {
                    updateFloor(run.world, run.player, dt);
                    run.game.updateDoors(run.world, run.player, dt);
                    run.game.update(run.world, run.player, {}, dt);
                }
                ++run.ticks;
            }
        }
        if (frameMode && !run.game.health)
            continue;
        if (run.game.exitReached)
            break;
        if (run.cell(run.player.x, run.player.y) != destination) {
            run.go(destination % run.world.width, destination / run.world.width, true);
            if (!run.game.health)
                continue;
        }
        for (std::size_t n = 0; n < run.world.objects->items.size(); ++n) {
            const auto &spawn = run.world.objects->items[n];
            const auto &drop = run.world.objects->drops[spawn.drop];
            if (spawn.kind != 9 || run.cell(spawn.x, spawn.y) != entered || drop.action != 10 ||
                (run.game.keys & drop.value) || !run.game.active[n])
                continue;
            for (int step = 0; step < 5000 && run.game.active[n] && run.game.health; ++step) {
                const auto &enemy = run.game.actors[n];
                if (!rd && spawn.health >= 500 && run.game.enemyHealth[n] > 0) {
                    if (run.game.ammo[run.game.weapon] <= 0 || !run.game.weapon)
                        for (int id = 5; id > 0; --id)
                            if (run.game.owned[id] && run.game.ammo[id] > 0) {
                                run.select(id);
                                break;
                            }
                    // Leave the right stick enough time to follow the carrier.
                    const float orbit=smutaPadRoute && level==4 ? .09f : .55f;
                    const float angle = std::atan2(run.player.y - enemy.y, run.player.x - enemy.x) + orbit;
                    const float radius = run.game.weapon == 1 ? 1.65f : 3.5f;
                    float tx = enemy.x + radius * std::cos(angle), ty = enemy.y + radius * std::sin(angle);
                    // Fight the yellow-key carrier from the same narrow ledge.
                    if (level == 10 && int(spawn.y) == 5 && int(spawn.x) == 42) {
                        tx = enemy.x < 44 ? 46.5f : 41.5f;
                        ty = 5.5f;
                    }
                    run.tick(tx, ty, int(n));
                    continue;
                }
                if (run.game.enemyHealth[n] && run.aimAtEnemy(int(n)) != int(n)) {
                    const auto approach = run.pathTo(run.cell(enemy.x, enemy.y));
                    if (!approach.empty()) {
                        run.tick(approach.front() % run.world.width + .5f,
                                 approach.front() / run.world.width + .5f, int(n));
                        continue;
                    }
                    run.tick(enemy.x, enemy.y, int(n));
                } else
                    run.tick(run.player.x, run.player.y, int(n));
            }
        }
        for (std::size_t n = run.world.objects->items.size(); n < run.game.actors.size() && run.game.health;
             ++n) {
            const auto item = run.game.actors[n];
            if (run.game.active[n] && item.action == 10 && !(item.value & run.game.keys)) {
                // A key dropped before a respawn may be behind a portal on the route.
                const int keyCell = run.cell(item.x, item.y);
                try {
                    run.pathTo(keyCell, true);
                    run.pathTo(destination, true, keyCell);
                } catch (const std::runtime_error &) {
                    continue;
                }
                run.go(int(item.x), int(item.y), true);
                if (!run.game.health)
                    break;
                run.go(destination % run.world.width, destination / run.world.width, true);
            }
        }
    }
    // The water exit requires the whole head probe to settle inside one tile.
    if(sampleFrame && run.firstBridge && run.game.health)
        for(int i=0;i<60 && !run.game.exitReached && run.game.health;++i) {
            run.straight=run.crossing=true;
            if(std::hypot(run.player.x-39.5f,run.player.y-12.5f)<.15f)
                run.frame({});
            else run.tick(39.5f,12.5f);
            run.straight=run.crossing=false;
        }
    for (int step = 0; step < 40 && !run.game.exitReached; ++step)
        run.tick(run.player.x, run.player.y);
    if (sampleFrame && !rd && level >= 7 && (run.game.keys != 7 || resumeAt >= 0))
        throw std::runtime_error("Incomplete Smuta route or missing keys");
    if (sampleFrame && rd && level==5 && portals!=2)
        throw std::runtime_error("Missing RD level 5 portal crossing");
    if (sampleFrame && rd && level == 11) {
        bool defeated = false;
        for (std::size_t n = 0; n < run.world.objects->items.size(); ++n) {
            const auto &spawn = run.world.objects->items[n];
            if (spawn.kind == 9 && run.world.objects->drops[spawn.drop].action == 10 &&
                run.game.enemyHealth[n] <= 0)
                defeated = true;
        }
        if (!defeated || !(run.game.keys & 2) || portals - portalsAtRestart != 1)
            throw std::runtime_error("RD final defeated=" + std::to_string(defeated) +
                                     " keys=" + std::to_string(run.game.keys) +
                                     " portals this life=" + std::to_string(portals - portalsAtRestart));
    }
    if (!run.game.exitReached || run.game.health <= 0)
        throw std::runtime_error("Route did not reach a live exit");
    std::cout << (rd ? "RD" : "Smuta") << " level " << level << " exit, " << run.ticks << " ticks, lives "
              << run.game.lives << ", HP " << run.game.health << ", portals " << portals << '\n';
    return run.game;
}
} // namespace
int main(int argc, char **argv) {
    if (argc > 3 && std::string(argv[argc - 1]) == "--trace-damage") {
        traceDamage = true;
        --argc;
    }
    if (argc > 3 && std::string(argv[argc - 1]) == "--frame") {
        frameMode = true;
        --argc;
        std::cout << "Using Gameplay::playFrame at 41 ms per input frame\n";
    }
    if (argc != 3 && (argc < 6 || argc > 7))
        return 2;
    try {
        if (argc >= 6) {
            bool rd = std::string(argv[3]) == "rd";
            const char *dir = argv[rd ? 2 : 1];
            if (!rd && std::string(argv[3]) != "smuta")
                throw std::runtime_error("Unknown game");
            const int last = std::stoi(argv[5]);
            if (last < 1 || last > (rd ? 11 : 10))
                throw std::runtime_error("Invalid last level");
            const int difficulty = argc >= 7 ? std::stoi(argv[6]) : 1;
            if (difficulty < 1 || difficulty > (rd ? 1 : 3))
                throw std::runtime_error("Invalid difficulty");
            auto inventory = firstLevel(dir, rd, difficulty);
            for (int level = 2; level <= last; ++level) {
                auto path =
                    std::filesystem::path(argv[4]) /
                    (std::string(argv[3]) + "-" + std::to_string(level) + "-" + std::to_string(difficulty) +
                     (difficulty == 2 && level == 10 ? "-repair.txt" : ".txt"));
                if (traceDamage) std::cerr << "Level " << level << '\n';
                inventory = followRoute(dir, rd, level, difficulty, path, inventory);
            }
            return 0;
        }
        firstLevel(argv[2], true);
        firstLevel(argv[1], false);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << "\n";
        return 1;
    }
}
