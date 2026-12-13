#pragma once

#include "lighting.hpp"
#include "world.hpp"
#include <SDL.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct Vertex {
    float x, y, z, u, v;
    float horizontal = 0; // 1 for planes, 0 for walls, negative depth offset in cells for door panels.
    float billboardLight = -1; // Constant per sprite, negative for interpolated world geometry.
};
struct Material {
    int width, height;
    std::vector<std::uint32_t> pixels; // ARGB8888, row zero at top
    std::vector<Vertex> triangles;
    std::vector<std::uint8_t> indices;
    int scrollFlags = 0;
    bool opaqueWall = false;
    std::array<float, 2> scroll(int frame, bool rd) const {
        if (!scrollFlags || !frame) return {};
        const int steps = rd ? 30 : 12;
        // Only the two negative directions wrap a full tile on the terminal phase.
        if (frame == steps && (scrollFlags & 0x1400)) return {};
        const int dx = (scrollFlags & 0x800) ? 1 : (scrollFlags & 0x400) ? -1 : 0;
        const int dy = (scrollFlags & 0x2000) ? 1 : (scrollFlags & 0x1000) ? -1 : 0;
        return {float((width / steps) * frame * dx) / width, float((height / steps) * frame * dy) / height};
    }
};
// Smuta applies the damage palette in 6-bit channel space.
inline std::uint32_t damageColor(std::uint32_t pixel) {
    unsigned r = (pixel >> 18) & 63, g = (pixel >> 10) & 63, b = (pixel >> 2) & 63;
    return 0xff000000u | (std::min(63u, r + r / 2) << 18) | ((g - g / 4) << 10) | ((b - b / 4) << 2);
}
// makeScene emits quads in map order, interleaving walls and planes.
// Prefix counts let both the combined and split draw lists skip columns.
struct StaticRow {
    static constexpr int block = 4;
    static constexpr int columns = 64 / block;
    int y;
    struct Offset { unsigned faces, planes; };
    std::array<Offset, columns + 1> offsets;
};
struct Scene {
    bool damageFlash = false;
    std::vector<Material> materials;
    std::vector<std::vector<StaticRow>> staticRows;
    size_t dynamicStart = 0, spriteStart = 0;
    std::vector<int> doorMaterials;
    struct Billboard {
        size_t material, first;
        int sortDepth;
        bool blend;
        SDL_Rect rect;
        float depth;
        // The column routines draw through the right edge. Smuta also draws
        // the bottom row, whereas RD stops at its address.
        SDL_Rect raster(bool indexed) const {
            return {rect.x, rect.y-1, rect.w+1, rect.h+2+int(indexed)};
        }
        int stepX(int width) const { return ((width-1)<<16)/rect.w; }
        int stepY(int height) const { return ((height-1)<<16)/(rect.h+2); }
    };
    std::vector<Billboard> billboards;
    bool hasBlends = false;
    void sortBillboards();
    const smutard::Texture *overlay = nullptr;
    bool opaqueOverlay = false;
    unsigned overlayRevision = 0;
    smutard::Texture hand{};
    SDL_Rect handRect{};
    unsigned handRevision = 0;
    bool handOffsets = false;
    int handFrame = -1, handHeight = 0, handShift = 0;
    const smutard::Texture *fps = nullptr;
    unsigned fpsRevision = 0;
    const smutard::Texture *sight = nullptr;
    unsigned sightRevision = 0;
    SDL_Rect sightRect(int width, int height) const {
        return {(width-1-sight->width)/2, (height-1-sight->height)/2, sight->width, sight->height};
    }
    float scale = 1.f;
    int horizonOffset(int pixels) const { return int(std::floor(pixels * scale)); }
    const smutard::Lighting *lighting = nullptr;
    const smutard::FloorState *floors = nullptr;
    std::uint32_t ceiling, floor;
};
struct View {
    float x, y, z, yaw;
    int horizon;
    float aimPitch = 0;
    int stepPhase = 0;
    bool walking = false;
    float movementTime = 0;
    // Portal arrival restores the old eye height while retaining the step counter.
    int stepBias = 0;
    // Both object layers are sampled before movement, even across SDL frames.
    struct Position { float x, y, z; };
    std::optional<Position> tickStart = {};
    int pitchHalfDegrees = 0;
    int bobHeight() const { return stepBias + 20 * std::min(stepPhase, 16 - stepPhase); }
    void setHorizon(int pixels, int height, std::optional<int> aimHalfDegrees = {}) {
        horizon = pixels;
        // A look step changes the horizon by H/40 and the second counter
        // by five half-degrees. The signed shift rounds negative odd values down.
        const int half = std::clamp(aimHalfDegrees.value_or(pixels * 5 / std::max(height / 40, 1)), -66, 66);
        pitchHalfDegrees = half;
        aimPitch = std::floor(half * .5f) * .01745329252f;
    }
};
int saveCapture(SDL_Surface *, const std::string &, std::vector<unsigned char> *rgb = nullptr);
struct Backend {
    std::vector<unsigned char> *captureRGB = nullptr;
    bool vsync = false;
    virtual ~Backend() = default;
    virtual int height() const = 0;
    virtual void draw(const Scene &, const View &, const std::string &capture) = 0;
};
std::unique_ptr<Backend> software(SDL_Window *, int width = 640, int height = 480);
std::unique_ptr<Backend> opengl(SDL_Window *, const Scene &, bool es);

inline SDL_Rect gameViewport(int width, int height) {
    int w = std::min(width, height * 4 / 3), h = std::min(height, width * 3 / 4);
    return {(width - w) / 2, (height - h) / 2, w, h};
}
