#include "render.hpp"
#include "static_geometry.hpp"
#include "frame_stages.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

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
#ifdef _WIN32
    // Keep the window framebuffer alive across menu, level and resolution
    // changes. Replacing a fullscreen swap chain can leave the last menu
    // image on screen even while the next level runs.
    static bool syncDesktop() {
        using Flush = HRESULT (WINAPI *)();
        static const auto flush = []() -> Flush {
            const auto dll = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            return dll ? reinterpret_cast<Flush>(GetProcAddress(dll, "DwmFlush")) : nullptr;
        }();
        return flush && SUCCEEDED(flush());
    }
#else
    bool triedPresenter = false;
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> presenter{nullptr, SDL_DestroyRenderer};
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> frame{nullptr, SDL_DestroyTexture};

#endif
    void present() {
        SMUTARD_STAGE(present);
#ifndef _WIN32
        // On resize the previous backend owns this window until our first draw.
        // Only presentation uses SDL's accelerated path. Rasterization stays on CPU.
        if (!triedPresenter && SDL_strcmp(SDL_GetCurrentVideoDriver(), "dummy") != 0) {
            triedPresenter = true;
            presenter.reset(SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC));
            if (presenter)
                frame.reset(SDL_CreateTexture(presenter.get(), SDL_PIXELFORMAT_ARGB8888,
                                              SDL_TEXTUREACCESS_STREAMING, w, h));
            SDL_RendererInfo info{};
            if (frame && SDL_GetRendererInfo(presenter.get(), &info) == 0 &&
                (info.flags & SDL_RENDERER_PRESENTVSYNC)) {
                vsync = true;
                SDL_SetTextureBlendMode(frame.get(), SDL_BLENDMODE_NONE);
            } else {
                frame.reset();
                presenter.reset();
                SDL_Log("No accelerated VSync presenter, using window surface");
            }
        }
        if (vsync) {
            auto *r = presenter.get();
            int width, height;
            if (SDL_GetRendererOutputSize(r, &width, &height) < 0 ||
                SDL_UpdateTexture(frame.get(), nullptr, color.data(), w * 4) < 0 || SDL_RenderClear(r) < 0)
                throw std::runtime_error(SDL_GetError());
            auto rect = gameViewport(width, height);
            if (SDL_RenderCopy(r, frame.get(), nullptr, &rect) < 0)
                throw std::runtime_error(SDL_GetError());
            SMUTARD_STAGE(sync);
            SDL_RenderPresent(r);
            return;
        }
#endif
        SDL_Surface *target = SDL_GetWindowSurface(window);
        if (!target)
            throw std::runtime_error(SDL_GetError());
        auto rect = gameViewport(target->w, target->h);
        SDL_FillRect(target, nullptr, 0);
        if (SDL_BlitScaled(surface, nullptr, target, &rect) < 0 || SDL_UpdateWindowSurface(window) < 0)
            throw std::runtime_error(SDL_GetError());
#ifdef _WIN32
        SMUTARD_STAGE(sync);
        vsync = SDL_strcmp(SDL_GetCurrentVideoDriver(), "windows") == 0 && syncDesktop();
#endif
    }
    // The overlay revision changes only when the HUD or menu is rebuilt.
    // Store destination spans, so transparent areas cost nothing on reuse.
    struct Run { int start, length; };
    std::vector<Run> runs;
    std::vector<std::uint32_t> scaled;
    std::vector<int> sourceColumns;
    const smutard::Texture *cachedOverlay = nullptr;
    unsigned cachedRevision = 0;
    void drawOverlay(const Scene &scene) {
        const auto &layer = *scene.overlay;
        const bool scale = layer.width != w || layer.height != h;
        if (scene.overlay != cachedOverlay || scene.overlayRevision != cachedRevision) {
            runs.clear();
            if (scale) {
                scaled.resize(w * h);
                sourceColumns.resize(w);
                for (int x = 0; x < w; ++x) sourceColumns[x] = x * layer.width / w;
                for (int y = 0; y < h; ++y) {
                    const auto *src = layer.pixels.data() + (y * layer.height / h) * layer.width;
                    for (int x = 0; x < w; ++x)
                        scaled[y*w+x] = src[sourceColumns[x]];
                }
            }
            const auto &pixels = scale ? scaled : layer.pixels;
            if (scene.opaqueOverlay) {
                runs.push_back({0,w*h});
            } else {
                for (int i = 0; i < w*h;) {
                    while (i < w*h && !(pixels[i] >> 24)) ++i;
                    const int start = i;
                    while (i < w*h && (pixels[i] >> 24)) ++i;
                    if (i > start) runs.push_back({start,i-start});
                }
            }
            cachedOverlay = scene.overlay;
            cachedRevision = scene.overlayRevision;
        }
        const auto &pixels = scale ? scaled : layer.pixels;
        for (auto run : runs)
            std::copy_n(pixels.data()+run.start, run.length, color.data()+run.start);
    }
    int marginX = 0, marginY = 0;
    using Camera = smutard::Projection;
    smutard::PlaneRows rows;
    smutard::VisibleGeometry visible;
    void plane(const smutard::Lighting &light, const Material &m, const Vertex *quad, const Camera &camera,
               const std::array<float, 2> &scroll) {
        const int size = m.width, shift = size == 64 ? 6 : size == 128 ? 7 : 8;
        const int sx = int(std::lround(scroll[0] * size)), sy = int(std::lround(scroll[1] * size));
        camera.projectPlane(rows, light, m, quad, w, h, marginX, marginY,
            [&](int left, int right, int y, float inv, int level, int u, int v, int du, int dv, int extend) {
            // Preserve ties with walls, but avoid breaking a batch for a culled tile.
            if (!columns.empty()) flushWalls(light);
            SMUTARD_STAGE(planes);
#ifdef SMUTARD_PROFILE_GL
            if (smutard::frameStages.active) smutard::frameStages.planePixels += (right - left + 1) * (extend ? 2 : 1);
#endif
            // The fast inner loop advances two packed coordinates with one add.
            auto pack = [shift](int x, int y) {
                return (std::uint32_t(x >> shift) << 16) | std::uint16_t(y >> shift);
            };
            auto uv = pack(u, v), delta = pack(du, dv);
            const bool packed = light.indexed || level == 32;
            for (int x = left; x <= right; ++x, uv += delta, u += du, v += dv) {
                const int dest = y * w + x;
                const int end = dest + w * extend;
                const bool visible = inv > depth[dest];
                const bool border = extend && inv > depth[end];
#ifdef SMUTARD_COUNT_WRITES
                smutard::frameStages.planeRejected += int(!visible) + int(extend && !border);
#endif
                if (!visible && !border)
                    continue;
                const int tx = packed ? int(uv >> (32 - shift)) : u >> 16;
                const int ty = packed ? int(uv >> (16 - shift)) : v >> 16;
                const int src = ((ty + sy) & (size - 1)) * size + ((tx + sx) & (size - 1));
                const auto pixel = m.pixels[src];
                if (!(pixel >> 24))
                    continue;
                const auto index = light.indexed ? m.indices[src] : 0;
                // A wall may cover the source row but leave the one-pixel
                // viewport extension exposed. Depth-test both independently.
                const auto shaded = light.shade(pixel, index, level);
                auto write = [&](int at) {
#ifdef SMUTARD_COUNT_WRITES
                    smutard::frameStages.recordWrite(depth[at]);
#endif
                    color[at] = shaded;
                    depth[at] = inv;
                    if (!indices.empty())
                        indices[at] = light.shadeIndices[level * 256 + index];
                };
                if (visible) write(dest);
                if (border) write(end);
            }
        });
        SMUTARD_STAGE(geometry);
    }

    struct Cover { float inv; int first, last; };
    struct Column {
        const Material *material;
        std::int64_t dv;
        float inv;
        int x, top, start, end, tx, sy, level;
    };
    std::vector<Cover> cover = std::vector<Cover>(w);
    std::vector<Column> columns;

    template<bool opaque>
    void paintColumn(const smutard::Lighting &light, const Column &c, int start, int end, bool panel = false) {
#ifdef SMUTARD_PROFILE_GL
        if (smutard::frameStages.active) smutard::frameStages.wallPixels += end - start + 1;
#endif
        const auto &m = *c.material;
        const int x = c.x, top = c.top, tx = c.tx, sy = c.sy, level = c.level;
        const auto inv = c.inv;
        const auto dv = c.dv;
        const int mask = m.height - 1;
        const bool powerOfTwo = opaque && !(m.height & mask);
        for (int y = start; y <= end; ++y) {
            const int dest = y * w + x;
            if (inv <= depth[dest]) {
#ifdef SMUTARD_COUNT_WRITES
                ++smutard::frameStages.wallRejected;
#endif
                continue;
            }
            const int v = int((dv * (y - top) + 32768) >> 16) + sy;
            if (panel && (v < 0 || v >= m.height)) continue;
            const int ty = powerOfTwo ? (v & mask) : (panel ? v : (v + m.height) % m.height);
            const int src = ty * m.width + tx;
            const auto pixel = m.pixels[src];
            if (!opaque && !(pixel >> 24))
                continue;
            const auto index = light.indexed ? m.indices[src] : 0;
#ifdef SMUTARD_COUNT_WRITES
            smutard::frameStages.recordWrite(depth[dest]);
#endif
            color[dest] = opaque && light.indexed ? light.lut[level * 256 + index]
                                                   : light.shade(pixel, index, level);
            if (!indices.empty())
                indices[dest] = light.shadeIndices[level * 256 + index];
            depth[dest] = inv;
        }
    }

    // Only opaque static faces enter the queue. The nearest interval can
    // hide parts of earlier faces too. Keep equal depths in submission order.
    void flushWalls(const smutard::Lighting &light) {
        if (columns.empty()) return;
        SMUTARD_STAGE(walls);
        for (const auto &c : columns) {
            const auto &front = cover[c.x];
            if (front.inv > c.inv && front.last >= c.start && front.first <= c.end) {
                if (c.start < front.first) paintColumn<true>(light, c, c.start, front.first - 1);
                if (c.end > front.last) paintColumn<true>(light, c, front.last + 1, c.end);
            } else {
                paintColumn<true>(light, c, c.start, c.end);
            }
        }
        columns.clear();
        SMUTARD_STAGE(geometry);
    }

    void wall(const smutard::Lighting &light, const Material &m, const Vertex *quad, const Camera &camera,
              const std::array<float, 2> &scroll) {
        using Wide = std::int64_t;
        const int units = camera.units;
        const bool panel = quad->horizontal < 0;
        const auto face = camera.projectWall(m,quad,w,marginX,scroll);
        if (!face) return;
        bool batch = !panel && m.opaqueWall;
#ifdef SMUTARD_PROFILE_GL
        if (smutard::immediateWalls) batch = false;
#endif
        // Each face adds at most one screen width. Bound temporary storage
        // even in long corridors. Earlier coverage remains valid after a flush.
        if (!batch || columns.size() > size_t(w) * 7) flushWalls(light);
        SMUTARD_STAGE(walls);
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
            // Adjacent faces can overlap by two columns. Interpolating a
            // constant depth perturbs the penultimate column by one ULP
            // and lets the next face replace it despite being coplanar.
            const float inv = (a.z == b.z || j == 0 || j == span)
                ? float(units) / (j == span ? b.z : a.z)
                : (float(units) / a.z * (span - j) + float(units) / b.z * j) / span;
            const Wide dv = Wide(lastV) * 65536 / (bottom - top);
            const int end = std::min(h - marginY - 1, bottom);
            const int start = std::max(marginY, top);
            const Column c{&m, dv, inv, x, top, start, end, tx, sy, level};
            if (!batch) {
                paintColumn<false>(light, c, start, end, panel);
                continue;
            }
            auto &front = cover[x];
            if (inv > front.inv) front = {inv, start, end};
            else if (inv < front.inv && front.first <= start && front.last >= end) continue;
            columns.push_back(c);
        }
        SMUTARD_STAGE(geometry);
    }

    void triangle(const smutard::Lighting &light, const Vertex &surface, const Material &m, const Screen &a,
                  const Screen &b, const Screen &c) {
        float area = edge(a, b, c.x, c.y);
        if (std::abs(area) < 0.001f)
            return;
        flushWalls(light);
        SMUTARD_STAGE(triangles);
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
        SMUTARD_STAGE(geometry);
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
#ifdef _WIN32
        SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
#endif
        surface = SDL_CreateRGBSurfaceWithFormatFrom(color.data(), w, h, 32, w * 4, SDL_PIXELFORMAT_ARGB8888);
        if (!surface)
            throw std::runtime_error(SDL_GetError());
    }
    ~Software() override { SDL_FreeSurface(surface); }
    int height() const override { return h; }
    void drawWorld(const Scene &scene, const View &view) {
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
        SMUTARD_STAGE(geometry);
        const auto camera = Camera::from(scene,view,w,h);
        visible.project(camera, w);
        std::fill(cover.begin(), cover.end(), Cover{});
        const auto limit = scene.billboards.empty() ? scene.materials.size() : scene.spriteStart;
        for (size_t id = 0; id < limit; ++id) {
            const auto &m = scene.materials[id];
            if (m.triangles.empty()) continue;
            const auto offset = m.scroll(scene.floors->surfaceFrame, !scene.lighting->indexed);
            for (auto range : visible.select(scene, id, m.triangles.size(), smutard::VisibleGeometry::List::Vertices)) {
                for (size_t i = range.first; i < range.end; i += 3) {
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
        }
        flushWalls(*scene.lighting);
        SMUTARD_STAGE(sprites);
        if (!scene.billboards.empty())
            spriteDepth.assign((scene.lighting->indexed?(w+1)/2:w)*((h+1)/2),0.f);
        for (const auto &b : scene.billboards) billboard(scene,b);
        SMUTARD_STAGE(overlay);
        if (!scene.hand.pixels.empty()) {
            const auto &r = scene.handRect;
            for (int y = 0; y < r.h; ++y)
                for (int x = 0; x < r.w; ++x) {
                    const auto pixel = scene.hand.pixels[y*r.w+x];
                    if (pixel >> 24) color[(r.y+y)*w+r.x+x] = pixel;
                }
        }
    }
    void draw(const Scene &scene, const View &view, const std::string &capture) override {
        if (!scene.opaqueOverlay) drawWorld(scene, view);
        SMUTARD_STAGE(overlay);
        if (scene.overlay) drawOverlay(scene);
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
        if (scene.fps && scene.fps->width + 4 <= w && scene.fps->height + 4 <= h) {
            const auto &fps = *scene.fps;
            for (int y = 0; y < fps.height; ++y)
                std::copy_n(fps.pixels.data() + y * fps.width, fps.width,
                            color.data() + (y + 4) * w + w - fps.width - 4);
        }
#ifdef SMUTARD_PROFILE_GL
        if (!SDL_getenv("SMUTARD_RASTER_ONLY"))
#endif
            present();
        if ((!capture.empty() || captureRGB) && saveCapture(surface, capture, captureRGB) < 0)
            throw std::runtime_error(SDL_GetError());
    }
};
} // namespace
std::unique_ptr<Backend> software(SDL_Window *win, int width, int height) {
    if (width < 4 || height < 3 || width > 16384 || height > 16384)
        throw std::runtime_error("Invalid software render size");
    return std::make_unique<Software>(win, width, height);
}
