#pragma once
#include <array>
#include <cstdint>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace smutard {
// Expand the Windows RGB565 display by replicating the most significant bits.
constexpr unsigned expand5(unsigned value) { return (value << 3) | (value >> 2); }
constexpr unsigned expand6(unsigned value) { return (value << 2) | (value >> 4); }

struct Lighting {
    bool indexed = false;
    int edge = 512, step = 384;
    float cellSide = 512;
    // Indexed Smuta output. Blends address the palette directly, without a second light pass.
    std::array<std::uint32_t, 256> paletteColors{};
    std::array<std::uint32_t, 256 * 32> lut{};
    std::vector<std::uint8_t> shadeIndices, blendIndices;
    static std::uint32_t blend565(std::uint32_t foreground, std::uint32_t background);
    std::vector<std::uint8_t> indices(const std::vector<std::uint32_t> &pixels) const;
    // Pass camera-space forward depth in cells. Row for Smuta; RGB565 multiplier for RD.
    int level(float depth, bool horizontal = false) const;
    std::uint32_t shade(std::uint32_t argb, std::uint8_t index, int lightLevel) const;
    static Lighting load(bool rd, int edge, int step, int side, std::string_view table,
                         std::string_view palette);

  private:
    std::unordered_map<std::uint32_t, std::uint8_t> indexByColor_;
};
} // namespace smutard
