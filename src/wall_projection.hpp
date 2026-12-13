#pragma once
#include "render.hpp"
#include "plane_rows.hpp"
#include <optional>

namespace smutard {
// A vertical face spans inclusive screen columns. Its texture and light
// advance in 16.16 units, independently of the inverse depth test.
struct WallSpan {
    struct End { int x, z, u, top, bottom; };
    End a,b;
    int sx,sy,lastV,span;
    std::int64_t du,dz,dt,db;
};

struct Projection {
    int x, y, eye, sine, cosine, focus, center, units;
    smutard::PlanePoint transform(const Vertex &v) const {
        const auto dx = std::int64_t(std::lround(v.x * units)) - x;
        const auto dy = std::int64_t(std::lround(v.y * units)) - y;
        return {int((dx * cosine + dy * sine) >> 15), int((dy * cosine - dx * sine) >> 15)};
    }
    int down(float z) const { return eye - int(std::lround(z * units)); }

    static Projection from(const Scene &scene,const View &view,int w,int h) {
        const float cs=std::cos(view.yaw), sn=std::sin(view.yaw);
        const int center=h/2+scene.horizonOffset(view.horizon);
        const int focus = int(int(w * (4096.f / 320.f)) * 1024 * scene.scale);
        const int units = int(scene.lighting->cellSide);
        return {int(std::lround(view.x * units)), int(std::lround(view.y * units)),
                int(std::lround(view.z * units)), int(-cs * 32768), int(sn * 32768),
                focus, center - 1, units};
    }


    // Project once per tile. Both backends receive the same inclusive spans,
    // lighting and fixed-point UV increments. Pixel work stays in the backend.
    template<class Emit>
    void projectPlane(PlaneRows &rows, const Lighting &light, const Material &m, const Vertex *quad,
                      int w, int h, int marginX, int marginY, Emit emit) const {
        const int size = m.width;
        const int down = this->down(quad->z);
        const int cx = w / 2 - 1;
        const int extent = down < 0 ? center - marginY : h - marginY - 1 - center;
        // makeScene emits unit grid tiles ABC/ACD. Rotate the origin once,
        // then add the two grid steps before rounding each corner to Q15.
        using Wide = std::int64_t;
        const Wide dx = Wide(quad->x) * units - x, dy = Wide(quad->y) * units - y;
        const Wide side = dx * cosine + dy * sine, forward = dy * cosine - dx * sine;
        const Wide c = Wide(units) * cosine, s = Wide(units) * sine;
        if (forward + std::max(Wide(0), c) - std::min(Wide(0), s) < 32768)
            return;
        auto point = [](Wide u, Wide v) { return PlanePoint{int(u >> 15), int(v >> 15)}; };
        // Start at D, the origin of UV.
        const std::array<PlanePoint, 4> p{point(side+s, forward+c), point(side+s+c, forward+c-s),
                                          point(side+c, forward-s), point(side, forward)};
        // Conservatively reject whole tiles outside the horizontal field.
        int far = 0, minSide = p[0].side, maxSide = p[0].side;
        for (auto v : p) {
            far = std::max(far, v.forward);
            minSide = std::min(minSide, v.side);
            maxSide = std::max(maxSide, v.side);
        }
        if (!far || std::max(minSide, -maxSide) * std::int64_t(focus / far) > (cx + 3) * 32768)
            return;
        if (!rows.project(p, down, focus, extent, size))
            return;
        const int count = int(rows.left.size());
        const std::int64_t step = (std::int64_t(rows.farthest - rows.nearest) * 65536) / count;
        for (int n = 0; n < count; ++n) {
            const auto &a = rows.left[n], &b = rows.right[n];
            const int left = std::max(marginX, cx + a.x), right = std::min(w - marginX - 1, cx + b.x);
            if (left > right || b.x <= a.x)
                continue;
            const int dy = rows.start + n * rows.direction, y = center + dy;
            if (y < marginY || y >= h - marginY)
                continue;
            const int k = count - 1 - n;
            const int z = rows.nearest + int((step * k + 32768) >> 16);
            const int level = light.indexed
                                  ? std::clamp(int(((std::int64_t(rows.nearest) * 65536 / light.step) +
                                                    (step / light.step) * k) >>
                                                   16) -
                                                   light.edge / light.step,
                                               0, 31)
                                  : light.level(float(z) / units, true);
            const float inv = float(units) * std::abs(dy ? dy : 1) / (std::abs(down) * (focus >> 15));
            const int scale = 65536 / (b.x - a.x);
            const int du = (b.u - a.u) * scale, dv = (b.v - a.v) * scale;
            const int skip = left - cx - a.x;
            int u = a.u * 65536 + skip * du, v = a.v * 65536 + skip * dv;
            emit(left, right, y, inv, level, u, v, du, dv,
                 n + 1 == count && std::abs(dy) == extent - 1 ? rows.direction : 0);
        }
    }

    std::optional<WallSpan> projectWall(const Material &m, const Vertex *quad,
                                        int w, int marginX, std::array<float,2> scroll = {}) const {
        using End = WallSpan::End;
        using Wide = std::int64_t;
        auto endpoint = [&](const Vertex &v, int u) {
            const auto point = transform(v);
            return End{point.side, point.forward, u, 0, 0};
        };
        const bool panel = quad->horizontal < 0;
        auto a = endpoint(quad[panel ? 0 : 1], 0), b = endpoint(quad[panel ? 1 : 0], m.width - 1);
        const int nearZ = units / 4;
        if (std::max(a.z, b.z) <= nearZ)
            return std::nullopt;
        if (std::min(a.z, b.z) < nearZ) {
            const Wide t = Wide(nearZ - a.z) * 65536 / (b.z - a.z);
            auto &cut = a.z < nearZ ? a : b;
            cut.x = a.x + int(((b.x - a.x) * t) >> 16);
            cut.u = int(((m.width - 1) * t) >> 16);
            cut.z = nearZ;
        }
        const int high = down(quad[0].z);
        const int low = down(quad[2].z);
        auto project = [&](End &e) {
            const Wide k = focus / e.z;
            e.x = w / 2 - 1 + int((e.x * k) >> 15);
            e.top = center + int((high * k) >> 15);
            e.bottom = center + int((low * k) >> 15);
        };
        project(a);
        project(b);
        if (panel) {
            const int bias = int(std::lround(-quad->horizontal * units));
            a.z = std::max(nearZ, a.z-bias);
            b.z = std::max(nearZ, b.z-bias);
            if (b.x < a.x) std::swap(a,b);
        }
        if (b.x <= a.x || b.x < marginX || a.x >= w - marginX)
            return std::nullopt;
        const int sx = int(std::lround((panel ? quad->u : scroll[0]) * m.width));
        const int sy = int(std::lround((panel ? quad->v : scroll[1]) * m.height));
        const int lastV = panel ? m.height-1 : int(std::lround(quad[2].v * m.height));
        const int span = b.x - a.x;
        const Wide du = Wide(b.u - a.u) * 65536 / span, dz = Wide(b.z - a.z) * 65536 / span;
        const Wide dt = Wide(b.top - a.top) * 65536 / span, db = Wide(b.bottom - a.bottom) * 65536 / span;
        return WallSpan{a,b,sx,sy,lastV,span,du,dz,dt,db};
    }
};
} // namespace smutard
