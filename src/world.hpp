#pragma once

#include "doors.hpp"
#include "lighting.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace smutard {

struct ObjectSet;
struct Frontend;
struct SoundBank;

struct Texture {
    int width = 0, height = 0;
    // Row-major packed 0xAARRGGBB.
    std::vector<std::uint32_t> pixels;
    int scrollFlags = 0;
};

struct Cell {
    bool solid = false;
    bool passableWall = false;
    int sightFlags = 16, sightHeight = 0, sightDoor = -1;
    // The static object handler passes damage through flags 8 and 16.
    // Floor and ceiling clearance are tested independently.
    bool wallAbsorbsHit() const { return solid && !(sightFlags & 24); }
    int floorFlags = 16, terrainType = 0, symbol = 0, action = 0, value = 0, scrollFlags = 0;
    float floor = 0, ceiling = 1;
    // Static layer, PE VA 0x41ccbb / 0x421d5d. This also applies to
    // symbols written by a death callback. Pickup uses the cell alone.
    float itemBaseZ(float side) const {
        return floor + (terrainType == 12 ? -5000.f : 5.f) / side;
    }
    unsigned char mapType = 0, mapColor = 0, floorColor = 0;
    int wallTexture = -1, floorTexture = -1, ceilingTexture = -1;
    int lowerTexture = -1, upperTexture = -1;
    // Alternate original Flic frame on faces perpendicular to X.
    int wallTextureX = -1, lowerTextureX = -1, upperTextureX = -1;
    float wallPixelSize = 0, terrainPixelSize = 0; // World cells per texture pixel.
};

struct FloorState {
    std::array<int, 256> destinations{};
    int previous = -1, target = -1, heightOffset = 0;
    int portalSource = -1, activatedPortal = -1, entryEye = 0;
    bool rising = false;
    int pickupCell = -1; // Sampled before the floor callback can move the player.
    bool actionActive = false;
    double playerClock = 0;
    int surfaceFrame = 0;
    bool surfaceHalfTick = false;
    void advanceSurface(bool raisingDead) {
        if (raisingDead) {
            surfaceFrame = (surfaceFrame + 1) % 30;
        } else {
            surfaceHalfTick = !surfaceHalfTick;
            if (!surfaceHalfTick) surfaceFrame = (surfaceFrame + 1) % 13;
        }
    }
    bool teleporting() const { return target >= 0 || rising; }
};

struct World {
    int width = 0, height = 0;
    std::vector<Cell> cells; // Indexed by y * width + x. One cell = one world unit.
    std::vector<Texture> textures;
    std::array<std::uint32_t,256> mapPalette{};
    std::shared_ptr<ObjectSet> objects;
    std::shared_ptr<Frontend> frontend;
    std::shared_ptr<SoundBank> soundBank;
    Doors doors;
    Lighting light;
    FloorState floors;
    std::string playerHurtSound;
    float spawnX = 0, spawnY = 0, spawnYawDegrees = 0;
    float eyeHeight = 0, moveSpeed = 0; // Cells, and cells per second at full walking speed.
    float cellSide = 0;                 // Original horizontal world units per grid cell.
    // Throws std::runtime_error with the path/resource on invalid input.
    static World load(const std::filesystem::path &gameDir, bool raisingDead, int level = 1,
                      int difficulty = 1);
};

} // namespace smutard
