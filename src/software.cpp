#include "render.hpp"
#include "wall_projection.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {
constexpr float nearPlane = 0.25f;
struct Point {
    float side, up, depth, u, v;
};
struct Screen {
    float x, y, inverse, u, v;
};

Point intersect(const Point &a, const Point &b) {
    float t = (nearPlane - a.depth) / (b.depth - a.depth);
    return {a.side + t * (b.side - a.side), a.up + t * (b.up - a.up), nearPlane, a.u + t * (b.u - a.u),
            a.v + t * (b.v - a.v)};
}
float edge(const Screen &a, const Screen &b, float x, float y) {
    return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x);
}

class Software final : public Backend {
    SDL_Window *window;
    const int w, h;
    std::vector<std::uint32_t> color = std::vector<std::uint32_t>(w * h);
    std::vector<float> depth = std::vector<float>(w * h);
    std::vector<float> spriteDepth;
    std::vector<std::uint8_t> indices;
    SDL_Surface *surface;
    std::vector<int> overlayColumns;
    int overlayWidth = 0;
    int marginX = 0, marginY = 0;
    using Camera = smutard::Projection;
    smutard::PlaneRows rows;
    void plane(const smutard::Lighting &light, const Material &m, const Vertex *quad, const Camera &camera,
               const std::array<float, 2> &scroll) {
        const int size = m.width, shift = size == 64 ? 6 : size == 128 ? 7 : 8;
        const int sx = int(std::lround(scroll[0] * size)), sy = int(std::lround(scroll[1] * size));
        camera.projectPlane(rows, light, m, quad, w, h, marginX, marginY,
            [&](int left, int right, int y, float inv, int level, int u, int v, int du, int dv, int extend) {
            // The fast inner loop advances two packed coordinates with one add.
            auto pack = [shift](int x, int y) {
                return (std::uint32_t(x >> shift) << 16) | std::uint16_t(y >> shift);
            };
            auto uv = pack(u, v), delta = pack(du, dv);
            const bool packed = light.indexed || level == 32;
            for (int x = left; x <= right; ++x, uv += delta, u += du, v += dv) {
                const int dest = y * w + x;
                if (inv <= depth[dest])
                    continue;
                const int tx = packed ? int(uv >> (32 - shift)) : u >> 16;
                const int ty = packed ? int(uv >> (16 - shift)) : v >> 16;
                const int src = ((ty + sy) & (size - 1)) * size + ((tx + sx) & (size - 1));
                const auto pixel = m.pixels[src];
                if (!(pixel >> 24))
                    continue;
                const auto index = light.indexed ? m.indices[src] : 0;
                color[dest] = light.shade(pixel, index, level);
                if (!indices.empty())
                    indices[dest] = light.shadeIndices[level * 256 + index];
                depth[dest] = inv;
                // The last projected edge lies on the viewport boundary.
                // Extend the last visible sample over a one-row rounding gap.
                if (extend) {
                    const int end = dest + w * extend;
                    if (inv > depth[end]) {
                        color[end] = color[dest];
                        depth[end] = inv;
                        if (!indices.empty())
                            indices[end] = indices[dest];
                    }
                }
            }
        });
    }

    void wall(const smutard::Lighting &light, const Material &m, const Vertex *quad, const Camera &camera,
              const std::array<float, 2> &scroll) {
        using Wide = std::int64_t;
        const int units = camera.units;
        const bool panel = quad->horizontal < 0;
        const auto face = camera.projectWall(m,quad,w,marginX,scroll);
        if (!face) return;
        const auto &[a,b,sx,sy,lastV,span,du,dz,dt,db] = *face;
        for (int x = std::max(marginX, a.x); x <= std::min(w - marginX - 1, b.x); ++x) {
            const int j = x - a.x;
            const int top = a.top + int((dt * j) >> 16) - 1, bottom = a.bottom + int((db * j) >> 16) + 1;
            if (top >= bottom || top >= h - marginY || bottom < marginY)
                continue;
            const int u = a.u + int((du * j + 32768) >> 16) + sx;
            if (panel && (u < 0 || u >= m.width)) continue;
            const int tx = panel ? u : (u + m.width) % m.width;
            const int z = a.z + int((dz * j) >> 16);
            const int level = light.level(float(z) / units);
            // Multiplying and dividing by different span lengths at the same
            // corner can turn equal depths into different floating point values.
            const float inv = (j == 0 || j == span)
                ? float(units) / (j == 0 ? a.z : b.z)
                : (float(units) / a.z * (span - j) + float(units) / b.z * j) / span;
            const Wide dv = Wide(lastV) * 65536 / (bottom - top);
            const int end = std::min(h - marginY - 1, bottom);
            for (int y = std::max(marginY, top); y <= end; ++y) {
                const int dest = y * w + x;
                if (inv <= depth[dest])
                    continue;
                const int v = int((dv * (y - top) + 32768) >> 16) + sy;
                if (panel && (v < 0 || v >= m.height)) continue;
                const int ty = panel ? v : (v + m.height) % m.height;
                const int src = ty * m.width + tx;
                const auto pixel = m.pixels[src];
                if (!(pixel >> 24))
                    continue;
                const auto index = light.indexed ? m.indices[src] : 0;
                color[dest] = light.shade(pixel, index, level);
                if (!indices.empty())
                    indices[dest] = light.shadeIndices[level * 256 + index];
                depth[dest] = inv;
            }
        }
    }

    void triangle(const smutard::Lighting &light, const Vertex &surface, const Material &m, const Screen &a,
                  const Screen &b, const Screen &c) {
        float area = edge(a, b, c.x, c.y);
        if (std::abs(area) < 0.001f)
            return;
        int left = int(std::clamp(std::floor(std::min({a.x, b.x, c.x})), float(marginX), float(w - marginX)));
        int right = int(std::clamp(std::ceil(std::max({a.x, b.x, c.x})), float(marginX), float(w - marginX)));
        int top = int(std::clamp(std::floor(std::min({a.y, b.y, c.y})), float(marginY), float(h - marginY)));
        int bottom =
            int(std::clamp(std::ceil(std::max({a.y, b.y, c.y})), float(marginY), float(h - marginY)));
        for (int y = top; y < bottom; ++y) {
            for (int x = left; x < right; ++x) {
                float s = edge(b, c, x + 0.5f, y + 0.5f) / area;
                float t = edge(c, a, x + 0.5f, y + 0.5f) / area;
                float r = 1 - s - t;
                if (std::min({s, t, r}) < -0.000001f)
                    continue;
                float inv = s * a.inverse + t * b.inverse + r * c.inverse;
                int index = y * w + x;
                if (inv <= depth[index])
                    continue;
                float u = (s * a.u + t * b.u + r * c.u) / inv, v = (s * a.v + t * b.v + r * c.v) / inv;
                u -= std::floor(u);
                v -= std::floor(v);
                int tx = std::clamp(int(u * m.width), 0, m.width - 1);
                int ty = std::clamp(int(v * m.height), 0, m.height - 1);
                auto pixel = m.pixels[ty * m.width + tx];
                if ((pixel >> 24) == 0)
                    continue;
                auto paletteIndex = light.indexed ? m.indices[ty * m.width + tx] : 0;
                const int level = surface.billboardLight >= 0 ? int(surface.billboardLight)
                                                               : light.level(1.f / inv, surface.horizontal != 0);
                color[index] = light.shade(pixel, paletteIndex, level);
                if (!indices.empty()) indices[index] = light.shadeIndices[level*256 + paletteIndex];
                depth[index] = inv;
            }
        }
    }

    // Integer sprite bounds also ensure a blended pixel is drawn only once
    // along the diagonal shared by the two triangles.
    void billboard(const Scene &scene, const Scene::Billboard &b) {
        const auto &m = scene.materials[b.material];
        const auto &light = *scene.lighting;
        const auto r = b.raster(light.indexed);
        const int dx=b.stepX(m.width), dy=b.stepY(m.height);
        const int bottom=std::min(h-marginY-int(!light.indexed),r.y+r.h);
        const int level = int(m.triangles[b.first].billboardLight);
        const float inv = 1.f/b.depth;
        const int top=std::max(marginY,r.y);
        const int stride=light.indexed?(w+1)/2:w;
        for (int y=top; y<bottom; ++y) {
            // The column starts at floor(top/2) and advances once per two
            // samples, even if its first visible pixel is on an odd row.
            auto *row=spriteDepth.data()+(top/2+(y-top)/2)*stride;
            const int ty = (32768+(y-r.y)*dy)>>16;
            for (int x=std::max(marginX,r.x); x<std::min(w-marginX,r.x+r.w); ++x) {
                const int dest=y*w+x;
                auto &pair=row[light.indexed?x/2:x];
                if (inv < pair) continue;
                const int src=ty*m.width+((32768+(x-r.x)*dx)>>16);
                const auto pixel=m.pixels[src];
                if (!(pixel>>24)) continue;
                // Resolve the shared sprite cell before clipping individual
                // pixels to the world. A wall over one sample must not expose
                // a farther sprite in the neighbouring sample of this cell.
                pair=inv;
                if (inv < depth[dest]) continue;
                if (light.indexed) {
                    const int index=m.indices[src];
                    if (b.blend) {
                        indices[dest]=light.blendIndices[index*256+indices[dest]];
                        color[dest]=light.paletteColors[indices[dest]];
                    } else {
                        if (!indices.empty()) indices[dest]=light.shadeIndices[level*256+index];
                        color[dest]=light.lut[level*256+index];
                    }
                } else {
                    const auto shaded=light.shade(pixel,0,level);
                    color[dest]=b.blend ? light.blend565(shaded,color[dest]) : shaded;
                }
            }
        }
    }

  public:
    Software(SDL_Window *win, int width, int height)
        : window(win), w(gameViewport(width, height).w), h(gameViewport(width, height).h) {
        surface = SDL_CreateRGBSurfaceWithFormatFrom(color.data(), w, h, 32, w * 4, SDL_PIXELFORMAT_ARGB8888);
        if (!surface)
            throw std::runtime_error(SDL_GetError());
    }
    ~Software() override { SDL_FreeSurface(surface); }
    int height() const override { return h; }
    void draw(const Scene &scene, const View &view, const std::string &capture) override {
        int center = h / 2 + scene.horizonOffset(view.horizon);
        marginX = int((1.f - scene.scale) * w / 4);
        marginY = int((1.f - scene.scale) * h / 2);
        std::fill(color.begin(), color.end(), 0xff000000);
        for (int y = marginY; y < h - marginY; ++y)
            std::fill(color.begin() + y * w + marginX, color.begin() + (y + 1) * w - marginX,
                      y < center ? scene.ceiling : scene.floor);
        std::fill(depth.begin(), depth.end(), 0.f);
        float cs = std::cos(view.yaw), sn = std::sin(view.yaw);
        if (scene.hasBlends && scene.lighting->indexed)
            indices.assign(w * h, 0);
        else
            indices.clear();
        const auto camera = Camera::from(scene,view,w,h);
        const auto limit = scene.billboards.empty() ? scene.materials.size() : scene.spriteStart;
        for (size_t id = 0; id < limit; ++id) {
            const auto &m = scene.materials[id];
            const auto offset = m.scroll(scene.floors->surfaceFrame, !scene.lighting->indexed);
            for (size_t i = 0; i < m.triangles.size(); i += 3) {
                if (m.triangles[i].horizontal > 0 && i + 5 < m.triangles.size() && m.width == m.height &&
                    (m.width == 64 || m.width == 128 || m.width == 256)) {
                    plane(*scene.lighting, m, &m.triangles[i], camera, offset);
                    i += 3;
                    continue;
                }
                if (i + 5 < m.triangles.size() && (m.triangles[i].horizontal < 0 ||
                    (id < scene.dynamicStart && !m.triangles[i].horizontal &&
                     m.triangles[i].u == 1 && m.triangles[i + 1].u == 0))) {
                    wall(*scene.lighting, m, &m.triangles[i], camera, offset);
                    i += 3;
                    continue;
                }
                Point p[3], clipped[4];
                for (int j = 0; j < 3; ++j) {
                    auto v = m.triangles[i + j];
                    float x = v.x - view.x, y = v.y - view.y;
                    p[j] = {sn * x - cs * y, v.z - view.z, cs * x + sn * y, v.u + offset[0], v.v + offset[1]};
                }
                int count = 0;
                for (int j = 0; j < 3; ++j) {
                    auto a = p[(j + 2) % 3], b = p[j];
                    if ((a.depth >= nearPlane) != (b.depth >= nearPlane))
                        clipped[count++] = intersect(a, b);
                    if (b.depth >= nearPlane)
                        clipped[count++] = b;
                }
                Screen screen[4];
                for (int j = 0; j < count; ++j) {
                    auto v = clipped[j];
                    float inv = 1 / v.depth;
                    screen[j] = {w * 0.5f + w * 0.4f * scene.scale * v.side * inv,
                                 center - w * 0.4f * scene.scale * v.up * inv, inv, v.u * inv, v.v * inv};
                }
                for (int j = 2; j < count; ++j)
                    triangle(*scene.lighting, m.triangles[i], m, screen[0], screen[j - 1],
                             screen[j]);
            }
        }
        if (!scene.billboards.empty())
            spriteDepth.assign((scene.lighting->indexed?(w+1)/2:w)*((h+1)/2),0.f);
        for (const auto &b : scene.billboards) billboard(scene,b);
        if (!scene.hand.pixels.empty()) {
            const auto &r = scene.handRect;
            for (int y = 0; y < r.h; ++y)
                for (int x = 0; x < r.w; ++x) {
                    const auto pixel = scene.hand.pixels[y*r.w+x];
                    if (pixel >> 24) color[(r.y+y)*w+r.x+x] = pixel;
                }
        }
        if (scene.overlay) {
            const auto &layer = *scene.overlay;
            // The HUD usually matches the viewport. For scaled menus and
            // other resolutions preserve nearest-neighbour integer sampling.
            if (layer.width != w && layer.width != overlayWidth) {
                overlayColumns.resize(w);
                for (int x = 0; x < w; ++x)
                    overlayColumns[x] = x * layer.width / w;
                overlayWidth = layer.width;
            }
            for (int y = 0; y < h; ++y) {
                const auto *src = layer.pixels.data() + (y * layer.height / h) * layer.width;
                auto *dst = color.data() + y * w;
                if (layer.width == w) {
                    for (int x = 0; x < w; ++x)
                        if (src[x] >> 24) dst[x] = src[x];
                } else {
                    for (int x = 0; x < w; ++x) {
                        const auto pixel = src[overlayColumns[x]];
                        if (pixel >> 24) dst[x] = pixel;
                    }
                }
            }
        }
        if (scene.sight) {
            const auto rect = scene.sightRect(w,h);
            for (int y = 0; y < rect.h; ++y)
                for (int x = 0; x < rect.w; ++x) {
                    auto pixel = scene.sight->pixels[y*rect.w+x];
                    if (pixel >> 24) color[(rect.y+y)*w+rect.x+x] = pixel;
                }
        }
        if (scene.damageFlash) {
            if (scene.lighting->indexed) {
                for (auto &pixel : color) pixel = damageColor(pixel);
            } else {
                for (int y = 0; y < h; y += 2)
                    for (int x = 1 - ((y / 2) & 1); x < w; x += 2)
                        color[y * w + x] = 0xffc60000u;
            }
        }
        SDL_Surface *target = SDL_GetWindowSurface(window);
        if (!target)
            throw std::runtime_error(SDL_GetError());
        auto rect = gameViewport(target->w, target->h);
        SDL_FillRect(target, nullptr, 0);
        if (SDL_BlitScaled(surface, nullptr, target, &rect) < 0 || SDL_UpdateWindowSurface(window) < 0)
            throw std::runtime_error(SDL_GetError());
        if (!capture.empty() && SDL_SaveBMP(surface, capture.c_str()) < 0)
            throw std::runtime_error(SDL_GetError());
    }
};
} // namespace
std::unique_ptr<Backend> software(SDL_Window *win, int width, int height) {
    if (width < 4 || height < 3 || width > 16384 || height > 16384)
        throw std::runtime_error("Invalid software render size");
    return std::make_unique<Software>(win, width, height);
}
