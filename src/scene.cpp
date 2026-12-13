#include "ticks.hpp"
#include "contact.hpp"
#include "scene.hpp"
#include "objects.hpp"
#include "gameplay.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace {
void quad(Material &mat, Vertex a, Vertex b, Vertex c, Vertex d) {
    a.horizontal = b.horizontal = c.horizontal = d.horizontal = (a.z == b.z && a.z == c.z && a.z == d.z);
    mat.triangles.insert(mat.triangles.end(), {a, b, c, a, c, d});
}
} // namespace

// Entering a level and restoring the player both copy the spawn pose.
// Moving from Z=0 would also leave a pending tick with the wrong height.
View spawnView(const smutard::World &world) {
    const int cell = int(world.spawnY) * world.width + int(world.spawnX);
    return {world.spawnX, world.spawnY, world.cells.at(cell).floor + world.eyeHeight,
            (world.spawnYawDegrees + 90.f) * .01745329252f, 0};
}

Scene makeScene(const smutard::World &world) {
    Scene scene{};
    // Uncovered pixels also enter the RD sprite blend as RGB565.
    scene.ceiling = world.light.indexed ? 0xff606878 : 0xff63697b;
    scene.floor = world.light.indexed ? 0xff302a26 : 0xff312c21;
    for (const auto &t : world.textures)
        scene.materials.push_back({t.width, t.height, t.pixels, {}, {}, t.scrollFlags});
    int fallback = int(scene.materials.size());
    scene.materials.push_back({1, 1, {0xff5d5147}, {}});
    scene.staticRows.resize(scene.materials.size());
    std::vector<StaticRow::Offset> totals(scene.materials.size());
    for (int row = 0; row < world.height; ++row)
        for (int col = 0; col < world.width; ++col) {
            const auto &cell = world.cells[row * world.width + col];
            if (cell.solid)
                continue;
            float x = float(col), y = float(row);
            auto surface = [&](int id, bool horizontal) -> Material & {
                auto &rows = scene.staticRows.at(id);
                auto &count = totals[id];
                if (rows.empty() || rows.back().y != row) {
                    rows.push_back({row,{}});
                    rows.back().offsets.fill(count);
                }
                ++count.faces;
                count.planes += horizontal;
                rows.back().offsets[col / StaticRow::block + 1] = count;
                return scene.materials[id];
            };
            auto plane = [&](float z, int id) {
                if (id < 0)
                    return;
                auto &m = surface(id, true);
                quad(m, {x, y, z, 0, 1}, {x + 1, y, z, 1, 1}, {x + 1, y + 1, z, 1, 0}, {x, y + 1, z, 0, 0});
            };
            plane(cell.floor, cell.floorTexture);
            plane(cell.ceiling, cell.ceilingTexture);
            auto side = [&](int dx, int dy, float ax, float ay, float bx, float by) {
                enum class Face { Solid, Lower, Upper };
                int nx = col + dx, ny = row + dy;
                auto wall = [&](float low, float high, int id, float pixelSize, Face face) {
                    if (high <= low || pixelSize <= 0)
                        return;
                    auto &m = surface(id < 0 ? fallback : id, false);
                    // The original divides the full face height by the texture scale
                    // before extending step geometry to overlap neighbouring cells.
                    int rows = int(std::lround((high - low) * world.cellSide)) /
                               std::max(1, int(std::lround(pixelSize * world.cellSide)));
                    float v = float(rows ? rows : m.height - 1) / m.height;
                    auto edge = [&](float p, int origin) {
                        if (face == Face::Solid)
                            return p;
                        return p + ((p == origin ? 0 : 2) - (face == Face::Lower ? 1 : 0)) / world.cellSide;
                    };
                    if (face != Face::Solid)
                        high += 1.f / world.cellSide;
                    float x1 = edge(ax, nx), y1 = edge(ay, ny), x2 = edge(bx, nx), y2 = edge(by, ny);
                    quad(m, {x1, y1, high, 1, 0}, {x2, y2, high, 0, 0}, {x2, y2, low, 0, v},
                         {x1, y1, low, 1, v});
                };
                if (nx < 0 || nx >= world.width || ny < 0 || ny >= world.height)
                    return;
                const auto &next = world.cells[ny * world.width + nx];
                if (next.solid)
                    wall(next.floor, next.ceiling,
                         dx ? next.wallTextureX : next.wallTexture, next.wallPixelSize, Face::Solid);
                wall(cell.floor, next.floor,
                     dx ? next.lowerTextureX : next.lowerTexture, next.terrainPixelSize, Face::Lower);
                wall(next.ceiling, cell.ceiling,
                     dx ? next.upperTextureX : next.upperTexture, next.terrainPixelSize, Face::Upper);
            };
            side(0, -1, x, y, x + 1, y);
            side(1, 0, x + 1, y, x + 1, y + 1);
            side(0, 1, x + 1, y + 1, x, y + 1);
            side(-1, 0, x, y + 1, x, y);
        }
    for (auto &rows : scene.staticRows)
        for (auto &row : rows)
            for (int i = 1; i <= StaticRow::columns; ++i)
                if (row.offsets[i].faces < row.offsets[i-1].faces)
                    row.offsets[i] = row.offsets[i-1];
    for (auto &material : scene.materials)
        if (!material.triangles.empty())
            material.opaqueWall = std::all_of(material.pixels.begin(), material.pixels.end(),
                                               [](auto pixel) { return (pixel >> 24) == 255; });
    scene.dynamicStart = scene.materials.size();
    scene.doorMaterials.resize(world.textures.size(), -1);
    for (const auto &door : world.doors.panels) {
        auto &id = scene.doorMaterials.at(door.texture);
        if (id >= 0)
            continue;
        id = int(scene.materials.size());
        const auto &t = world.textures[door.texture];
        scene.materials.push_back({t.width, t.height, t.pixels, {}});
    }
    scene.spriteStart = scene.materials.size();
    for (const auto &t : world.objects->frames)
        scene.materials.push_back({t.width, t.height, t.pixels, {}});
    scene.lighting = &world.light;
    scene.floors = &world.floors;
    if (world.light.indexed)
        for (auto &material : scene.materials)
            material.indices = world.light.indices(material.pixels);
    return scene;
}

int standingEye(const smutard::World &w, const View &v) {
    return int(std::lround(w.eyeHeight * w.cellSide)) - w.floors.heightOffset +
           v.bobHeight();
}

float supportingFloor(const smutard::World &w, const View &v) {
    return smutard::supportHeight(v.x, v.y, 170.f / w.cellSide, [&](float x, float y) {
        const int col = std::clamp(int(x), 0, w.width - 1);
        const int row = std::clamp(int(y), 0, w.height - 1);
        return w.cells[row * w.width + col].floor;
    });
}

bool floorActionActive(const smutard::World &w, const View &v) {
    const int eye = standingEye(w,v);
    const auto height = std::lround(v.z * w.cellSide);
    if (w.objects->raisingDead) {
        const int col = std::clamp(int(v.x), 0, w.width - 1);
        const int row = std::clamp(int(v.y), 0, w.height - 1);
        return height < std::lround(w.cells[row * w.width + col].floor * w.cellSide) + eye;
    }
    return height == std::lround(supportingFloor(w,v) * w.cellSide) + eye / 4;
}

static void moveWithSupport(const smutard::World &w, View &v, float forward, float right, float seconds,
                            const smutard::Gameplay *game, int previousEye, bool current = false) {
    if (seconds > 0 && !v.tickStart) v.tickStart = View::Position{v.x,v.y,v.z};
    if (!current && forward != 0)
        v.walking = true;
    float dx = std::cos(v.yaw) * forward + std::sin(v.yaw) * right;
    float dy = std::sin(v.yaw) * forward - std::cos(v.yaw) * right;
    const float radius = w.doors.playerRadius;
    const int contactHeight = int(std::lround(v.z * w.cellSide));
    const int fullEye = standingEye(w,v);
    float floor = supportingFloor(w,v);
    // Respawn copies the normal spawn Z even if the portal saved a much
    // lower eye. Apply the contact ceiling only while settling from that
    // mismatch. Comparing against a neighboring lower floor blocks drops.
    const bool aboveContact = 2*fullEye < int(std::lround(w.eyeHeight*w.cellSide)) &&
                              contactHeight > int(std::lround(floor*w.cellSide)) + 2*fullEye;
    auto support = [&](float x, float y, float &floor) {
        floor = -std::numeric_limits<float>::infinity();
        for (float ox : {-radius, radius})
            for (float oy : {-radius, radius}) {
                if (x + ox < 0 || y + oy < 0 || x + ox >= w.width || y + oy >= w.height)
                    return false;
                const int cell = int(y + oy) * w.width + int(x + ox);
                // The native mover temporarily clears only its own cell.
                if (game && cell != int(v.y)*w.width+int(v.x) &&
                    !game->movingLayerAllows(cell,contactHeight))
                    return false;
                const auto &c = w.cells[cell];
                if (game && game->tracksItemCell(cell)) {
                    if (!game->stationaryLayerAllows(w,cell,contactHeight)) return false;
                } else if (c.sightDoor >= 0 && !w.doors.replaced(cell) &&
                           !w.doors.states[c.sightDoor].admitsHeight(contactHeight,c.sightHeight)) {
                    return false;
                }
                if (aboveContact && contactHeight > int(std::lround(c.floor*w.cellSide)) + 2*fullEye)
                    return false;
                if (c.solid && !c.passableWall)
                    return false;
                floor = std::max(floor, c.floor);
            }
        return true;
    };
    const float probe = 160.f / w.cellSide;
    auto eyeAt = [&](float cx, float cy) {
        // VA 0x41eed0 / 0x410aec use each tile's own clearance. The
        // footprint for the head is narrower than the 170-unit floor probe.
        auto tile = [&](float x, float y) -> const smutard::Cell & {
            return w.cells[std::clamp(int(y),0,w.height-1)*w.width + std::clamp(int(x),0,w.width-1)];
        };
        auto low = [&](const smutard::Cell &c) {
            return (c.ceiling - c.floor) * w.cellSide < fullEye + 110;
        };
        const auto &centre = tile(cx,cy);
        if (low(centre)) return fullEye/4;
        bool submerged = centre.terrainType == 12;
        for (float ox : {-probe, probe})
            for (float oy : {-probe, probe}) {
                const auto &c = tile(cx+ox,cy+oy);
                if (low(c)) return fullEye/4;
                submerged &= c.terrainType == 12;
            }
        return submerged ? fullEye/4 : fullEye;
    };
    const int supportedEye = eyeAt(v.x,v.y);
    const float before = floor + supportedEye / w.cellSide;
    // Contact uses Z from the preceding substep, including a low passage
    // or a rising walk phase. Apply the new eye height after moving.
    const int side = int(w.cellSide);
    const int extent = int(std::lround(radius * side));
    auto fits = [&](float x, float y) {
        float nextFloor;
        x /= side;
        y /= side;
        return !w.doors.blocks(x,y,radius) && support(x,y,nextFloor) &&
               (nextFloor <= floor || nextFloor < v.z);
    };
    // Preserve fractional SDL movement between contacts. The original
    // edge correction leaves one world unit before the next cell.
    const auto [nx,ny] = smutard::resolveContact(v.x*side,v.y*side,dx*side,dy*side,side,extent,fits);
    // 0x412ab5 / 0x417c79 commit both corrected coordinates directly.
    // Retesting the edge can trap the player inside a raised corner.
    v.x = nx/side;
    v.y = ny/side;
    floor = supportingFloor(w,v);
    const int eye = eyeAt(v.x,v.y);
    if (eye != fullEye) previousEye /= 4;
    // A downward walk step follows the supporting floor immediately.
    // Avoid applying that displacement a second time during a fall.
    if (previousEye > eye && std::lround((v.z - floor) * w.cellSide) == previousEye)
        v.z = floor + eye / w.cellSide;
    // When leaving higher support the first native substep falls the full
    // 75 units. The next substep can settle on the new support.
    const float after = floor + eye / w.cellSide;
    // Current displacement invokes an additional support probe. In RD
    // this can happen while still falling (0x412816 / 0x4114b5).
    const float fall = current ? 75.f : seconds * 225.f / .055f;
    const float falling = v.z - fall / w.cellSide;
    v.z = after < before && seconds <= .055f/3 ? falling : std::max(after,falling);
    v.movementTime += seconds;
}

void movePlayer(const smutard::World &w, View &v, float forward, float right, float seconds,
                const smutard::Gameplay *game) {
    moveWithSupport(w,v,forward,right,seconds,game,0);
}

void updateFloor(smutard::World &w, View &v, float seconds, const smutard::Gameplay *game, bool stepped) {
    // Standalone movement simulations have no world timer loop.
    const int ticks = updatePlayerFloor(w,v,seconds,game,stepped);
    for (int i = 0; i < ticks; ++i) w.floors.advanceSurface(w.objects->raisingDead);
}

int updatePlayerFloor(smutard::World &w, View &v, float seconds, const smutard::Gameplay *game, bool stepped) {
    auto &state = w.floors;
    const float restingTime = std::max(0.f, seconds - v.movementTime);
    if (!stepped && restingTime > 0)
        movePlayer(w, v, 0, 0, restingTime, game);
    v.movementTime = 0;
    state.pickupCell = -1;
    const int ticks = smutard::advanceTicks(state.playerClock, seconds * 1000.);
    for (int i = 0; i < ticks; ++i) {
        // The player callback captures the entry height before applying
        // this tick's walk command (0x421269 / 0x412ed2).
        // The native player tests immersion before the movement callback
        // changes eye height, even on the tick that lands in the water.
        auto sample = v;
        if (v.tickStart) {
            sample.x = v.tickStart->x;
            sample.y = v.tickStart->y;
            sample.z = v.tickStart->z;
            v.tickStart.reset();
        }
        state.actionActive = floorActionActive(w,sample);
        const int beforeStep = standingEye(w,v);
        const bool stepping = v.walking && !state.teleporting();
        if (stepping)
            v.stepPhase = (v.stepPhase + 1) % 16;
        v.walking = false;
        state.pickupCell = int(sample.y) * w.width + int(sample.x);
        const auto &cell = w.cells.at(state.pickupCell);
        if (state.target >= 0) {
            const int standing = standingEye(w,v) + state.heightOffset;
            const int limit = standing - state.entryEye / 4;
            state.heightOffset += 16;
            // The native support check applies the new eye height on this tick.
            // A zero-time move below can lift the camera but cannot lower it.
            v.z -= 16.f / w.cellSide;
            if (state.heightOffset > limit) {
                state.heightOffset = limit;
                state.rising = true;
                v.x = state.target % w.width + .5f;
                v.y = state.target / w.width + .5f;
                const auto &source = w.cells[state.portalSource];
                state.activatedPortal = source.symbol;
                if (source.value == -2) w.light.edge = w.light.step = 30000;
                v.z = w.cells[state.target].floor + (state.entryEye / 4) / w.cellSide;
                state.previous = w.cells[state.target].symbol;
                state.target = -1;
            }
        } else if (state.rising) {
            state.heightOffset -= 16;
            // The threshold is the truncated quarter shifted back by two.
            if (standingEye(w,v) > (state.entryEye / 4) * 4) {
                state.heightOffset = 0;
                v.stepBias += state.entryEye - standingEye(w,v);
                state.rising = false;
            }
        } else if (cell.terrainType == 13 && cell.value < 0 && state.previous != cell.symbol) {
            state.entryEye = beforeStep;
            state.target = state.destinations.at(cell.action);
            state.portalSource = state.pickupCell;
            state.previous = cell.symbol;
        } else {
            state.previous = cell.symbol;
        }
        moveWithSupport(w,v,0,0,0,game,stepping ? beforeStep : 0);
        if (cell.terrainType == 12 && (cell.action == 100 || cell.action == 102) &&
            state.actionActive) {
            const float distance = (cell.value / 24) / w.cellSide;
            const float fx = cell.action == 100 ? distance : 0;
            const float fy = cell.action == 102 ? distance : 0;
            // Water displacement does not issue a forward walk command.
            moveWithSupport(w, v, std::cos(v.yaw)*fx + std::sin(v.yaw)*fy,
                            std::sin(v.yaw)*fx - std::cos(v.yaw)*fy, 0, game, 0, true);
        }
    }
    return ticks;
}

void Scene::sortBillboards() {
    if (!hasBlends) return;
    // The originals use a halving gap and swap only strictly smaller keys.
    for (size_t gap=billboards.size()/2; gap; gap/=2)
        for (size_t i=gap; i<billboards.size(); ++i)
            for (size_t j=i; j>=gap && billboards[j-gap].sortDepth<billboards[j].sortDepth; j-=gap)
                std::swap(billboards[j-gap],billboards[j]);
}

void beginSprites(Scene &scene) {
    scene.billboards.clear();
    scene.hasBlends = false;
    for (size_t i = scene.dynamicStart; i < scene.materials.size(); ++i)
        scene.materials[i].triangles.clear();
}

void addBillboard(Scene &scene, const View &view, int height, int frame, float x, float y, float bottom, float scale, bool blend) {
    if (frame < 0 || height < 2) return;
    auto &material = scene.materials.at(scene.spriteStart + frame);
    const int width = height * 4 / 3;
    const float units = scene.lighting->cellSide;
    const float cs = std::cos(view.yaw), sn = std::sin(view.yaw);
    // The PE camera tables are indexed by yaw minus 90 degrees. Recover
    // integer headings from float radians without quantizing mouse movement.
    double heading = std::fmod(view.yaw * (180. / 3.14159265359) + 270., 360.);
    if (heading < 0) heading += 360.;
    if (std::abs(heading-std::round(heading)) < .0001) heading = std::round(heading);
    const double radians = heading * (3.14159265359 / 180.);
    const int sine = int(std::sin(radians) * 32768);
    const int cosine = int(std::cos(radians) * 32768);
    const int dx = int(std::lround(x * units) - std::lround(view.x * units));
    const int dy = int(std::lround(y * units) - std::lround(view.y * units));
    const int forward = int(std::floor((double(dy)*cosine - double(dx)*sine) / 32768.));
    if (forward <= 128) return;

    // Original billboard constructors divide the Q15 focal length by depth once,
    // then shift each projected edge separately (including negative coordinates).
    const int side = int(std::floor((double(dx)*cosine + double(dy)*sine) / 32768.));
    const int down = int(std::lround(view.z * units) - std::lround(bottom * units));
    const int half = int(std::lround(material.width * scale * units)) / 2;
    const int tall = int(std::lround(material.height * scale * units));
    const int focus = int(width * (4096.f / 320.f)) * 1024;
    const int factor = int(focus * scene.scale) / forward;
    auto project = [factor](int offset) { return int(std::floor(double(offset) * factor / 32768.)); };
    const int left = project(side - half), right = project(side + half);
    const int top = project(down - tall), low = project(down);
    if (left == right || top == low) return;

    const int mx = int((1.f-scene.scale)*width/4), my = int((1.f-scene.scale)*height/2);
    const int cx = width/2-1, cy = height/2-1 + scene.horizonOffset(view.horizon);
    // Both PE column loops require left < right after clipping the right edge.
    if (cx+left >= width-mx-1 || cx+right < mx || cy+low <= my || cy+top >= height-my-1) return;

    // Native billboards keep the projected size but subtract 50 from vertex
    // depth. Stay one unit inside the SDL renderers' near clipping plane.
    const int spriteDepth = forward - 50;
    const auto &light = *scene.lighting;
    const int level = light.level(spriteDepth / units);
    // The RGB565 sprite column routine skips completely dark sprites.
    if (!light.indexed && level == 0) return;
    const float depth = std::max(129,spriteDepth) / units;
    scene.hasBlends |= blend;
    scene.billboards.push_back({scene.spriteStart+frame, material.triangles.size(),
                                std::max(0,forward-half/2), blend,
                                {cx+left,cy+top,right-left,low-top},depth});
    const float pixel = depth / (width * .4f * scene.scale);
    auto corner = [&](int sx, int sy, float u, float v) -> Vertex {
        const float lateral = (sx - 1) * pixel;
        return {view.x + depth * cs + lateral * sn, view.y + depth * sn - lateral * cs,
                view.z - (sy - 1) * pixel, u, v, 0, float(level)};
    };
    quad(material, corner(left,top,0,0), corner(right,top,1,0),
         corner(right,low,1,1), corner(left,low,0,1));
}

void addActors(Scene &scene, const View &camera, int outputHeight, const smutard::World &world,
               const smutard::Gameplay &game) {
    std::vector<smutard::Gameplay::CellPose> scratch;
    for (const auto &pose : game.posesForView(world,camera,scratch)) {
        const auto &item = game.actors[pose.actor];
        addBillboard(scene,camera,outputHeight,pose.frame,pose.x,pose.y,pose.baseZ,
                     item.unitsPerPixel,(item.sightFlags & 1) != 0);
    }
    // Projectiles and impacts occupy the same slots. The native scan visits
    // them after the cell layers, in symbol order, including reused slots.
    const auto &slots = game.flightSlots();
    const auto count = std::min(slots.size(),world.objects->visibleFlightCapacity());
    for (std::size_t i = 0; i < count; ++i) {
        const auto id = slots[i];
        if (!id) continue;
        auto shot = std::find_if(game.shots.begin(),game.shots.end(),
                                 [id](const auto &p){ return p.flightId == id; });
        if (shot != game.shots.end()) {
            const auto &type = world.objects->projectiles.at(shot->type);
            if (type.clip >= 0)
                addBillboard(scene,camera,outputHeight,shot->frame(*world.objects,camera),
                             shot->x,shot->y,shot->z,type.pixelSize);
            continue;
        }
        auto hit = std::find_if(game.impacts.begin(),game.impacts.end(),
                                [id](const auto &p){ return p.flightId == id; });
        if (hit != game.impacts.end())
            addBillboard(scene,camera,outputHeight,hit->frame,hit->x,hit->y,hit->z,hit->pixelSize);
    }
}

void updateHand(Scene &scene, const smutard::ObjectSet &set, int height, int frame, int shift, bool offsets) {
    if (frame == scene.handFrame && height == scene.handHeight && shift == scene.handShift &&
        offsets == scene.handOffsets) return;
    scene.handOffsets = offsets;
    scene.handFrame = frame;
    scene.handHeight = height;
    scene.handShift = shift;
    ++scene.handRevision;
    auto &out = scene.hand;
    out.pixels.clear();
    if (frame < 0 || height < 2) return;
    const auto &src = set.frames.at(frame);
    const auto offset = offsets ? set.frameOffsets.at(frame) : std::array<int,2>{};
    const int width = height * 4 / 3;
    const float unit = set.raisingDead ? .5f : 1.f;
    const float sy = height == 240 ? 1.f : height == 480 ? 2.f : height / 200.f;
    const int w = int(int(src.width * (width / 320.f) * unit) * scene.scale);
    const int h = int(int(src.height * sy * unit) * scene.scale);
    if (w < 2 || h < 2) return;
    const int mx = int((1 - scene.scale) * width / 4);
    const int my = height / 2 - int(height / 2 * scene.scale);
    const int x = ((width - 1 - w) >> 1) + (width - 1) / 4 + offset[0];
    const int y = height - my - 1 - ((h - 2) >> shift) + offset[1];
    // Clip only the destination. Keep the original inclusive Q16 sampling grid.
    const int left = std::max(mx,x), top = std::max(my,y);
    out.width = std::min(width-mx,x+w) - left;
    out.height = std::min(height-my,y+h) - top;
    if (out.width <= 0 || out.height <= 0) return;
    scene.handRect = {left,top,out.width,out.height};
    out.pixels.resize(std::size_t(out.width) * out.height);
    const auto dx = (std::int64_t(src.width-1) << 16) / (w-1);
    const auto dy = (std::int64_t(src.height-1) << 16) / (h-1);
    for (int j = 0; j < out.height; ++j) {
        const auto row = ((top-y+j)*dy >> 16) * src.width;
        for (int i = 0; i < out.width; ++i)
            out.pixels[j*out.width+i] = src.pixels[row + ((left-x+i)*dx >> 16)];
    }
}
void addDoors(Scene &scene, const smutard::World &world) {
    for (const auto &d : world.doors.faces()) {
        auto &material = scene.materials.at(scene.doorMaterials.at(d.texture));
        const auto shift = d.sourceOffset(material.width, material.height, !world.light.indexed);
        const float u = float(shift[0]) / material.width, v = float(shift[1]) / material.height;
        quad(material, {d.x0, d.y0, d.top, u, v}, {d.x1, d.y1, d.top, u+1, v},
             {d.x1, d.y1, d.bottom, u+1, v+1}, {d.x0, d.y0, d.bottom, u, v+1});
        // Doors keep their projected size but are tested closer than their physical plane.
        const float bias = (world.light.indexed ? 100.f : 250.f) / world.cellSide;
        for (auto it = material.triangles.end()-6; it != material.triangles.end(); ++it)
            it->horizontal = -bias;
    }
}
