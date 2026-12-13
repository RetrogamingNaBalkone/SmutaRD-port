#include "ticks.hpp"
#include "contact.hpp"
#include "gameplay.hpp"
#include "angles.hpp"
#include "visibility.hpp"
#include "input.hpp"
#include "render.hpp"
#include "scene.hpp"
#include <algorithm>
#include <cmath>

namespace smutard {
namespace {
int frameTicks(int ms) { return 1 + ms * 24 / 1000; }
int bearing(int dx, int dy) {
    // The originals divide integer coordinate differences before looking up an acute angle.
    static constexpr int degrees[101] = {
        0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 9, 9,
        10, 10, 11, 11, 12, 13, 13, 14, 14, 15, 15, 16, 16, 17, 17, 18, 18,
        19, 19, 20, 20, 21, 21, 22, 22, 23, 23, 24, 24, 25, 25, 26, 26, 27,
        27, 27, 28, 28, 29, 29, 30, 30, 30, 31, 31, 32, 32, 33, 33, 33, 34,
        34, 35, 35, 35, 36, 36, 36, 37, 37, 37, 38, 38, 39, 39, 39, 40, 40,
        40, 40, 41, 41, 41, 42, 42, 42, 43, 43, 43, 44, 44, 44, 44, 45,
    };
    if (!dx && !dy) return 0;
    const int ax = std::abs(dx), ay = std::abs(dy);
    int angle = ax < ay ? degrees[100 * ax / ay] : 90 - degrees[100 * ay / ax];
    if (dy < 0) angle = 180 - angle;
    if (dx < 0) angle = -angle;
    return angle;
}

// The projectile callback multiplies the horizontal direction by cos(pitch)
// before applying its negative distance. Both signed shifts round down.
struct FlightVector {
    int x = 0, y = 0, z = 0;
    explicit FlightVector(const Shot &shot) {
        if (shot.dx == 0 && shot.dy == 0 && shot.dz == 0) return;
        constexpr double degree = 3.14159265359 / 180.;
        const int heading = (int(std::lround(std::atan2(shot.dy,shot.dx)/degree)) + 270) % 360;
        const int pitch = (int(std::lround(std::atan2(shot.dz,std::hypot(shot.dx,shot.dy))/degree)) + 360) % 360;
        const int horizontal = int(std::cos(pitch*degree)*32768);
        x = int(std::floor(int(std::sin(heading*degree)*32768)*horizontal/32768.));
        y = int(std::floor(int(std::cos(heading*degree)*32768)*horizontal/32768.));
        z = int(std::sin(pitch*degree)*32768);
    }
    void advance(float &px, float &py, float &pz, int distance, float side) const {
        px += float(std::floor(-distance*x/32768.))/side;
        py -= float(std::floor(-distance*y/32768.))/side;
        pz -= float(std::floor(-distance*z/32768.))/side;
    }
};

int spriteAngle(float x, float y, const View &view, int heading, int side) {
    const int dx = int(std::lround(x * side) - std::lround(view.x * side));
    const int dy = int(std::lround(y * side) - std::lround(view.y * side));
    if (!dx && !dy) return 0;
    return (bearing(dx,dy) + heading + 720) % 360;
}
// The three support samples and the five headroom samples have different footprints.
int supportedEnemyHeight(const World &world, int x, int y, int height) {
    const int side = world.objects->cellSide;
    auto cellAt = [&](int px, int py) -> const Cell & {
        return world.cells[std::clamp(py/side,0,world.height-1)*world.width + std::clamp(px/side,0,world.width-1)];
    };
    const float floor = supportHeight(x,y,100,[&](int px, int py) {
        return cellAt(px,py).floor;
    });
    const auto &center = cellAt(x,y);
    float gap = center.ceiling-center.floor;
    bool immersed = center.terrainType == 12;
    for (int dx : {-1,1}) {
        for (int dy : {-1,1}) {
            const auto &corner = cellAt(x+dx*160,y+dy*160);
            gap = std::min(gap,corner.ceiling-corner.floor);
            immersed &= corner.terrainType == 12;
        }
    }
    const int effective = immersed || std::lround(gap*side) < height+110 ? height/4 : height;
    return int(std::lround(floor*side)) + effective;
}

int visibleFrame(const ObjectSet &objects, const LevelObject &obj, int clipId, const View &view,
                 int phase, int storedAngle = -1) {
    const auto &clip = objects.clips[clipId];
    int direction = 0;
    if (clip.angleStep > 0) {
        const int angle = storedAngle >= 0 ? storedAngle :
                          spriteAngle(obj.x,obj.y,view,obj.yawDegrees,objects.cellSide);
        direction = ((angle + clip.angleStep / 2) % 360) / clip.angleStep;
    }
    const int first = clip.firstFrame + std::min(direction * clip.framesPerDirection, clip.count - 1);
    const int count = std::min(clip.framesPerDirection, clip.count - (first - clip.firstFrame));
    return first + std::clamp(phase, 0, count - 1);
}
} // namespace

Gameplay::Gameplay(const World &world)
    : active(world.objects->items.size(), true), spriteFrame(active.size(), -1) {
    raisingDead_ = world.objects->raisingDead;
    actors = world.objects->items;
    enemyState_.resize(actors.size());
    // Map objects are constructed at level load, including the definitions
    // used for later drops. Equal FL clips therefore start in sync.
    const auto &set = *world.objects;
    objectClocks_.resize(set.clips.size());
    auto registerClip = [&](const LevelObject &item) {
        if (item.kind == 9 || item.clip < 0) return;
        const auto &clip = set.clips[item.clip];
        auto &clock = objectClocks_[item.clip];
        if (!clip.angleStep && clip.framesPerDirection > 1 && !clock.remaining) {
            clock.remaining = frameTicks(set.durationMs[clip.firstFrame]);
            timedClips_.push_back(item.clip);
        }
    };
    for (const auto &item : set.items) registerClip(item);
    for (const auto &item : set.drops) registerClip(item);
    if (!world.objects->raisingDead) {
        capacity[1] = 500;
        capacity[3] = 30;
        capacity[5] = 50;
    }
    targetAt_.assign(world.cells.size(), -1);
    for (auto [cell, index] : world.objects->initialEnemyAliases) targetAt_[cell] = index;
    itemAt_.assign(world.cells.size(), -1);
    enemyHealth.resize(active.size());
    for (std::size_t i = 0; i < active.size(); ++i) {
        const auto &item = world.objects->items[i];
        active[i] = !item.hidden;
        spriteFrame[i] = active[i] ? world.objects->clips[item.clip].firstFrame : -1;
        resetEnemy(i,item);
        if (item.kind == 9) enemyState_[i].drawnFrame = world.objects->clips[item.clip].firstFrame;
        if (item.kind != 9 && active[i])
            itemAt_[int(item.y) * world.width + int(item.x)] = int(i);
        if (item.kind == 9 && active[i])
            targetAt_[int(item.y) * world.width + int(item.x)] = int(i);
    }
}

void Gameplay::resetEnemy(std::size_t index, const LevelObject &item) {
    auto &state = enemyState_[index];
    state = {};
    state.patrolling = item.patrolTicks < 0;
    state.patrolHeading = item.yawDegrees;
    state.patrolCounter = std::abs(item.patrolTicks);
    state.reloadTicks = 24 * item.reload;
    enemyHealth[index] = item.health;
}

void Gameplay::carryInventory(const Gameplay &previous) {
    // The 0x8c transfer record omits the life counter in both games.
    lives = levelLives;
    restoreLevelHealth(previous.health);
    maxHealth = previous.maxHealth;
    capacity = previous.capacity;
    ammo = previous.ammo;
    owned = previous.owned;
    selectWeapon(previous.weapon);
}

void Gameplay::updateDoors(World &world, const View &view, float seconds) const {
    std::array<bool,256> occupied{};
    for (const auto &door : world.doors.panels) {
        const int actor = targetAt_[door.y * world.width + door.x];
        // The moving symbol remains in the doorway until the death callback.
        if (actor >= 0 && active[actor])
            occupied[door.symbol] = true;
    }
    world.doors.update(seconds,view.x,view.y,occupied);
}

void Gameplay::resizeDeathView(View &view, int renderHeight) {
    if (deathRenderHeight_ && deathRenderHeight_ != renderHeight) {
        const int scaled = int(std::lround(double(view.horizon) * renderHeight / deathRenderHeight_));
        view.setHorizon(std::clamp(scaled, -renderHeight / 3, renderHeight / 3), renderHeight, view.pitchHalfDegrees);
    }
    deathRenderHeight_ = renderHeight;
}

void Gameplay::updateDeath(World &world, View &view, bool usePressed, float seconds, int renderHeight) {
    if (health || lives <= 0) return;
    if (!deathHeight_) {
        deathFloor_ = world.cells.at(int(view.y) * world.width + int(view.x)).floor;
        // In water the committed Z can be a quarter of the logical eye.
        // The fall lowers the latter, then the next mover applies immersion.
        const bool water = world.cells[int(view.y) * world.width + int(view.x)].terrainType == 12;
        deathHeight_ = water && !portalFall_ ? standingEye(world,view)
                       : std::max(1, int(std::lround((view.z - deathFloor_) * world.cellSide)));
        deathMinHeight_ = std::max(1, deathHeight_ / 4);
        // Same voice as a direct hit. The mixer rejects a duplicate while
        // it is playing, but a lethal pickup or zero-HP entry has no hit.
        deathVoiceStopped_ = false;
        if (!world.playerHurtSound.empty()) soundEvents.push_back({world.playerHurtSound});
        // The PE runs hand timers and draws the current slot throughout
        // the fall. Only starting a new attack requires a living player.
        notice = "Press Use to continue";
        noticeMs_ = 0;
    }
    resizeDeathView(view,renderHeight);
    int ticks = advanceTicks(deathClock_, seconds * 1000.);
    while (ticks-- > 0) {
        // Both games stop the voice on undershoot, not on equality.
        if (deathHeight_ - 16 < deathMinHeight_ && !deathVoiceStopped_) {
            if (!world.playerHurtSound.empty())
                soundEvents.push_back({world.playerHurtSound, {}, SoundEvent::Stop});
            deathVoiceStopped_ = true;
        }
        deathHeight_ = std::max(deathMinHeight_, deathHeight_ - 16);
        // Both games move the horizon by 45 scanlines even after the eye reaches its minimum.
        view.setHorizon(std::min(view.horizon + 45, renderHeight / 3), renderHeight,
                        view.pitchHalfDegrees + 225 / std::max(1,renderHeight / 40));
    }
    view.z = deathFloor_ + deathHeight_ / world.cellSide;
    if (!usePressed && !deathConfirmed_) return;
    --lives;
    if (!lives) return;
    // The PE clears the previous cell, then writes the player symbol at
    // spawn (0x420467 / 0x420512, RD 0x4120be / 0x412169). The player
    // is implicit in targetAt_. Other references and AI timers survive.
    const int origin = int(view.y)*world.width + int(view.x);
    const int spawn = int(world.spawnY)*world.width + int(world.spawnX);
    targetAt_[origin] = targetAt_[spawn] = -1;
    displacedPlayerCell_ = -1;
    cellPoses.erase(std::remove_if(cellPoses.begin(),cellPoses.end(),[&](const CellPose &pose) {
        return (pose.cell == origin || pose.cell == spawn) && actors[pose.actor].kind == 9;
    }),cellPoses.end());
    // The respawn copies only the position record. A portal already
    // lowering the player keeps its destination and resumes from spawn.
    const int normalEye = int(std::lround(world.eyeHeight * world.cellSide));
    const int spawnBias = portalFall_ ? world.floors.entryEye - normalEye : 0;
    if (!portalFall_) {
        world.floors.target = -1;
        world.floors.rising = false;
        world.floors.previous = -1;
    }
    portalFall_ = false;
    world.floors.activatedPortal = -1;
    world.floors.heightOffset = 0;
    view = spawnView(world);
    view.stepBias = spawnBias;
    hitThisFrame_ = false;
    damageMs_ = 0;
    health = maxHealth;
    deathConfirmed_ = false;
    deathHeight_ = deathRenderHeight_ = 0;
    deathClock_ = 0;
    notice.clear();
    noticeMs_ = 0;
}

void Gameplay::registerHand(int slot) {
    if (handRegistered_[slot]) return;
    enemyQueue_.add(slot,EnemyQueue::Hand);
    handRegistered_[slot] = true;
}

void Gameplay::requestChange(int next) {
    registeredTarget_ = 0;
    // RD ignores a second hide while lowering. Smuta restarts the
    // lowering and appends another callback on the same player node.
    if (!pendingWeapon_ || !raisingDead_ || !handRegistered_[weapon])
        enemyQueue_.add(0,EnemyQueue::Change);
    pendingWeapon_ = next;
    firing_ = handRising_ = false;
}

bool Gameplay::selectWeapon(int id) {
    if (id <= 0 || id >= int(owned.size()) || !owned[id] || !hasCharge(id) || id == weapon)
        return false;
    if (pendingWeapon_ == id || registeredTarget_ == id) return false;
    registeredTarget_ = 0;
    // Smuta can select immediately in the gap between the old hand's
    // removal and the player's next change callback (state zero).
    const bool canLower = !firing_ && !handRising_ && (!pendingWeapon_ || handRegistered_[weapon]);
    if (weapon && (raisingDead_ || canLower)) {
        if (!pendingWeapon_ || (!raisingDead_ && hudShift < 3)) hudShift = 0;
        requestChange(id);
        return true;
    }
    // Smuta can leave the old callback running behind the new hand.
    if (weapon && handRegistered_[weapon])
        detached_[weapon] = {weaponFrame_, handDelay_, firing_, hudShift, hudOffsets, handRising_};
    const bool resume = handRegistered_[id];
    registerHand(id);
    pendingWeapon_ = 0;
    weapon = id;
    handRising_ = !resume || detached_[id].rising;
    hudShift = resume ? detached_[id].shift : 2;
    hudOffsets = resume && detached_[id].offsets;
    handDelay_ = detached_[id].delay;
    firing_ = detached_[id].active;
    weaponFrame_ = detached_[id].frame;
    detached_[id] = {};
    return true;
}

bool Gameplay::movingLayerAllows(int cell, int height, bool sight) const {
    const int n = targetAt_[cell];
    if (n < 0) return true;
    const auto &item = actors[n];
    if (sight && (item.sightFlags & 8)) return true;
    return (item.sightFlags & 16) && item.sightHeight < height && height <= item.sightHeight + 20000;
}

bool Gameplay::stationaryLayerAllows(const World &world, int cell, int height, bool sight) const {
    // Both the sight ray and the mover read the current stationary symbol.
    // A removed item leaves symbol 32, even when it replaced a door.
    const auto &tile = world.cells[cell];
    int flags = tile.sightFlags, base = tile.sightHeight;
    const int n = itemAt_[cell];
    if (n >= 0 && !active[n]) {
        flags = 16;
        base = 0;
    } else if (n >= 0 && std::size_t(n) >= world.objects->items.size()) {
        flags = actors[n].sightFlags;
        base = actors[n].sightHeight;
    } else if (tile.sightDoor >= 0) {
        const auto &door = world.doors.states[tile.sightDoor];
        if (!sight) return door.admitsHeight(height,base);
        flags &= ~16;
        if (door.transparent()) flags |= 8;
    }
    return (sight && (flags & 8)) || ((flags & 16) && base < height && height <= base + 20000);
}

void Gameplay::finishDeath(World &world, const View &view, std::size_t i) {
    const auto &set = *world.objects;
    const auto &obj = actors[i];
    if (obj.deathClip >= 0 && enemyState_[i].deathCursor != set.clips[obj.deathClip].framesPerDirection-1)
        return;
    // The symbol can survive in an earlier cell. The native object
    // remains addressable, with its height and pass-through bit intact.
    actors[i].sightFlags |= 16;
    enemyState_[i].deathCursor = -1;
    active[i] = false;
    spriteFrame[i] = -1;
    const int cell = int(obj.y) * world.width + int(obj.x);
    // The death callback clears the current position even if a plate
    // restored this actor on top of a different symbol.
    targetAt_[cell] = -1;
    // 0x42379d / 0x4156e9 clear the entire slot, even if the player
    // arrived after the lethal contact and before the last death frame.
    if (cell == int(view.y)*world.width + int(view.x)) displacedPlayerCell_ = cell;
    if (obj.moveStep > 0) ++kills;
    if (set.drops[obj.drop].clip < 0) return;
    const auto &drop = set.drops[obj.drop];
    bool occupied = false;
    for (std::size_t index = 0; index < actors.size(); ++index) {
        const auto &other = actors[index];
        if (!active[index] || other.kind == 9 || int(other.x) != int(obj.x) || int(other.y) != int(obj.y))
            continue;
        occupied = true;
        // A key writes the item layer unconditionally, replacing its prior symbol.
        if (drop.action == 10) {
            active[index] = false;
            spriteFrame[index] = -1;
        }
    }
    // An open panel still occupies the stationary layer. Only a key can
    // overwrite it, even when the passage is currently clear.
    if (drop.action == 10) world.doors.replaceWithKey(cell);
    else if (std::any_of(world.doors.panels.begin(),world.doors.panels.end(),[&](const Door &door) {
        return door.y * world.width + door.x == cell;
    })) return;
    if (drop.action == 10 || (obj.moveStep > 0 && !occupied && world.cells[cell].terrainType != 12 &&
        world.cells[cell].wallTexture < 0)) {
        itemAt_[cell] = int(actors.size());
        auto placed = drop;
        placed.x = std::floor(obj.x) + .5f;
        placed.y = std::floor(obj.y) + .5f;
        placed.baseZ = world.cells[cell].itemBaseZ(world.cellSide);
        actors.push_back(std::move(placed));
        active.push_back(true);
        spriteFrame.push_back(set.clips[drop.clip].firstFrame);
        enemyState_.emplace_back();
        enemyHealth.push_back(0);
    }
}

void Gameplay::spendAmmo() {
    // The animation identifies the effect, but the event debits the current slot.
    if (!weapon || ammo[weapon] <= 0 || --ammo[weapon] > 0) return;
    for (int id = 9; id > 0; --id) {
        if (owned[id] && hasCharge(id)) {
            selectWeapon(id);
            return;
        }
    }
    requestChange(-1);
    hudShift = 0;
}

bool Gameplay::pickUpSupply(const ObjectSet &set, const LevelObject &item) {
    const int id = item.action % 10;
    if (set.weaponClips[id] < 0) return false;
    const bool newSlot = !owned[id];
    if (item.kind == 10) {
        // Registration precedes the reserve check. During lowering it can
        // redirect the existing callback, even after the last round.
        if (pendingWeapon_) {
            pendingWeapon_ = id;
            if (newSlot && !raisingDead_) hudShift = 0;
        } else if (!newSlot || firing_ || handRising_) {
            registeredTarget_ = id;
        }
    }
    if (item.action < 60) {
        // The player removes type 10 before checking the reserve. For type 3
        // RD can reject the capacity action itself, while Smuta only rejects
        // the nested ammo addition (VA 0x4124f8 / 0x420890).
        if (raisingDead_ && capacity[id] > 0 && ammo[id] == capacity[id]) return item.kind == 10;
        capacity[id] = std::max(0, raisingDead_ ? set.weaponCapacity[id] : item.value);
    }
    if (ammo[id] == capacity[id] && item.value > 0)
        return item.kind == 10 || item.action < 60;
    ammo[id] = std::clamp(ammo[id] + item.value, 0, capacity[id]);
    if (ammo[id] > 0) {
        owned[id] = true;
        // A type 10 object registers directly. A type 3 supply goes through
        // the inventory action, even when it also sets a slot's capacity.
        const bool equip = item.kind == 10 ? newSlot && !firing_ && !handRising_
                                          : newSlot || raisingDead_ || !weapon || pendingWeapon_ < 0;
        if (equip) {
            if (id == weapon && pendingWeapon_ < 0) pendingWeapon_ = id;
            else selectWeapon(id);
        }
    }
    return true;
}

void Gameplay::startAction(const ObjectSet &set, bool fire) {
    if (!fire || !health || !weapon || firing_ || !hasCharge(weapon) || set.weaponClips[weapon] < 0) return;
    if (pendingWeapon_) {
        // Smuta's lowering state (5) still accepts fire (bit 4, VA 0x421c94).
        if (raisingDead_ || !handRegistered_[weapon]) return;
        registeredTarget_ = pendingWeapon_;
        pendingWeapon_ = 0;
    } else if (handRising_) return;
    firing_ = true;
    weaponFrame_ = 0;
    if (!set.weaponSounds[weapon].empty()) soundEvents.push_back({set.weaponSounds[weapon]});
}

int Gameplay::advanceHand(const World &world, const View &view, int id) {
    const auto &set = *world.objects;
    auto advance = [&](int slot, int &frame, int &delay, bool &active) {
        const auto &clip = set.clips[set.weaponClips[slot]];
        if (active) {
            ++frame;
            if (frame == std::min(set.fireFrame[slot], clip.count)) {
                shoot(world, view, slot);
                const bool current = weapon == slot;
                // A detached animation may still debit the newly selected hand.
                if (!rules.freePoleaxe(slot) && !rules.freePoleaxe(weapon))
                    spendAmmo();
                if (current && weapon != slot) {
                    // Automatic replacement in Smuta can detach this action
                    // inside spendAmmo. Finish the callback on its own clip.
                    auto &old = detached_[slot];
                    if (old.frame >= clip.count) old = {};
                    old.delay = set.durationMs[clip.firstFrame + old.frame] * 24 / 1000;
                    return;
                }
                if (current && pendingWeapon_) frame = 0;
            }
            if (frame == clip.count) {
                frame = 0;
                active = false;
            }
        }
        delay = set.durationMs[clip.firstFrame + frame] * 24 / 1000;
    };
    if (set.weaponClips[id] < 0) return 1;
    if (id != weapon) {
        auto &old = detached_[id];
        if (old.delay) --old.delay;
        else if (old.rising) old.rising = --old.shift > 0;
        else {
            old.offsets = true;
            advance(id, old.frame, old.delay, old.active);
        }
    } else if (handDelay_ > 0) {
        --handDelay_;
    } else if (pendingWeapon_) {
        if (++hudShift >= 3) {
            handRegistered_[id] = false;
            return 0;
        }
    } else if (handRising_) {
        handRising_ = --hudShift > 0;
    } else {
        hudOffsets = true;
        advance(weapon, weaponFrame_, handDelay_, firing_);
    }
    return 1;
}

void Gameplay::selectWeaponFromInput(int id) {
    // A Smuta shot can interrupt lowering but retain the requested slot.
    // Allow a fresh manual request to leave an empty hand.
    if (!raisingDead_ && weapon && !hasCharge(weapon) && !pendingWeapon_ &&
        registeredTarget_ == id && id > 0 && id < int(owned.size()) && owned[id] && hasCharge(id))
        registeredTarget_ = 0;
    selectWeapon(id);
}

void Gameplay::cycleWeapon(int direction) {
    if (!direction)
        return;
    int id = pendingWeapon_ > 0 ? pendingWeapon_ : weapon;
    for (int i = 0; i < 9; ++i) {
        id = direction > 0 ? id % 9 + 1 : (id + 7) % 9 + 1;
        if (owned[id] && hasCharge(id)) {
            selectWeaponFromInput(id);
            return;
        }
    }
}

// Age the flash once per presented frame so a hit survives later simulation substeps.
void Gameplay::beginFrame() {
    // Even if a slow frame spans the full flash, present the hit once.
    hitThisFrame_ = false;
    soundEvents.clear();
    shotEvents.clear();
    shieldedDamage = 0;
}

void Gameplay::advanceFlash(float seconds) {
    damageMs_ = std::max(0.0, damageMs_ - 1000.0 * std::max(seconds, 0.f));
}

void Gameplay::collectDoorSounds(World &world) {
    // Drain immediately after each callback, before the next timer can claim a voice.
    for (auto &event : world.doors.takeSounds()) {
        const auto role = event.action == DoorSound::Play ? SoundSource::Plate : SoundSource::Door;
        const auto action = event.action == DoorSound::Play ? SoundEvent::Play :
                            event.action == DoorSound::Continue ? SoundEvent::Continue : SoundEvent::Stop;
        soundEvents.push_back({std::move(event.name), {role, std::size_t(event.symbol)}, action});
    }
}

void Gameplay::activateGroup(const World &world, int sensor, int playerCell) {
    if (activatedGroups_[sensor]) return;
    const auto &set = *world.objects;
    activatedGroups_[sensor] = true;
    const auto &group = set.encounterGroups[sensor];
    // The native plate consumes its byte string from left to right.
    // Repeated symbols are separate calls, including within one group.
    for (unsigned char symbol : group) {
        auto source = std::find_if(set.items.begin(),set.items.end(),[&](const LevelObject &item) {
            return item.kind == 9 && item.symbol == symbol;
        });
        if (source == set.items.end()) continue;
        const auto n = std::size_t(source-set.items.begin());
        const auto &spawn = *source;
        auto &state = enemyState_[n];
        if (state.placedBySensor && !state.dying && spawn.moveStep > 0) {
            ++kills;
            continue;
        }
        // Restoring position and health does not depend on the layer
        // write succeeding. The previous cell may still alias this symbol.
        const int cell = int(spawn.y)*world.width + int(spawn.x);
        // The player occupies the moving layer too (0x42399d / 0x4158e9).
        if ((cell != playerCell || cell == displacedPlayerCell_) && targetAt_[cell] < 0) targetAt_[cell] = int(n);
        // 0x4238e6 / 0x415832 restore 13 position words, then HP
        // and the idle pointer, bypassing the outgoing FL stop.
        if (state.awake && !state.dying)
            state.detachedFrames[state.pose()] = state.frame;
        auto &actor = actors[n];
        const int flags = actor.sightFlags;
        actor = spawn;
        actor.sightFlags = flags;
        enemyHealth[n] = spawn.health;
        state.radius = 238;
        state.placedBySensor = true;
        state.dying = state.awake = state.attacking = state.melee = false;
        state.facePlayer = true;
        state.frame = -1;
        active[n] = targetAt_[cell] == int(n) ||
                    std::find(targetAt_.begin(),targetAt_.end(),int(n)) != targetAt_.end();
        spriteFrame[n] = active[n] ? set.clips[spawn.clip].firstFrame : -1;
    }
}

// The original player callback reads both layers before the mover runs
// (0x4210b6 / 0x412d33). Removal and placement affect the very first probe.
std::string Gameplay::contactCell(World &world, int pickupCell) {
    if (pickupCell < 0 || pickupCell >= int(world.cells.size())) return {};
    const auto &set = *world.objects;
    std::string pickupNotice;
    const int pickup = itemAt_[pickupCell];
    if (pickup >= 0 && active[pickup]) {
        const auto &obj = actors[pickup];
        if (obj.kind == 3 || obj.kind == 10) {
            bool consumed = false;
            if (obj.action == 0 && (obj.value <= 0 || health < maxHealth)) {
                if (obj.value < 0) startFlash();
                health = std::clamp(health + obj.value, 0, maxHealth);
                consumed = true;
            } else if (obj.action == 10) {
                keys |= obj.value;
                consumed = true;
            } else if (obj.action >= 50 && obj.action < 70) {
                consumed = pickUpSupply(set, obj);
            }
            if (consumed) {
                if (!obj.message.empty()) pickupNotice = obj.message;
                // A pickup can happen between two display passes.
                cellPoses.erase(std::remove_if(cellPoses.begin(),cellPoses.end(),
                    [pickup](const CellPose &pose){ return pose.actor == pickup; }),cellPoses.end());
                active[pickup] = false;
                spriteFrame[pickup] = -1;
                if (!obj.sound.empty())
                    soundEvents.push_back({obj.sound});
            }
        }
    }
    const auto &floor = world.cells[pickupCell];
    if (world.floors.activatedPortal < 0 && floor.terrainType == 13 && floor.value >= 0 &&
        !activatedGroups_[floor.symbol]) {
        activateGroup(world, floor.symbol, pickupCell);
        if (floor.value > 0) {
            world.doors.activateSensor(floor.symbol);
            collectDoorSounds(world);
        }
    }
    return pickupNotice;
}

// Present the last two collision probes at display cadence. Never feed this
// position back into movement, visibility tests, sound or the trigger grid.
View Gameplay::renderView(const World &world, const View &view) const {
    if (!lastProbe_.valid || !health || world.floors.teleporting()) return view;
    const double probes = world.floors.playerClock * 3 / 55.;
    const float t = std::clamp(float(probes - std::floor(probes + 1.e-6)), 0.f, 1.f);
    auto result = view;
    result.x = lastProbe_.x + (view.x - lastProbe_.x) * t;
    result.y = lastProbe_.y + (view.y - lastProbe_.y) * t;
    result.z = lastProbe_.z + (view.z + lastProbe_.displayOffset - lastProbe_.z) * t;
    return result;
}

bool Gameplay::playFrame(World &world, View &camera, InputFrame input, float seconds, int height, bool alwaysRun) {
    beginFrame();
    bool revived = false;
    bool usePressed = input.use && !useDown_;
    useDown_ = input.use;
    // Keep floor transitions and contacts interleaved even if one SDL frame
    // spans multiple simulation ticks. Apply the use edge and mouse delta only once.
    float remaining = std::clamp(seconds, 0.f, 1.f);
    do {
        // End the movement batch at the same boundary as the floor callback.
        const float untilTick = float((55. - world.floors.playerClock) * .001);
        const float dt = !health || remaining <= untilTick + 1.e-8f
                           ? std::min(.055f,remaining) : untilTick;
        // A hit can start the flash partway through a long SDL frame.
        // Count the remaining simulation time against its 55 ms lifetime.
        advanceFlash(dt);
        InputFrame commands = input;
        // A held stick or turn key keeps rotating across tick boundaries.
        input.yawDelta = input.yawRate * (remaining - dt);
        commands.yawDelta -= input.yawDelta;
        const bool aliveAtEntry = health > 0 && !awaitingUse();
        auto pendingPortal = [&](const View &pose) {
            const auto &tile = world.cells[int(pose.y)*world.width + int(pose.x)];
            return !health && !world.floors.teleporting() && tile.terrainType == 13 &&
                   tile.value < 0 && world.floors.previous != tile.symbol;
        };
        const bool waterFall = !aliveAtEntry && !portalFall_ &&
                               world.cells[int(camera.y)*world.width + int(camera.x)].terrainType == 12;
        std::string pickupNotice;
        // Input dispatch precedes the scheduled walk (0x4206f9 / 0x412308).
        // Each nonempty packet probes one cell from the last committed pose.
        if (aliveAtEntry && !world.floors.teleporting() &&
            (commands.use || commands.forward || commands.right || commands.fire ||
             commands.yawDelta || commands.horizon != camera.horizon)) {
            const auto &start = camera.tickStart;
            world.doors.use(start ? start->x : camera.x, start ? start->y : camera.y,
                            camera.yaw - commands.yawDelta, keys);
        }
        // A hand callback can precede the player in the timer ring. It
        // needs this frame's look even when movement has not committed yet.
        if (aliveAtEntry && !world.floors.teleporting()) {
            camera.yaw = std::remainder(camera.yaw - commands.yawDelta, 6.28318530718f);
            camera.setHorizon(commands.horizon, height, commands.aimHalfDegrees);
        }
        bool ranPlayer = false;
        auto move = [&] {
            // The ring can deliver a lethal contact before the player
            // callback. The queued pickup and plate still run in that tick.
            if (ranPlayer || !aliveAtEntry) return;
            ranPlayer = true;
            if (!camera.tickStart) beforePreview_ = momentum_;
            if (!commands.keyboardMovement || world.floors.teleporting())
                momentum_.forward = momentum_.right = 0;
            if (world.floors.teleporting()) {
                commands = {};
                momentum_.acceleration = 0;
                lastProbe_ = {};
                updatePlayerFloor(world, camera, dt, this);
                pickupNotice = contactCell(world,world.floors.pickupCell);
            } else {
                const bool walking = commands.forward != 0 || commands.right != 0;
                // VA 0x41ebec / 0x410808. Acceleration changes once per tick.
                // Movement and gravity share the same three support probes.
                auto phase = [](double ms) { return std::min(3,int((ms + .00001) * 3 / 55)); };
                const int first = phase(world.floors.playerClock);
                const int end = phase(world.floors.playerClock + dt * 1000.);
                if (first == 0 && end > 0)
                    momentum_.acceleration = std::clamp(momentum_.acceleration + (walking ? 41 : -41), 0, 250);
                if (walking && end > first) momentum_.retainedMove = true;
                if (end == 3) {
                    const auto start = camera.tickStart.value_or(View::Position{camera.x,camera.y,camera.z});
                    const int cell = int(start.y)*world.width + int(start.x);
                    pickupNotice = contactCell(world,cell);
                    // The shared mover rewrites the layer even at zero
                    // speed once a movement command has been retained.
                    if (momentum_.retainedMove) {
                        targetAt_[cell] = -1;
                        displacedPlayerCell_ = -1;
                    }
                    // The timer ring may move an actor into or out of any
                    // corner of the footprint before the player callback.
                    // Replay both provisional probes on the current layers,
                    // keeping their original inputs and bob phases.
                    if (first && camera.tickStart) {
                        const auto saved = camera;
                        camera.x = start.x;
                        camera.y = start.y;
                        camera.z = start.z;
                        for (int i = 0; i < first; ++i) {
                            const auto &p = preview_[i];
                            camera.yaw = p.yaw;
                            camera.stepPhase = p.phase;
                            movePlayer(world,camera,p.forward,p.right,.055f/3,this);
                        }
                        camera.yaw = saved.yaw;
                        camera.stepPhase = saved.stepPhase;
                        camera.walking = saved.walking;
                    }
                }
                const int base = int(std::lround(world.moveSpeed * world.cellSide * .055f / .75f));
                const int speed = (base * momentum_.acceleration / 250) * ((alwaysRun != commands.run) ? 2 : 1);
                // The keyboard handler retains the last movement bits (0x41ee28 /
                // 0x410a44) during braking. Bob and use still follow live input.
                if (commands.keyboardMovement && walking && end > first) {
                    momentum_.forward = commands.forward;
                    momentum_.right = commands.right;
                }
                const float forward = walking ? commands.forward : momentum_.forward;
                const float right = walking ? commands.right : momentum_.right;
                // Forward and left shift a negative speed arithmetically. Preserve
                // the normalized vector for diagonals and analog movement.
                const bool roundDown = forward < 0 || (commands.keyboardMovement && !forward && right > 0);
                const float stride = ((speed + (roundDown ? 0 : 3)) / 4) / world.cellSide;
                // The mover sees the next bob height, but the floor callback
                // still samples the old phase. Commit it once in updateFloor.
                if (commands.forward && first < end) camera.walking = true;
                const int phaseBefore = camera.stepPhase;
                if (camera.walking) camera.stepPhase = (phaseBefore + 1) % 16;
                const bool bob = camera.walking;
                // Sample continuous rotation at each movement step. Taking the
                // final display angle for all three changes the path at low FPS.
                const float endYaw = camera.yaw;
                for (int i = first; i < end; ++i) {
                    const double afterStep = (world.floors.playerClock - (i+1)*55./3.) * .001 + dt;
                    camera.yaw = endYaw + commands.yawRate * float(afterStep);
                    if (end < 3) preview_[i] = {forward*stride,right*stride,camera.yaw,camera.stepPhase};
                    const float priorZ = camera.z + lastProbe_.displayOffset;
                    const float priorFloor = supportingFloor(world, camera);
                    if (!lastProbe_.valid) smoothingStep_ = false;
                    lastProbe_ = {camera.x, camera.y, priorZ, 0, true};
                    movePlayer(world, camera, forward * stride, right * stride, .055f / 3, this);
                    // Eye height changes once per 55 ms stride. Spread only that
                    // small change across its three probes, never a ledge or fall.
                    if (bob && i < 2 && camera.tickStart) {
                        const float dz = camera.tickStart->z - camera.z;
                        if (std::abs(dz * world.cellSide) <= 20.01f)
                            lastProbe_.displayOffset = dz * float(2 - i) / 3;
                    }
                    // Limit eye travel on stairs at the simulation probe rate.
                    // Keep the actual pose for collisions, aiming and floor events.
                    const float step = std::abs(supportingFloor(world, camera) - priorFloor);
                    if (step > 0) smoothingStep_ = step <= .5f;
                    if (smoothingStep_) {
                        const float target = camera.z + lastProbe_.displayOffset;
                        // A run can cover a cell before the walking filter
                        // catches up with a half-cell stair and the rising bob.
                        const float travel = std::hypot(camera.x - lastProbe_.x, camera.y - lastProbe_.y);
                        float limit = 32.f / world.cellSide;
                        if (travel > 0) {
                            const float probesPerCell = std::max(1.f, std::floor(1.f / travel));
                            limit = std::max(limit, .5f / probesPerCell + 20.f / (3.f * world.cellSide));
                        }
                        const float delta = target - priorZ;
                        if (std::abs(delta) <= limit) smoothingStep_ = false;
                        else {
                            const auto &cell = world.cells[int(camera.y)*world.width + int(camera.x)];
                            const float eye = priorZ + std::copysign(limit, delta);
                            lastProbe_.displayOffset = std::clamp(eye, cell.floor, cell.ceiling) - camera.z;
                        }
                    }
                }
                camera.yaw = endYaw;
                camera.walking = bob;
                camera.stepPhase = phaseBefore;
                updatePlayerFloor(world, camera, dt, this, true);
                if (end == 3) {
                    const int dest = int(camera.y)*world.width + int(camera.x);
                    if (momentum_.retainedMove || dest != world.floors.pickupCell) {
                        targetAt_[dest] = -1;
                        displacedPlayerCell_ = -1;
                    }
                }
            }
        };
        // Both games register the player in the same ring as projectiles
        // (0x4200a1 / 0x411d61). The ring head decides whether an incoming
        // shot encounters the moving layer before or after a plate fires.
        if (!enemyQueue_.timerCount(0,EnemyQueue::Player))
            enemyQueue_.add(0,EnemyQueue::Player);
        if (!aliveAtEntry) {
            commands = {};
            momentum_.forward = momentum_.right = 0;
        }
        double clock = actorClock_;
        if (advanceTicks(clock,dt*1000.)) {
            prepareTimers(*world.objects,camera,commands.fire && !world.floors.teleporting(),true);
            // 0x421048 / 0x412cc4 still read the item and plate while
            // the death handler suppresses input. Never consume a pickup
            // on an interpolated camera sample or a skipped timer.
            auto playerTick = [&](const View &sample) {
                if (aliveAtEntry) move();
                else {
                    pickupNotice = contactCell(world,int(sample.y)*world.width + int(sample.x));
                    auto &floor = world.floors;
                    const bool enteringPortal = pendingPortal(sample);
                    if (waterFall || portalFall_ || enteringPortal) {
                        // A hit after movement can start the fall one tick before
                        // the first portal contact. The plate saves the lowered
                        // eye, and replaces the lower bound used by death.
                        const int offset = floor.heightOffset;
                        if (deathHeight_) floor.heightOffset += standingEye(world,camera) - deathHeight_;
                        floor.playerClock = 0;
                        updatePlayerFloor(world,camera,.055f,this);
                        if (enteringPortal && floor.teleporting()) {
                            portalFall_ = true;
                            deathMinHeight_ = floor.entryEye / 4;
                        }
                        if (portalFall_) {
                            if (deathHeight_) deathHeight_ = standingEye(world,camera);
                            if (floor.activatedPortal >= 0)
                                deathMinHeight_ = (floor.entryEye / 4) * 4;
                        } else {
                            floor.heightOffset = offset;
                        }
                        ranPlayer = true;
                    }
                }
            };
            if (camera.tickStart) {
                // Earlier callbacks see the committed position, even when
                // the renderer has previewed a step into the next cell.
                auto sample = camera;
                sample.x = camera.tickStart->x;
                sample.y = camera.tickStart->y;
                sample.z = camera.tickStart->z;
                updateEnemies(world,sample,false,[&] {
                    playerTick(sample);
                    if (ranPlayer) sample = camera;
                });
            } else {
                updateEnemies(world,camera,false,[&] { playerTick(camera); });
            }
            if (!ranPlayer) {
                // A shrinking ring can defer the tail. Discard provisional
                // movement and keep the two clocks on the same boundary.
                if (camera.tickStart) {
                    // Partial frames already accelerated or braked and may
                    // have changed the direction retained for coasting.
                    momentum_ = beforePreview_;
                    camera.x = camera.tickStart->x;
                    camera.y = camera.tickStart->y;
                    camera.z = camera.tickStart->z;
                    camera.tickStart.reset();
                }
                camera.walking = false;
                world.floors.playerClock = clock;
                world.floors.pickupCell = -1;
            }
        } else {
            move();
        }
        updateStep(world, camera, commands, dt, ranPlayer ? world.floors.pickupCell : -1,
                   true, pickupNotice);
        // Exit status precedes the death check even on the last life.
        if (exitReached) break;
        // VA 0x4253bc / 0x402034 run the timer ring before respawning.
        // An attack already in progress still originates at the old position.
        // Handle the SDL use edge even if the ring skipped the player callback.
        // At nonzero HP the death handler stops lowering the eye, but
        // does not reset the input state. Use releases it without spending
        // a life. State 2 persists until the next actual respawn.
        if (health && awaitingUse()) {
            camera.stepBias += deathHeight_ - standingEye(world,camera);
            if (usePressed) {
                deathConfirmed_ = true;
                notice.clear();
            } else {
                notice = "Press Use to continue";
                noticeMs_ = 0;
            }
        }
        const bool enteringFall = aliveAtEntry && !health && world.floors.teleporting();
        if (enteringFall) {
            portalFall_ = true;
            // A lethal pickup on arrival overwrites the portal's saved
            // eye height with the current rising height (+0x137 / +0x138).
            if (world.floors.rising) world.floors.entryEye = standingEye(world,camera);
        }
        // The player can finish a lethal step on a plate that will only
        // be read next tick. Start lowering the eye now, without transferring.
        const bool onEntrance = !health && pendingPortal(camera);
        if ((!aliveAtEntry || enteringFall || onEntrance) && !health) {
            const float position = camera.z;
            // The mover commits Z before the death handler adjusts the
            // logical eye for the following scheduled step.
            const bool movedFall = portalFall_ || waterFall || onEntrance;
            updateDeath(world, camera, usePressed && !aliveAtEntry,
                        movedFall ? (ranPlayer ? .055f : 0.f) : dt, height);
            if (movedFall && !health) camera.z = position;
            if (health) {
                revived = true;
                momentum_.acceleration = 0;
                world.floors.playerClock = actorClock_;
            }
        }
        if (!health || revived || world.floors.teleporting()) lastProbe_ = {};
        usePressed = false;
        remaining -= dt;
    } while (remaining > 0 && !exitReached && lives && !revived);
    return revived;
}

void Gameplay::update(World &world, const View &view, const InputFrame &input, float seconds) {
    beginFrame();
    advanceFlash(seconds);
    // Standalone simulation callers supply a player sample directly.
    const bool inside = view.x >= 0 && view.y >= 0 && view.x < world.width && view.y < world.height;
    const int cell = inside ? int(view.y) * world.width + int(view.x) : -1;
    updateStep(world, view, input, seconds, cell, false, contactCell(world,cell));
}

void Gameplay::prepareTimers(const ObjectSet &set, const View &view, bool fire, bool tick) {
    // Restored checkpoints may already have the selected hand at rest.
    if (weapon && !pendingWeapon_) registerHand(weapon);
    startAction(set, fire);
    if (!tick) return;
    for (auto it = shots.begin(); it != shots.end();) {
        if (it->flightId || registerFlight(set,view,*it)) ++it;
        else it = shots.erase(it);
    }
}

void Gameplay::updateStep(World &world, const View &view, const InputFrame &input, float seconds,
                          int pickupCell, bool fromPlayFrame, const std::string &pickupNotice) {
    const auto &set = *world.objects;
    const double elapsed = std::max(0.0, std::min(1.0, double(seconds))) * 1000;
    if (noticeMs_ > 0) {
        noticeMs_ -= elapsed;
        if (noticeMs_ <= 0) notice.clear();
    }
    const auto showNotice = [&](const std::string &message) {
        if (!message.empty()) {
            notice = message;
            noticeMs_ = (set.raisingDead ? 95 : 96) * 55.0;
        }
    };
    const bool alive = health > 0;
    timeMs_ += elapsed;
    int actorTicks = advanceTicks(actorClock_, elapsed);
    if (pickupCell >= 0 && pickupCell < int(world.cells.size())) {
        const auto &floor = world.cells[pickupCell];
        // Only action 1000 restarts the sample, even above the water.
        if (set.exits[pickupCell]) {
            if (fromPlayFrame ? world.floors.actionActive : floorActionActive(world,view)) exitReached = true;
            const auto &sound = set.exitSounds[floor.symbol];
            if (!sound.empty()) {
                soundEvents.push_back({sound, {}, SoundEvent::RestartExit});
            }
        }
        if (world.floors.activatedPortal >= 0) {
            activateGroup(world, world.floors.activatedPortal, pickupCell);
            world.floors.activatedPortal = -1;
            // 0x420544 / 0x41219c overwrite the moving layer after spawning
            // the group, even on repeat visits. Actor timers and HP survive.
            displacedPlayerCell_ = -1;
            targetAt_[pickupCell] = -1;
            targetAt_[int(view.y) * world.width + int(view.x)] = -1;
        }
    }
    const auto doorNotice = world.doors.takeNotice();
    if (alive) showNotice(pickupNotice.empty() ? doorNotice : pickupNotice);
    if (!fromPlayFrame || !actorTicks) prepareTimers(set,view,input.fire,actorTicks > 0);
    while (actorTicks-- > 0) {
        // The current texture keeps scrolling even when the player callback
        // is skipped during death. A portal fall still runs that callback.
        if (fromPlayFrame) world.floors.advanceSurface(set.raisingDead);
        for (int id : timedClips_) {
            auto &clock = objectClocks_[id];
            if (--clock.remaining > 0) continue;
            const auto &clip = set.clips[id];
            clock.phase = (clock.phase + 1) % clip.framesPerDirection;
            clock.remaining = frameTicks(set.durationMs[clip.firstFrame + clock.phase]);
        }
        updateVisibleCells(world, view);
        if (!fromPlayFrame) updateEnemies(world, view, false);
        updateEnemies(world, view, true);
        if (actorTicks > 0) startAction(set, input.fire);
    }
    const auto actorCount = actors.size();
    for (std::size_t i = 0; i < actorCount; ++i) {
        if (!active[i])
            continue;
        const auto &obj = actors[i];
        if (obj.kind == 9 && enemyState_[i].dying) continue;
        if (obj.kind == 9)
            spriteFrame[i] = enemyFrame(set,view,i);
        else
            spriteFrame[i] = visibleFrame(set,obj,obj.clip,view,objectClocks_[obj.clip].phase);
    }
    if (!weapon || set.weaponClips[weapon] < 0) {
        hudFrame = -1;
        return;
    }
    hudFrame = weapon && set.weaponClips[weapon] >= 0
                   ? set.clips[set.weaponClips[weapon]].firstFrame + weaponFrame_
                   : -1;
}

void Gameplay::shoot(const World &world, const View &view, int slot) {
    const auto &set = *world.objects;
    const auto &type = set.projectiles[slot];
    if (type.step <= 0)
        return;
    constexpr float rad = 3.14159265359f / 180.f;
    float pitch = view.aimPitch;
    const float z = view.z - 100.f / world.cellSide;
    const int heading = (int(std::lround(view.yaw / rad)) % 360 + 630) % 360;
    const int n = rules.verticalAim == VerticalAim::Off ? -1 : sightTarget(world,view,-1,heading);
    // A second map cell can still reference an actor after its death
    // callback cleared the main cell. Aim reads the last image on the
    // object even when it was omitted from the latest display pass.
    if (n >= 0 && enemyContactFrame(n) >= 0) {
        const auto &actor = actors[n];
        const int side = set.cellSide;
        const int dx = int(std::lround(actor.x*side) - std::lround(view.x*side));
        const int dy = int(std::lround(actor.y*side) - std::lround(view.y*side));
        const int range = type.singleStep ? int(std::lround(type.step*side)) : 32000;
        const double squared = double(dx)*dx + double(dy)*dy;
        const int length = set.raisingDead ? int(std::sqrt(squared)) : std::max(std::abs(dx),std::abs(dy));
        const int floor = int(std::lround(world.cells[int(actor.y)*world.width + int(actor.x)].floor*side));
        const int h = int(std::lround(set.frames[enemyContactFrame(n)].height * actor.unitsPerPixel * side));
        // Test the height of the current ray at the target, before spread.
        const int angle = int(std::lround(pitch/rad));
        const int tilt = (angle % 360 + 360) % 360;
        const double radians = tilt * (3.14159265359 / 180.);
        const int sine = int(std::sin(radians) * 32768);
        const int cosine = int(std::cos(radians) * 32768);
        const int muzzle = int(std::lround(z*side)) - floor;
        const int above = muzzle + sine * length / cosine;
        if ((!set.raisingDead || squared <= double(range)*range) && (above <= 0 || above >= h)) {
            const int correction = bearing(h/2 - muzzle,length);
            const int delta = std::abs(correction - angle) % 180;
            if (rules.verticalAim == VerticalAim::Unlimited || std::min(delta,180-delta) < 30)
                pitch = correction * rad;
        }
    }
    launchAimedShot(*world.objects, view, view.x, view.y, z, view.yaw, pitch, slot, -1);
}

void Gameplay::launchAimedShot(const ObjectSet &set, const View &view, float x, float y, float z, float yaw, float pitch, int type, int owner) {
    constexpr float rad = 3.14159265359f / 180.f;
    static constexpr int yawPattern[] = {-1, 0, 1, 0};
    static constexpr int pitchPattern[] = {-1, 0, 1};
    yaw += yawPattern[shotNumber_ % 4] * rad;
    pitch += pitchPattern[shotNumber_ % 3] * rad;
    Shot shot{x, y, z, std::cos(yaw) * std::cos(pitch), std::sin(yaw) * std::cos(pitch),
              std::sin(pitch), type, 0, owner >= 0};
    shot.owner = owner;
    if (set.projectiles[type].clip < 0) return;
    if (!registerFlight(set,view,shot)) return;
    ++shotNumber_;
    // Each callback inserts after its source. Preserve registration order
    // within this tick, before older flights from the same hand or actor.
    const auto older = std::find_if(shots.begin(), shots.end(), [&](const Shot &p) {
        return p.delayMs >= 0 && p.owner == owner && (owner >= 0 || p.type == type);
    });
    shots.insert(older, shot);
}

int Shot::frame(const ObjectSet &objects, const View &view) const {
    if (displayed >= 0) return displayed;
    const int clip = objects.projectiles[type].clip;
    if (clip < 0) return -1;
    const int heading = int(std::lround(std::atan2(dy,dx) * 180.0 / 3.141592653589793)) - 90;
    const int angle = spriteAngle(x,y,view,heading,objects.cellSide);
    // The cloned projectile already holds frame zero; launch advances the FL once.
    const int visible = delayMs < 0 ? 1 % objects.clips[clip].framesPerDirection : phase;
    return effectSprite(objects, clip, angle, visible);
}

void Shot::selectFrame(const ObjectSet &set, const View &view, int nextPhase) {
    phase = nextPhase;
    displayed = -1;
    delayMs = 0;
    displayed = frame(set,view);
    delayMs = set.durationMs.at(displayed);
}

bool Gameplay::registerFlight(const ObjectSet &set, const View &view, Shot &shot) {
    auto slot = std::find(flightSlots_.begin(),flightSlots_.end(),0);
    if (slot == flightSlots_.end() && flightSlots_.size() >= set.flightCapacity()) return false;
    const auto &type = set.projectiles[shot.type];
    if (shot.damage < 0) shot.damage = type.damage;
    // Radial launches have their own identities without consuming aim spread.
    shot.flightId = ++nextFlightId_;
    if (type.clip >= 0 && shot.delayMs < 0) {
        shot.selectFrame(set,view,1 % set.clips[type.clip].framesPerDirection);
        shotEvents.push_back(shot);
    }
    if (slot == flightSlots_.end()) flightSlots_.push_back(shot.flightId);
    else *slot = shot.flightId;
    enemyQueue_.add(shot.flightId,EnemyQueue::Flight);
    return true;
}

void Gameplay::releaseFlight(std::size_t id) {
    auto slot = std::find(flightSlots_.begin(),flightSlots_.end(),id);
    if (slot != flightSlots_.end()) *slot = 0;
    while (!flightSlots_.empty() && !flightSlots_.back()) flightSlots_.pop_back();
}

bool Gameplay::finishFlight(World &world, const View &view, Shot &p, std::vector<Shot> &deathShots) {
    const auto &set = *world.objects;
    const float margin = 64.f / world.cellSide;
    const auto &type = set.projectiles[p.type];
    if (type.clip < 0) return true;
    float previousX = p.x, previousY = p.y, previousZ = p.z;
    const auto impact = [&](bool actor) {
        const int clip = actor ? type.actorImpact : type.wallImpact;
        if (clip >= 0) {
            // Contact resets the FL cursor but preserves the displayed image and its countdown.
            int phase = -1;
            if (!p.delayMs) {
                phase = 0;
                p.selectFrame(set,view,0);
            }
            Impact effect{previousX,previousY,previousZ,type.pixelSize,clip,p.frame(set,view),phase,p.delayMs};
            if (type.singleStep) {
                effect.phase = (phase + 1) % set.clips[clip].framesPerDirection;
                effect.frame = effectSprite(set,clip,0,effect.phase);
                effect.delayMs = set.durationMs.at(effect.frame);
            }
            effect.delayMs = std::max(0,effect.delayMs-41);
            effect.flightId = p.flightId;
            effect.projectileType = p.type;
            impacts.push_back(effect);
        }
        if (!actor && !type.impactSound.empty()) soundEvents.push_back({type.impactSound, {SoundSource::Impact, p.flightId}});
        return true;
    };
    const int span = std::max(1, int(world.cellSide) / 8);
    const int speed = int(std::lround(type.step * world.cellSide));
    const FlightVector flight(p);
    const int remainder = speed % span;
    const int count = speed / span + (remainder != 0);
    for (int k = 0; k < count; ++k) {
        // The originals probe the remainder first, including zero on exact division.
        const int step = k == 0 ? remainder : span;
        previousX = p.x;
        previousY = p.y;
        previousZ = p.z;
        flight.advance(p.x,p.y,p.z,step,world.cellSide);
        const int x = int(std::floor(p.x)), y = int(std::floor(p.y));
        if (x < 0 || y < 0 || x >= world.width || y >= world.height)
            return true;
        const auto &terrain = world.cells[y * world.width + x];
        if (terrain.wallAbsorbsHit() || p.z <= terrain.floor || p.z > terrain.ceiling ||
            world.doors.hit(p.x, p.y))
            return impact(false);
        const int hazard = itemAt_[y * world.width + x];
        if (hazard >= 0 && active[hazard] && actors[hazard].kind == 3 &&
            actors[hazard].action == 0 && actors[hazard].value < 0) {
            const auto &item = actors[hazard];
            const int height = int(std::lround(set.frames[spriteFrame[hazard]].height *
                                               item.unitsPerPixel * world.cellSide));
            // Type 3 tests the height one extra flight substep ahead of the contact cell.
            float aheadX = p.x, aheadY = p.y, aheadZ = p.z;
            flight.advance(aheadX,aheadY,aheadZ,span,world.cellSide);
            const int ax = std::clamp(int(aheadX), 0, world.width - 1);
            const int ay = std::clamp(int(aheadY), 0, world.height - 1);
            const float floor = world.cells[ay * world.width + ax].floor;
            if (std::lround((aheadZ - floor) * world.cellSide) < std::max(100,height / 2)) {
                active[hazard] = false;
                spriteFrame[hazard] = -1;
                return impact(false);
            }
        }
        if (type.singleStep && k + 1 == count)
            return true;
        const std::array<std::array<float, 2>, 5> probes{{{0, 0}, {-margin, -margin},
            {margin, margin}, {-margin, margin}, {margin, -margin}}};
        const size_t probeCount = set.raisingDead ? probes.size() : 1;
        for (size_t probe = 0; probe < probeCount; ++probe) {
            const auto &offset = probes[probe];
            int cx = int(std::floor(p.x + offset[0])), cy = int(std::floor(p.y + offset[1]));
            if (cx < 0 || cy < 0 || cx >= world.width || cy >= world.height)
                continue;
            if (p.hostile) {
                if (cy * world.width + cx != displacedPlayerCell_ &&
                    cx == int(view.x) && cy == int(view.y) &&
                    previousZ < terrain.floor + (standingEye(world, view) + 220.f) / world.cellSide) {
                    if (health > 0 && !awaitingUse() && !world.floors.teleporting()) {
                        // The player forwards Damage and Use in one packet. The
                        // facing surface can consume Damage before the health test.
                        const auto [tx,ty] = world.doors.facingCell(view.x,view.y,view.yaw);
                        const bool wall = world.cells[ty * world.width + tx].wallAbsorbsHit();
                        const bool absorbed = wall || world.doors.hit(float(tx),float(ty));
                        world.doors.useAt(tx,ty,keys);
                        if (wall) shieldedDamage += p.damage;
                        if (absorbed) return impact(true);
                        if (!world.playerHurtSound.empty()) soundEvents.push_back({world.playerHurtSound});
                        if (p.damage > 0) startFlash();
                        health = std::max(0, health - p.damage);
                    }
                    return impact(true);
                }
                if (!type.hitsSameKind) continue;
            }
            const int n = targetAt_[cy * world.width + cx];
            if (n < 0 || n == p.owner || !enemyHealth[n])
                continue;
            const auto &obj = actors[n];
            // Native collision adds the sprite height to the central flight cell's
            // floor, including when an RD corner probe selects a neighboring actor.
            const float top = terrain.floor + set.frames[enemyContactFrame(n)].height * obj.unitsPerPixel;
            if (previousZ >= top)
                continue;
            enemyHealth[n] = std::max(0, enemyHealth[n] - p.damage);
            enemyState_[n].alertedByHit = true;
            if (!obj.burst) {
                enemyState_[n].patrolling = false;
                enemyState_[n].patrolCounter = std::abs(obj.patrolTicks);
            }
            if (enemyHealth[n] == 0) {
                auto &state = enemyState_[n];
                if (!state.awake) {
                    if (!obj.sound.empty()) soundEvents.push_back({obj.sound, {SoundSource::Wake, obj.symbol}});
                    state.awake = true;
                    enemyQueue_.add(n,EnemyQueue::Actor);
                }
                // The death FL starts at cursor zero. It is registered before
                // the radial shots and the actor checks its last frame.
                state.dying = true;
                if (obj.deathClip >= 0) {
                    const auto first = set.clips[obj.deathClip].firstFrame;
                    state.deathCursor = 0;
                    spriteFrame[n] = first;
                    enemyQueue_.add(n,EnemyQueue::Death,frameTicks(set.durationMs[first]));
                }
                if (obj.moveStep == 0 && obj.shotType > 0 && set.projectiles[obj.shotType].clip >= 0) {
                    for (int angle = 0; angle < 360; angle += 30) {
                        // Native heading zero travels along +Y. Preserve callback order.
                        const float radians = (angle + 90) * 3.14159265359f / 180.f;
                        deathShots.push_back({obj.x, obj.y, obj.baseZ + obj.muzzleHeight,
                            std::cos(radians), std::sin(radians), 0, obj.shotType, 0, true});
                        deathShots.back().owner = n;
                    }
                }
                if (!obj.deathSound.empty())
                    soundEvents.push_back({obj.deathSound, {SoundSource::Death, obj.symbol}});
                // Both attack states use the same sample. Death plays its
                // own sound first, then stops the melee and ranged voices.
                if (!obj.attackSound.empty())
                    soundEvents.push_back({obj.attackSound, {SoundSource::Attack, obj.symbol}, SoundEvent::Stop});
            }
            return impact(obj.moveStep != 0);
        }
    }
    if (!set.raisingDead) p.damage = (p.damage + type.damage / 2) / 2;
    if (p.delayMs == 0)
        p.selectFrame(set,view,(p.phase + 1) % set.clips[type.clip].framesPerDirection);
    p.delayMs = std::max(0,p.delayMs-41);
    return false;
}

static int visibilityYaw(const View &view) {
    return int(std::lround(view.yaw / (3.14159265359f / 180.f)));
}

static void traceView(const World &world, const View &view, int yaw,
                      const std::vector<unsigned char> &doorBoundary,
                      std::vector<int> &order, std::vector<unsigned char> &seen) {
    const auto &objects = *world.objects;
    const int side = objects.cellSide;
    collectVisibleCells(world.width, world.height, side, objects.traceLength,
                        doorBoundary.empty() ? objects.sightBoundary : doorBoundary,
                        int(std::lround(view.x * side)), int(std::lround(view.y * side)), yaw,
                        order, seen);
}

void Gameplay::updateVisibleCells(const World &world, const View &view) {
    const int yaw = visibilityYaw(view);
    if (visibilityRevision_ != world.doors.visibilityRevision) {
        visibilityRevision_ = world.doors.visibilityRevision;
        doorBoundary_ = world.objects->sightBoundary;
        // A ray stops on three adjacent flagged cells. Changing one panel
        // also changes the two possible endpoints on each axis.
        const int w = world.width, h = world.height;
        auto flagged = [&](int x, int y) {
            if (x < 0 || y < 0 || x >= w || y >= h) return false;
            const auto &c = world.cells[y*w+x];
            return (c.sightFlags & 2) && (c.sightDoor < 0 ||
                (!world.doors.states[c.sightDoor].transparent() && !world.doors.replaced(y*w+x)));
        };
        auto refresh = [&](int x, int y) {
            if (x < 0 || y < 0 || x >= w || y >= h) return;
            doorBoundary_[y*w+x] = flagged(x,y) && ((flagged(x-1,y) && flagged(x+1,y)) ||
                                                     (flagged(x,y-1) && flagged(x,y+1)));
        };
        for (int i=0; i<w*h; ++i) {
            if (world.cells[i].sightDoor < 0) continue;
            const int x=i%w, y=i/w;
            refresh(x,y);
            refresh(x-1,y);
            refresh(x+1,y);
            refresh(x,y-1);
            refresh(x,y+1);
        }
    } else if (previousX_ == view.x && previousY_ == view.y && previousYaw_ == yaw)
        return;
    previousX_ = view.x;
    previousY_ = view.y;
    previousYaw_ = yaw;
    traceView(world,view,yaw,doorBoundary_,visibleOrder_,visibleCells_);
}

// SDL can turn the camera between two 55 ms actor ticks. Keep each visited
// cell's snapshot, including a last death image or a second visit after a
// move. Newly revealed cells only supply an image, never an AI callback.
const std::vector<Gameplay::CellPose> &Gameplay::posesForView(
        const World &world, const View &view, std::vector<CellPose> &scratch) const {
    const int yaw = visibilityYaw(view);
    if (hasCellPass() && previousX_ == view.x && previousY_ == view.y && previousYaw_ == yaw)
        return cellPoses;
    std::vector<int> order;
    std::vector<unsigned char> seen;
    traceView(world,view,yaw,doorBoundary_,order,seen);
    std::vector<int> snapshot(seen.size(),-1);
    for (int i = int(cellPoses.size())-1; i >= 0; --i)
        snapshot[cellPoses[i].cell] = i;
    scratch.clear();
    for (int cell : order) {
        if (hasCellPass() && visibleCells_[cell]) {
            for (int i = snapshot[cell]; i >= 0 && i < int(cellPoses.size()) && cellPoses[i].cell == cell; ++i)
                scratch.push_back(cellPoses[i]);
            continue;
        }
        for (int n : {itemAt_[cell],targetAt_[cell]}) {
            if (n < 0) continue;
            const auto &a = actors[n];
            // A second moving-layer symbol can outlive the main one.
            // Reveal its final image without running the death callback.
            const int frame = active[n] ? spriteFrame[n] : retainedDeathFrame(*world.objects,view,n);
            if (frame >= 0) scratch.push_back({n,frame,cell,a.x,a.y,a.baseZ});
        }
    }
    return scratch;
}

bool Gameplay::enemySeesPlayer(const World &world, const View &view, std::size_t n, int heading) const {
    return sightTarget(world,view,int(n),heading) >= 0;
}

int Gameplay::sightTarget(const World &world, const View &view, int source, int heading) const {
    const int side = world.objects->cellSide;
    const int playerX = int(std::lround(view.x*side)), playerY = int(std::lround(view.y*side));
    // 0x41fa4d / 0x411669 identify the target through the moving layer.
    // Use the cell occupied by the player, even when the rounded ray
    // origin is already across an edge by a fraction of a world unit.
    const int playerCol = int(view.x), playerRow = int(view.y);
    const int playerCell = playerRow * world.width + playerCol;
    const auto step = forwardDisplacement(heading,-100);
    const int sx = step.first, sy = step.second;
    int xx = playerX, yy = playerY;
    int height = int(std::lround(view.z*side));
    if (source >= 0) {
        const auto &a = actors[source];
        xx = int(std::lround(a.x*side));
        yy = int(std::lround(a.y*side));
        height = int(std::lround(a.baseZ*side)) + a.sightHeight;
    }
    auto transparent = [height](int flags,int base) {
        return (flags & 8) || ((flags & 16) && base < height && height <= base + 20000);
    };
    auto advance = [&] {
        xx += sx;
        yy += sy;
        return std::clamp(yy/side,0,world.height-1)*world.width + std::clamp(xx/side,0,world.width-1);
    };
    for (int step = 0; step < 5000; ++step) {
        const int cell = advance();
        const int other = targetAt_[cell];
        if (cell != displacedPlayerCell_ && other < 0 && cell == playerCell) {
            if (source >= 0) return source;
            continue;
        }
        if (source < 0) {
            if (other >= 0) return other;
        } else {
            // Once past the player's cell a monotonic ray cannot return.
            if ((sx > 0 && xx/side > playerCol) || (sx < 0 && xx/side < playerCol) ||
                (sy > 0 && yy/side > playerRow) || (sy < 0 && yy/side < playerRow)) return -1;
            if (other == source) continue;
        }
        if (other >= 0 ? !movingLayerAllows(cell,height,true) : !transparent(16,0)) return -1;
        // The second layer lookup advances the same position again.
        const int wallCell = advance();
        if (!stationaryLayerAllows(world,wallCell,height,true)) return -1;
    }
    return -1;
}

int Gameplay::enemyPitch(const World &world, const View &view, std::size_t n) const {
    const auto &set = *world.objects;
    const auto &a = actors[n];
    const int side = set.cellSide;
    const int dx = int(std::lround((view.x-a.x)*side));
    const int dy = int(std::lround((view.y-a.y)*side));
    int length = std::max(std::abs(dx),std::abs(dy));
    if (set.raisingDead) {
        const auto &p = set.projectiles[a.shotType];
        const int range = p.singleStep ? int(std::lround(p.step*side)) : 32000;
        const double squared = double(dx)*dx + double(dy)*dy;
        if (squared > double(range)*range) return 0;
        length = int(std::sqrt(squared));
    }
    // The target's virtual height is independent of the camera during a fall.
    const int floor = int(std::lround(world.cells[int(view.y)*world.width + int(view.x)].floor*side));
    const int muzzle = int(std::lround((a.baseZ+a.muzzleHeight)*side));
    const int pitch = bearing(floor + standingEye(world,view)/2 - muzzle,length);
    return std::abs(pitch) < 90 ? pitch : 0;
}

int Gameplay::retainedDeathFrame(const ObjectSet &set, const View &view, std::size_t n) const {
    const auto &actor = actors[n];
    const int clip = actor.deathClip;
    if (!enemyState_[n].dying || clip < 0) return -1;
    return visibleFrame(set,actor,clip,view,set.clips[clip].framesPerDirection-1);
}

int Gameplay::enemyFrame(const ObjectSet &set, const View &view, std::size_t n) const {
    const auto &a = actors[n];
    const auto &state = enemyState_[n];
    if (state.dying) return spriteFrame[n];
    if (!state.awake) return visibleFrame(set,a,a.clip,view,0);
    const int clip = state.attacking && a.attackClip >= 0 ? a.attackClip : a.clip;
    return visibleFrame(set,a,clip,view,state.frame,state.frameAngles[state.pose()]);
}

void Gameplay::updateEnemies(World &world, const View &view, bool displayPass,
                             const std::function<void()> &player) {
    constexpr float rad = 3.14159265359f / 180.f;
    const auto &set = *world.objects;
    // Display visits can open doors before the next tick's new shots.
    // Standalone update() drives panels separately without a player timer.
    const bool scheduled = player || (displayPass && enemyQueue_.timerCount(0,EnemyQueue::Player));
    auto queueDoors = [&] {
        if (scheduled)
            for (int symbol : world.doors.takeOpenings())
                enemyQueue_.add(symbol,EnemyQueue::DoorTimer);
    };
    auto updateActor = [&](std::size_t n) {
        auto &a = actors[n];
        auto &state = enemyState_[n];
        // Both PE callbacks set the angle before dispatch. If the callback
        // changes state, the getter reads the incoming state's previous angle.
        if (state.awake)
            state.frameAngles[state.pose()] = spriteAngle(a.x,a.y,view,a.yawDegrees,set.cellSide);
        auto turnToward = [&](int delta) {
            if ((360 - delta) % 360 < 23) {
                a.yawDegrees = (a.yawDegrees + delta + 360) % 360;
                state.turnRamp = 0;
            } else {
                state.turnRamp = std::min(state.turnRamp + 41, 250);
                const int amount = 1 + 23 * state.turnRamp / 250;
                a.yawDegrees = (a.yawDegrees + (delta < 0 ? -amount : amount) + 360) % 360;
            }
        };
        const int side = set.cellSide;
        const int actorX = int(std::lround(a.x * side)), actorY = int(std::lround(a.y * side));
        const int playerX = int(std::lround(view.x * side)), playerY = int(std::lround(view.y * side));
        // 0x42319c / 0x4150ec use the same integer positions as the
        // heading calculation. Round each endpoint before subtraction.
        const int distance = std::max(std::abs(playerX-actorX), std::abs(playerY-actorY));
        const int range = int(std::lround(a.wakeDistance * side));
        const int angle = (360 - bearing(playerX-actorX,playerY-actorY)) % 360;
        const int turn = (angle - a.yawDegrees + 1260) % 360 - 180;
        const bool inCone = std::abs(turn) < 23;
        const int stride = int(std::lround(a.moveStep * side));
        // Animation callbacks alone do not change the stored collision width.
        const int radius = std::min(255,state.radius);
        int x = actorX, y = actorY;
        int height = int(std::lround(a.baseZ*side)) + a.sightHeight;
        auto move = [&](int &x, int &y, int stepX, int stepY, int stepHeight) {
            auto fits = [&](int px, int py) {
                if (px - radius < 0 || py - radius < 0 ||
                    px + radius >= world.width * side || py + radius >= world.height * side)
                    return false;
                for (int cy : {(py-radius)/side, (py+radius)/side}) {
                    for (int cx : {(px-radius)/side, (px+radius)/side}) {
                        const int cell = cy * world.width + cx;
                        const auto &tile = world.cells[cell];
                        const int aboveFloor = height - int(std::lround(tile.floor*side));
                        if ((tile.solid && !tile.passableWall) || !(tile.floorFlags & 16) ||
                            aboveFloor <= 0 || aboveFloor > 2*stepHeight) return false;
                        if (!stationaryLayerAllows(world,cell,height)) return false;
                        // 0x41f47b / 0x411097 clear even a player who just
                        // arrived on top of this moving actor.
                        if (cell != displacedPlayerCell_ && cx == int(view.x) && cy == int(view.y)) return false;
                        if (!movingLayerAllows(cell,height)) return false;
                    }
                }
                return !world.doors.blocks(float(px)/side, float(py)/side, float(radius)/side);
            };
            const auto [nx,ny] = resolveContact(x,y,stepX,stepY,side,radius,fits);
            // 0x412ab5 / 0x417c79 also commit the two edge corrections
            // when the floor is still more than a step below a falling actor.
            x = nx;
            y = ny;
        };
        auto clearOrigin = [&](int cell) {
            targetAt_[cell] = -1;
            if (cell == int(view.y)*world.width + int(view.x)) displacedPlayerCell_ = cell;
        };
        auto advance = [&](bool forward, int pendingTurn = 0) {
            state.movementRamp = std::clamp(state.movementRamp + (forward ? 41 : -41),0,250);
            if (forward && state.patrolCounter++ >= std::abs(a.patrolTicks)) {
                state.patrolCounter = 0;
                if (state.patrolling) state.facePlayer = true;
                const int origin = y / side * world.width + x / side;
                clearOrigin(origin);
                const auto [probeX,probeY] = forwardDisplacement(a.yawDegrees,-(side >> (set.raisingDead ? 2 : 1)));
                int px = x, py = y;
                bool crossed = false;
                for (int i = 0; i < (set.raisingDead ? 1 : 10) && !crossed; ++i) {
                    move(px,py,probeX,probeY,10000);
                    crossed = px/side != x/side || py/side != y/side;
                }
                targetAt_[origin] = int(n);
                if (crossed != set.raisingDead)
                    a.yawDegrees = (360 - bearing(px-x,py-y)) % 360;
            }
            a.yawDegrees = (a.yawDegrees + pendingTurn + 360) % 360;
            // +0xb0 / +0xb1 retains the last movement command even at zero
            // speed. A turn still runs all three falling and contact probes.
            if (forward) state.retainedForward = true;
            if (!state.retainedForward) return;
            const int speed = stride * state.movementRamp / 250;
            const auto [stepX,stepY] = forwardDisplacement(a.yawDegrees,(-speed-3)/4);
            for (int substep = 0; substep < 3; ++substep) {
                const int oldCell = y / side * world.width + x / side;
                // Movement clears the origin before collision probes, including
                // a different occupant left there by a repeat activation.
                clearOrigin(oldCell);
                const int before = supportedEnemyHeight(world,x,y,a.sightHeight);
                move(x,y,stepX,stepY,a.sightHeight);
                const int after = supportedEnemyHeight(world,x,y,a.sightHeight);
                height -= 75;
                if (after >= std::max(before,height)) height = after;
                const int next = y / side * world.width + x / side;
                a.x = float(x) / side;
                a.y = float(y) / side;
                a.baseZ = float(height-a.sightHeight) / side;
                targetAt_[next] = int(n);
            }
        };
        auto beginWalk = [&] {
            // The state shows the first image immediately, but the native FL
            // cursor starts at -1. Its first timed callback selects zero again.
            // Walk entry always runs the turn command. Residual forward
            // motion decelerates even when returning from an attack.
            turnToward(turn);
            if (stride > 0) advance(false);
            state.attacking = false;
            state.detachedFrames[0].reset();
            state.frame = -1;
            enemyQueue_.add(n,EnemyQueue::Walk,frameTicks(set.durationMs[set.clips[a.clip].firstFrame]));
        };
        if (!state.awake) {
            if (!state.alertedByHit && distance >= range && !enemySeesPlayer(world,view,n,a.yawDegrees))
                return;
            state.alertedByHit = false;
            state.awake = true;
            state.magazine = 0;
            state.reloadTicks = 24 * a.reload;
            state.patrolCounter = std::abs(a.patrolTicks);
            enemyQueue_.add(n,EnemyQueue::Actor);
            beginWalk();
            if (!a.sound.empty())
                soundEvents.push_back({a.sound, {SoundSource::Wake, a.symbol}});
            return;
        }
        const bool close = distance <= std::min(side + side/2, range);
        auto playAttack = [&] {
            if (!a.attackSound.empty())
                soundEvents.push_back({a.attackSound, {SoundSource::Attack, a.symbol}});
        };
        if (state.attacking) {
            const auto &clip = set.clips[a.attackClip];
            // The attack method checks the current FL cursor on every visit.
            // A target may enter or leave sight during a multi-tick frame.
            const bool last = state.frame == clip.framesPerDirection - 1;
            const bool trigger = state.melee ? last : state.frame == a.attackFrame;
            bool &fired = state.melee ? state.meleeFired : state.rangedFired;
            if (!trigger)
                fired = false;
            if (!trigger && !last)
                return;
            // Both the scheduler and the visible pass can visit this frame.
            // A running sample is protected by the audio mixer.
            if (state.melee && last && a.moveStep == 0)
                playAttack();
            const bool aimed = state.melee ? enemySeesPlayer(world,view,n,a.yawDegrees) : inCone && enemySeesPlayer(world,view,n,angle);
            const bool eligible = health > 0 && aimed && (state.melee ? close : state.magazine > 0);
            if (!eligible) {
                if (last && (state.melee || !trigger))
                    beginWalk();
                return;
            }
            if (!trigger || fired)
                return;
            fired = true;
            if (!state.melee)
                a.yawDegrees = (angle + 360) % 360;
            const float z = a.baseZ + a.muzzleHeight;
            const float yaw = (a.yawDegrees + 90) * rad;
            const float elevation = enemyPitch(world,view,n)*rad;
            launchAimedShot(set, view, a.x, a.y, z, yaw, elevation, a.shotType, int(n));
            if (!state.melee) {
                --state.magazine;
                state.reloadTicks = 24 * a.reload;
            }
            return;
        }
        // Stationary actors turn before checking the attack cone. Mobile
        // actors inspect the target first and turn during movement.
        const bool stationary = a.moveStep == 0;
        if (stationary) turnToward(turn);
        else {
            world.doors.useByEnemy(a.x,a.y,a.yawDegrees,keys);
            queueDoors();
        }
        const bool inspectPlayer = stationary || !state.patrolling || state.facePlayer;
        const bool facing = stationary ? std::abs((angle - a.yawDegrees + 1260) % 360 - 180) < 23 : inCone;
        const bool lastWalkFrame = state.frame == set.clips[a.clip].framesPerDirection - 1;
        if (inspectPlayer && facing) {
            a.yawDegrees = (angle + 360) % 360;
            if (state.patrolling) {
                state.facePlayer = false;
                state.patrolHeading = (state.patrolHeading + 180) % 360;
            }
            if (health > 0 && enemySeesPlayer(world,view,n,angle) && (close || state.magazine > 0) && a.attackClip >= 0 && a.shotType > 0 &&
                set.projectiles[a.shotType].clip >= 0) {
                state.attacking = true;
                state.melee = close;
                state.detachedFrames[state.pose()].reset();
                // Only melee entry clears its latch. The ranged callback
                // clears its own latch on a visit outside the firing frame.
                if (close) state.meleeFired = false;
                state.frame = -1;
                enemyQueue_.add(n,close ? EnemyQueue::Melee : EnemyQueue::Ranged,
                                frameTicks(set.durationMs[set.clips[a.attackClip].firstFrame]));
                playAttack();
            }
        }
        if (stationary) return;
        if (state.reloadTicks-- <= 0)
            state.magazine = a.burst;
        if (stride <= 0) return;
        if (state.patrolling && inspectPlayer && facing) return;
        if (state.patrolling) {
            const int target = inspectPlayer ? angle : state.patrolHeading;
            // Patrol turning queues a direction bit. The obstacle probe
            // reads the prior heading before that bit is consumed.
            const int prior = a.yawDegrees;
            turnToward((target - prior + 1260) % 360 - 180);
            const int pending = state.turnRamp ? a.yawDegrees - prior : 0;
            if (pending) a.yawDegrees = prior;
            advance(!inspectPlayer,pending);
            return;
        }
        // The last walk image adds a turn before the normal pursuit decision.
        // A turn has its own movement callback, including any residual speed.
        auto targetDelta = [&] {
            const int target = (360 - bearing(playerX-x,playerY-y)) % 360;
            return (target - a.yawDegrees + 1260) % 360 - 180;
        };
        if (lastWalkFrame) {
            turnToward(targetDelta());
            advance(false);
        }
        const int delta = targetDelta();
        if (std::abs(delta) > 45) {
            turnToward(delta);
            advance(false);
        } else {
            state.turnRamp = 0;
            advance(true);
        }
    };
    auto alive = [&](std::size_t n) { return actors[n].kind == 9 && active[n] && enemyHealth[n]; };
    if (displayPass) {
        cellPoses.clear();
        for (std::size_t n = 0; n < actors.size(); ++n)
            if (!active[n] && enemyState_[n].dying) spriteFrame[n] = -1;
        for (int cell : visibleOrder_) {
            // The stationary layer is read before the moving getter, which
            // can replace that very item with a key during this visit.
            const int item = itemAt_[cell];
            if (item >= 0 && active[item]) {
                const auto &a = actors[item];
                const int frame = visibleFrame(set,a,a.clip,view,objectClocks_[a.clip].phase);
                cellPoses.push_back({item,frame,cell,a.x,a.y,a.baseZ});
            }
            const int index = targetAt_[cell];
            if (index < 0) continue;
            // A display callback can clear its cell before returning its final image.
            const auto &state = enemyState_[index];
            const int deathClip = actors[index].deathClip;
            const int deathFrame = state.dying && active[index] && deathClip >= 0
                ? visibleFrame(set,actors[index],deathClip,view,state.deathCursor) : -1;
            if (deathFrame >= 0) spriteFrame[index] = deathFrame;
            if (!active[index]) {
                // A stale alias requests the final image at the actor's
                // actual position without running the death event again.
                spriteFrame[index] = retainedDeathFrame(set,view,index);
            } else if (enemyState_[index].dying) finishDeath(world,view,index);
            else if (alive(index)) updateActor(index);
            const int frame = deathFrame >= 0 ? deathFrame : enemyFrame(set,view,index);
            if (frame < 0 || (!active[index] && !enemyState_[index].dying)) continue;
            const auto &a = actors[index];
            const int scale = int(std::lround(a.unitsPerPixel * set.cellSide));
            enemyState_[index].radius = set.frames[frame].width * scale / 2;
            enemyState_[index].drawnFrame = frame;
            cellPoses.push_back({index,frame,cell,a.x,a.y,a.baseZ});
        }
        return;
    }
    auto fire = [&](std::size_t n, EnemyQueue::Task task) {
        if (task == EnemyQueue::DoorTimer) {
            bool occupied = false;
            for (const auto &door : world.doors.panels) {
                if (door.symbol != int(n)) continue;
                const int actor = targetAt_[door.y * world.width + door.x];
                if ((door.y * world.width + door.x != displacedPlayerCell_ &&
                     door.x == int(view.x) && door.y == int(view.y)) || (actor >= 0 && active[actor])) {
                    occupied = true;
                    break;
                }
            }
            const bool keep = world.doors.advance(int(n),occupied);
            collectDoorSounds(world);
            return int(keep);
        }
        if (task == EnemyQueue::Player) {
            if (player) player();
            return 1;
        }
        if (task == EnemyQueue::Hand)
            return advanceHand(world,view,int(n));
        if (task == EnemyQueue::Change) {
            if (handRegistered_[weapon]) return 1;
            if (pendingWeapon_) {
                const int next = pendingWeapon_;
                pendingWeapon_ = weapon = 0;
                if (next > 0) selectWeapon(next);
                else hudShift = 0;
            }
            return 0;
        }
        if (task == EnemyQueue::Flight) {
            // Projectile lifetime is independent of the source actor. A later
            // attack can insert before this shot, so indices are not stable.
            auto it = std::find_if(shots.begin(),shots.end(),[&](const Shot &p) { return p.flightId == n; });
            if (it == shots.end()) {
                // Contact changes the animation on the same scheduled object.
                auto hit = std::find_if(impacts.begin(),impacts.end(),[&](const Impact &e) { return e.flightId == n; });
                if (hit == impacts.end()) return 0;
                hit->advance(set);
                if (hit->frame >= 0) return 1;
                // The native clone owns its voice, including on silent body hits.
                if (hit->projectileType >= 0) {
                    const auto &sound = set.projectiles[hit->projectileType].impactSound;
                    if (!sound.empty())
                        soundEvents.push_back({sound, {SoundSource::Impact, hit->flightId}, SoundEvent::Stop});
                }
                releaseFlight(n);
                impacts.erase(hit);
                return 0;
            }
            std::vector<Shot> burst;
            if (!finishFlight(world,view,*it,burst)) return 1;
            it = shots.erase(it);
            // Register in heading order while the parent is still current.
            // Retiring a short flight can defer the tail of this same burst.
            // The parent still holds its slot throughout the radial launch.
            std::size_t accepted = 0;
            while (accepted < burst.size() && registerFlight(set,view,burst[accepted])) ++accepted;
            burst.resize(accepted);
            shots.insert(it,burst.begin(),burst.end());
            if (!impacts.empty() && impacts.back().flightId == n) return 1;
            releaseFlight(n);
            return 0;
        }
        if (task == EnemyQueue::Death) {
            // A plate replaces the current state pointer directly. Only the
            // completed death method cancels the independent FL callback.
            auto &frame = enemyState_[n].deathCursor;
            if (frame < 0) return 0;
            const auto &clip = set.clips[actors[n].deathClip];
            frame = (frame+1) % clip.framesPerDirection;
            if (enemyState_[n].dying) spriteFrame[n] = clip.firstFrame + frame;
            return frameTicks(set.durationMs[clip.firstFrame + frame]);
        }
        if (task == EnemyQueue::Walk || task == EnemyQueue::Melee || task == EnemyQueue::Ranged) {
            const int pose = task == EnemyQueue::Walk ? 0 : task == EnemyQueue::Melee ? 1 : 2;
            auto &frame = enemyState_[n].detachedFrames[pose];
            if (frame) {
                const auto &clip = set.clips[pose ? actors[n].attackClip : actors[n].clip];
                *frame = (*frame+1) % clip.framesPerDirection;
                return frameTicks(set.durationMs[clip.firstFrame + *frame]);
            }
        }
        if (enemyState_[n].dying) {
            if (!active[n] || task != EnemyQueue::Actor) return 0;
            finishDeath(world,view,n);
            return int(active[n]);
        }
        if (!alive(n)) return 0;
        if (task == EnemyQueue::Actor) {
            updateActor(n);
            return 1;
        }
        auto &state = enemyState_[n];
        const auto current = !state.attacking ? EnemyQueue::Walk :
                             state.melee ? EnemyQueue::Melee : EnemyQueue::Ranged;
        // A plate can restore the idle state before the stopped walk
        // timer is visited. Only a fresh walk entry can restart that timer.
        if (!state.awake || task != current) return 0;
        const auto &a = actors[n];
        const auto &clip = set.clips[state.attacking ? a.attackClip : a.clip];
        state.frame = (state.frame + 1) % clip.framesPerDirection;
        return frameTicks(set.durationMs[clip.firstFrame + state.frame]);
    };
    queueDoors();
    enemyQueue_.run([](std::size_t, EnemyQueue::Task) {}, [&](std::size_t n, EnemyQueue::Task task) {
        const int ticks = fire(n,task);
        queueDoors();
        return ticks;
    });
}
} // namespace smutard
