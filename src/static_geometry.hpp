#pragma once
#include "wall_projection.hpp"

namespace smutard {

#ifdef SMUTARD_PROFILE_GL
inline std::uint64_t totalFaces = 0, selectedFaces = 0;
inline bool forceFullTraversal = false;
#endif

// The map loader limits both dimensions to 64. Test 4x4 blocks once per
// camera, retaining a conservative interval in every band of four rows.
class VisibleGeometry {
    struct Band { int first = StaticRow::columns, end = 0; };
    std::array<Band, StaticRow::columns> bands{};
    struct Range { size_t first, end; };
    std::vector<Range> ranges;
public:
    void project(const Projection &p, int width) {
#ifdef SMUTARD_PROFILE_GL
        if (forceFullTraversal) return;
#endif
        using Wide = std::int64_t;
        const Wide step = Wide(StaticRow::block) * p.units;
        // Step edges extend up to two world units beyond their cell.
        // Round outward before the Q15 near and horizontal tests.
        const Wide radius = ((step / 2 + 3) * (std::abs(p.cosine) + std::abs(p.sine)) >> 15) + 2;
        for (int row = 0; row < StaticRow::columns; ++row) {
            auto &band = bands[row];
            band = {};
            const Wide dy = row * step + step / 2 - p.y;
            for (int col = 0; col < StaticRow::columns; ++col) {
                const Wide dx = col * step + step / 2 - p.x;
                const Wide farZ = ((dy * p.cosine - dx * p.sine) >> 15) + radius;
                if (farZ <= 0) continue;
                const Wide side = (dx * p.cosine + dy * p.sine) >> 15;
                if ((std::abs(side) - radius) * (p.focus / farZ) > (width / 2 + 2) * 32768LL)
                    continue;
                band.first = std::min(band.first, col);
                band.end = col + 1;
            }
        }
    }

    enum class List { Vertices, Planes, Walls };
    const auto &select(const Scene &scene, size_t id, size_t count, List list) {
        ranges.clear();
        if (!count) return ranges;
#ifdef SMUTARD_PROFILE_GL
        if (forceFullTraversal) {
            ranges.push_back({0,count});
            return ranges;
        }
#endif
        auto offset = [list](StaticRow::Offset at) -> size_t {
            if (list == List::Vertices) return at.faces * 6;
            return list == List::Planes ? at.planes : at.faces - at.planes;
        };
        // Dynamic objects, diagnostic scenes and nonstandard geometry keep
        // their original draw lists. Never use an index after removing faces.
        if (id >= scene.staticRows.size() || scene.staticRows[id].empty() ||
            offset(scene.staticRows[id].back().offsets.back()) != count) {
            ranges.push_back({0,count});
            return ranges;
        }
        for (const auto &row : scene.staticRows[id]) {
            const auto band = bands[row.y / StaticRow::block];
            if (band.end == 0) continue;
            const size_t first = offset(row.offsets[band.first]), end = offset(row.offsets[band.end]);
            if (first == end) continue;
            if (!ranges.empty() && ranges.back().end == first)
                ranges.back().end = end;
            else
                ranges.push_back({first,end});
        }
#ifdef SMUTARD_PROFILE_GL
        const int stride = list == List::Vertices ? 6 : 1;
        totalFaces += count / stride;
        for (auto r : ranges) selectedFaces += (r.end-r.first) / stride;
#endif
        return ranges;
    }
};
} // namespace smutard
