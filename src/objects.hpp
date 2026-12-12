#pragma once

#include "world.hpp"
#include <array>
#include <bitset>
#include <functional>
#include <memory>
#include <string_view>

namespace smutard {

struct SpriteClip {
    int firstFrame = 0, count = 0, angleStep = 0, framesPerDirection = 1;
};

struct LevelObject {
    int clip = -1, kind = 0, action = 0, value = 0;
    float x = 0, y = 0, baseZ = 0, unitsPerPixel = 0;
    std::string sound, attackSound, deathSound, message;
    float moveStep = 0, wakeDistance = 0, muzzleHeight = 0;
    int attackClip = -1, shotType = 0, burst = 0, reload = 0, attackFrame = 0;
    unsigned char symbol = 0, drop = 0;
    int patrolTicks = 0;
    bool hidden = false;
    int sightFlags = 0, sightHeight = 0;
    int yawDegrees = 0, health = 0, deathClip = -1;
};

struct ProjectileType {
    int clip = -1, damage = 0, actorImpact = -1, wallImpact = -1;
    std::string impactSound;
    float step = 0, pixelSize = 0; // Cells per 41-ms update and cells per source pixel.
    bool singleStep = false, hitsSameKind = false;
};

struct ObjectSet {
    // All declared objects occupy symbols, even when absent from the map.
    std::bitset<256> reservedSymbols;
    std::size_t flightCapacity() const { return reservedSymbols.size() - reservedSymbols.count(); }
    // The PE scene loop stops before symbol 255, but allocation includes it.
    std::size_t visibleFlightCapacity() const { return flightCapacity() - (reservedSymbols[255] ? 0 : 1); }
    std::vector<Texture> frames; // Color key expanded to zero alpha.
    std::vector<std::array<int,2>> frameOffsets;
    std::vector<int> durationMs; // One delay per frame.
    std::vector<SpriteClip> clips;
    std::vector<LevelObject> items;
    std::vector<std::pair<int, int>> initialEnemyAliases; // Earlier TMap cells referring to the same actor.
    // Weapon ID 1..5, as declared by level object type 10. -1 means absent.
    std::array<ProjectileType, 10> projectiles{};
    std::array<int, 10> fireFrame{}, weaponCapacity{};
    std::array<std::string, 10> weaponSounds;
    std::array<int, 10> weaponClips;
    std::vector<unsigned char> exits, sightBoundary;
    int cellSide = 512, traceLength = 64, totalEnemies = 0;
    std::array<LevelObject, 256> drops{};
    std::array<std::string, 256> encounterGroups, exitSounds;
    bool raisingDead = false;
    ObjectSet() { weaponClips.fill(-1); }
};

std::shared_ptr<ObjectSet> loadObjects(const World &world, std::string_view level, bool raisingDead,
                                       std::string_view palette,
                                       const std::function<std::string_view(const std::string &)> &resource);
} // namespace smutard


