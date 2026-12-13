#include "lighting.hpp"
#include <algorithm>
#include <stdexcept>

namespace smutard {
namespace {
std::uint32_t argb(unsigned r, unsigned g, unsigned b) { return 0xff000000u | r << 16 | g << 8 | b; }
unsigned byte(std::string_view bytes, std::size_t offset) {
    return static_cast<unsigned char>(bytes[offset]);
}
} // namespace
const std::array<Shade565, 33> shades565 = [] {
    std::array<Shade565, 33> table{};
    for (unsigned level = 0; level <= 32; ++level)
        for (unsigned value = 0; value < 256; ++value) {
            table[level].rb[value] = expand5(((value * 31 + 127) / 255 * level) >> 5);
            table[level].green[value] = expand6(((value * 63 + 127) / 255 * level) >> 5);
        }
    return table;
}();

Lighting Lighting::load(bool rd, int edge, int step, int side, std::string_view table,
                        std::string_view palette) {
    if (step < 1 || side < 1 || edge < 0 || table.size() != 0x16000)
        throw std::runtime_error("Invalid lighting settings or LIGHT resource");
    Lighting light;
    light.indexed = !rd;
    light.edge = edge;
    light.step = step;
    light.cellSide = float(side);
    if (!rd) {
        light.shadeIndices.assign(table.begin(), table.begin()+0x2000);
        light.blendIndices.assign(table.begin()+0x6000, table.end());
        if (palette.size() != 768)
            throw std::runtime_error("Invalid lighting palette");
        for (int i = 0; i < 256; ++i) {
            const auto color =
                argb(4 * byte(palette, 3 * i), 4 * byte(palette, 3 * i + 1), 4 * byte(palette, 3 * i + 2));
            light.paletteColors[i] = color;
            light.indexByColor_.emplace(color, static_cast<std::uint8_t>(i));
        }
        for (std::size_t i = 0; i < light.lut.size(); ++i)
            light.lut[i] = light.paletteColors[light.shadeIndices[i]];
    }
    return light;
}

std::vector<std::uint8_t> Lighting::indices(const std::vector<std::uint32_t> &pixels) const {
    if (!indexed)
        return {};
    std::vector<std::uint8_t> result;
    result.reserve(pixels.size());
    for (auto color : pixels) {
        const auto it = indexByColor_.find(color | 0xff000000u);
        result.push_back(it == indexByColor_.end() ? 0 : it->second);
    }
    return result;
}

std::uint32_t Lighting::blend565(std::uint32_t foreground, std::uint32_t background) {
    // RD halves the foreground once, then adds half the sum of both half-colours.
    auto channel = [&](int shift, unsigned mask) {
        const auto half = [&](std::uint32_t rgb) {
            return ((((rgb >> shift) & 255) * mask + 127) / 255) >> 1;
        };
        const unsigned f = half(foreground);
        const unsigned mixed = f + ((f + half(background)) >> 1);
        return mask == 31 ? expand5(mixed) : expand6(mixed);
    };
    return argb(channel(16,31),channel(8,63),channel(0,31));
}

int Lighting::level(float depth, bool horizontal) const {
    const int d = static_cast<int>(std::clamp(depth * cellSide, 0.f, 65535.f));
    if (indexed) {
        const int row = horizontal ? d / step - edge / step : (d - edge) / step;
        return std::clamp(row, 0, 31);
    }
    if (d <= edge)
        return 32;
    if (d >= edge + 32 * step)
        return horizontal ? 1 : 0;
    return 31 - (d - edge) / step;
}

} // namespace smutard
