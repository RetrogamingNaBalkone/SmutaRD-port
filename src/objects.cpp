#include "lighting.hpp"
#include "objects.hpp"
#include <algorithm>
#include <map>
#include <sstream>
#include <stdexcept>

namespace smutard {
namespace {
using Bytes = std::string_view;

std::uint32_t readLE(Bytes source, std::size_t offset, std::size_t length) {
    if (offset > source.size() || length > source.size() - offset)
        throw std::runtime_error("Truncated object graphic");
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < length; ++i)
        value |= std::uint32_t(static_cast<unsigned char>(source[offset + i])) << (8 * i);
    return value;
}

struct Definition {
    int type = 0, flags = 0, scale = 0, z = 0, action = 0, value = 0, heading = 0, weaponId = 0,
        triggerFrame = 0;
    int health = 0, speed = 0, damage = 0;
    int patrolTicks = 0;
    unsigned char drop = 0;
    int range = 0, burst = 0, reload = 0, shot = 0, muzzle = 0, attackFrame = 0;
    std::string sprite, flic, sound, attack, death, attackSound, deathSound, actorImpact, wallImpact, message;
};

int loadClip(ObjectSet &out, Bytes bytes, bool sequence, bool rd, Bytes palette) {
    SpriteClip clip;
    clip.firstFrame = int(out.frames.size());
    clip.count = sequence ? int(readLE(bytes, 4, 2)) : 1;
    clip.angleStep = sequence ? int(readLE(bytes, 0, 2)) : 0;
    clip.framesPerDirection = sequence ? int(readLE(bytes, 2, 2)) : 1;
    std::size_t pos = sequence ? 12 + 10 * std::size_t(clip.count) : 0;
    if (clip.count <= 0 || clip.framesPerDirection <= 0 || clip.framesPerDirection > clip.count ||
        pos > bytes.size())
        throw std::runtime_error("Invalid object frame table");
    for (int i = 0; i < clip.count; ++i) {
        Texture texture;
        texture.width = int(readLE(bytes, pos, 2));
        texture.height = int(readLE(bytes, pos + 2, 2));
        const auto size = readLE(bytes, pos + 10, 4);
        const auto count = std::size_t(texture.width) * texture.height;
        if (texture.width < 1 || texture.height < 1 || texture.width > 4096 || texture.height > 4096 ||
            size != count * (rd ? 2 : 1) || bytes.size() - pos < 18 || size > bytes.size() - pos - 18)
            throw std::runtime_error("Invalid object sprite size");
        pos += 18;
        texture.pixels.resize(count);
        for (std::size_t j = 0; j < count; ++j) {
            const unsigned v =
                rd ? readLE(bytes, pos + 2 * j, 2) : static_cast<unsigned char>(bytes[pos + j]);
            if (v == 0)
                continue;
            unsigned r, g, b;
            if (rd) {
                r = expand5(v >> 11);
                g = expand6((v >> 5) & 63);
                b = expand5(v & 31);
            } else {
                r = 4 * readLE(palette, v * 3, 1);
                g = 4 * readLE(palette, v * 3 + 1, 1);
                b = 4 * readLE(palette, v * 3 + 2, 1);
            }
            texture.pixels[j] = 0xff000000u | r << 16 | g << 8 | b;
        }
        pos += size;
        out.frames.push_back(std::move(texture));
        const auto offset = [&](int field) {
            return sequence ? int(std::int16_t(readLE(bytes, field + 10 * i, 2))) : 0;
        };
        out.frameOffsets.push_back({offset(14), offset(16)});
        out.durationMs.push_back(sequence ? int(readLE(bytes, 12 + 10 * i, 2)) : 0);
    }
    out.clips.push_back(clip);
    return int(out.clips.size()) - 1;
}

std::string strip(const std::string &field) {
    const auto a = field.find_first_not_of(" \t");
    if (a == std::string::npos)
        return {};
    return field.substr(a, field.find_last_not_of(" \t") - a + 1);
}

std::string upper(std::string name) {
    for (auto &ch : name)
        if (ch >= 'a' && ch <= 'z')
            ch -= 'a' - 'A';
    return name;
}
} // namespace

std::shared_ptr<ObjectSet> loadObjects(const World &world, Bytes level, bool rd, Bytes palette,
                                       const std::function<Bytes(const std::string &)> &resource) {
    auto out = std::make_shared<ObjectSet>();
    std::array<Definition, 256> definitions{};
    std::vector<std::string> rows, floorRows;
    out->raisingDead = rd;
    // The RD loader appends the built-in '_' definition at end of file.
    if (rd) out->reservedSymbols.set(' ');
    int side = 0;
    std::string section, sprite, flic, sound, line;
    std::istringstream input{std::string(level)};
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty() || line[0] == '#')
            continue;
        auto bracket = line.find(']');
        if (line[0] == '[' && bracket != std::string::npos) {
            section = upper(line.substr(1, bracket - 1));
            continue;
        }
        if (section == "TMAP") {
            rows.push_back(line);
            continue;
        }
        if (section == "FCMAP") {
            floorRows.push_back(line);
            continue;
        }
        if (section != "GAME OBJECT" && section != "GAME INI")
            continue;
        const auto eq = line.find('=');
        if (eq != std::string::npos) {
            const auto field = upper(strip(line.substr(0, eq)));
            std::istringstream rhs(line.substr(eq + 1));
            if (section == "GAME INI" && field == "MAXLENTRACE") {
                rhs >> out->traceLength;
                continue;
            }
            if (section == "GAME INI" && field == "CELL SIDE") {
                rhs >> side;
                continue;
            }
            if (field == "SPRITE") {
                rhs >> sprite;
                continue;
            }
            if (field == "FLIC") {
                rhs >> flic;
                continue;
            }
            if (field == "SOUND") {
                rhs >> sound;
                continue;
            }
        }
        if (section != "GAME OBJECT")
            continue;
        std::istringstream row(line);
        std::string symbol;
        Definition def;
        int color;
        if (!(row >> symbol >> def.type >> def.flags >> def.scale >> def.z) || symbol.size() != 1)
            continue;
        // The type 4 entry on Smuta levels 5 and 9 omits the color.
        if (!(row >> color) && def.type != 4) continue;
        const auto code = static_cast<unsigned char>(symbol[0] == '_' ? ' ' : symbol[0]);
        if ((def.type >= 0 && def.type <= 10) || def.type == 12 || def.type == 13)
            out->reservedSymbols.set(code, !(def.flags & 0x400));
        def.sprite = sprite;
        def.sound = sound;
        def.flic = flic;
        if (def.type == 3)
            row >> def.action >> def.value;
        if (def.type == 10)
            row >> def.weaponId >> def.triggerFrame >> def.action >> def.value;
        if (def.type == 3 || def.type == 10) {
            std::getline(row, def.message);
            def.message = strip(def.message);
        }
        if (def.type == 12) {
            std::string skip;
            for (int i = 0; i < 5; ++i)
                row >> skip;
            row >> def.action >> def.value;
            if (def.action == 1000)
                out->exitSounds[static_cast<unsigned char>(symbol[0])] = def.sound;
        }
        if (def.type == 13) {
            std::string field;
            for (int i = 0; i < 7; ++i)
                row >> field;
            auto &group = out->encounterGroups[static_cast<unsigned char>(symbol[0])];
            while (row >> field)
                group += field;
        }
        if (def.type == 8) {

            int extra;
            row >> def.speed >> extra >> def.actorImpact >> def.damage >> def.wallImpact;
        }
        if (def.type == 9) {
            int turn;
            char projectile, drop;
            if (row >> def.speed >> def.heading >> turn >> def.attack >> def.death >> def.attackSound >>
                def.deathSound >> def.health >> def.range >> projectile >> def.burst >> def.reload >>
                def.patrolTicks >> drop >> def.muzzle >> def.attackFrame) {
                def.drop = static_cast<unsigned char>(drop);
                def.shot = projectile >= '1' && projectile <= '9' ? projectile - '0' : 0;
            }
        }
        definitions[static_cast<unsigned char>(symbol[0])] = std::move(def);
    }
    if (side <= 0 || int(rows.size()) != world.height || int(floorRows.size()) != world.height)
        throw std::runtime_error("Invalid object map dimensions");

    out->cellSide = side;
    std::map<std::pair<std::string, bool>, int> cache;
    auto resolve = [&](const std::string &name, bool animated) {
        auto key = std::make_pair(name, animated);
        const auto it = cache.find(key);
        if (it != cache.end())
            return it->second;
        try {
            int id = loadClip(*out, resource(name), animated, rd, palette);
            cache.emplace(key, id);
            return id;
        } catch (const std::exception &e) {
            throw std::runtime_error("Object resource " + name + ": " + e.what());
        }
    };
    for (const auto &d : definitions) {
        if (d.type == 10 && d.weaponId > 0 && d.weaponId < int(out->weaponClips.size())) {
            out->weaponSounds[d.weaponId] = d.sound;
            out->weaponClips[d.weaponId] = resolve(d.flic, true);
            out->fireFrame[d.weaponId] = d.triggerFrame;
            out->weaponCapacity[d.weaponId] = d.value;
        }
    }
    for (int id = 1; id < 10; ++id) {
        const auto &d = definitions['0' + id];
        if (d.type != 8)
            continue;
        auto &p = out->projectiles[id];
        p.clip = resolve(d.flic, true);
        p.actorImpact = resolve(d.actorImpact,true);
        p.wallImpact = resolve(d.wallImpact,true);
        p.impactSound = d.sound;
        p.damage = std::abs(d.damage);
        p.hitsSameKind = d.damage < 0;
        p.step = float(std::abs(d.speed)) / side;
        p.pixelSize = float(d.scale) / side;
        p.singleStep = (d.flags & 64) != 0;
    }
    for (const auto &enemy : definitions) {
        const auto &d = definitions[enemy.drop];
        auto &drop = out->drops[enemy.drop];
        if (enemy.type != 9 || d.type != 3 || drop.clip >= 0)
            continue;
        const bool animated = (d.flags & 2048) != 0;
        drop.kind = d.type;
        drop.sightFlags = d.flags;
        drop.sightHeight = d.z;
        drop.clip = resolve(animated ? d.flic : d.sprite, animated);
        drop.action = d.action;
        drop.value = d.value;
        drop.sound = d.sound;
        drop.message = d.message;
        drop.unitsPerPixel = float(d.scale) / side;
    }
    std::array<int, 256> enemyBySymbol;
    enemyBySymbol.fill(-1);
    out->sightBoundary.resize(world.cells.size());
    out->exits.resize(world.width * world.height);
    for (int row = 0; row < world.height; ++row) {
        const int y = world.height - 1 - row;
        if (int(rows[row].size()) < world.width || int(floorRows[row].size()) < world.width)
            throw std::runtime_error("Short object map row");
        for (int x = 0; x < world.width; ++x) {
            const auto &terrain = definitions[static_cast<unsigned char>(floorRows[row][x])];
            out->exits[y * world.width + x] = terrain.type == 12 && terrain.action == 1000;
            const auto code = static_cast<unsigned char>(rows[row][x]);
            const auto &d = definitions[code];
            auto flagged = [&](int cx, int cy) {
                if (cx < 0 || cx >= world.width || cy < 0 || cy >= world.height || cx >= int(rows[cy].size()))
                    return false;
                return (world.cells[(world.height-1-cy)*world.width + cx].sightFlags & 2) != 0;
            };
            out->sightBoundary[y * world.width + x] = flagged(x, row) &&
                ((flagged(x-1,row) && flagged(x+1,row)) || (flagged(x,row-1) && flagged(x,row+1)));
            if (d.type != 3 && d.type != 6 && d.type != 9 && d.type != 10)
                continue;
            const bool animated = (d.flags & 2048) != 0 || d.type == 9;
            const auto &image = animated ? d.flic : d.sprite;
            if (image.empty())
                throw std::runtime_error("Missing level object image");
            LevelObject obj;
            obj.clip = resolve(image, animated);
            obj.kind = d.type;
            obj.sound = d.sound;
            obj.message = d.message;
            obj.x = x + 0.5f;
            obj.y = y + 0.5f;
            obj.baseZ = world.cells[y * world.width + x].itemBaseZ(side);
            obj.unitsPerPixel = float(d.scale) / side;
            obj.action = d.action;
            obj.value = d.value;
            obj.yawDegrees = d.heading;
            if (d.type == 9) {
                obj.baseZ = world.cells[y * world.width + x].floor;
                obj.symbol = code;
                obj.sightFlags = d.flags;
                obj.sightHeight = d.z;
                obj.drop = d.drop;
                obj.hidden = d.health < 0;
                if (!obj.hidden && d.speed != 0) ++out->totalEnemies;
                // The native loader writes every TMap occurrence to one object per symbol.
                // Its ascending world-cell scan leaves the highest numbered cell as the spawn.
                int &existing = enemyBySymbol[code];
                if (existing >= 0) {
                    auto &placed = out->items[existing];
                    const int cell = y * world.width + x;
                    const int previous = int(placed.y) * world.width + int(placed.x);
                    if (!obj.hidden) out->initialEnemyAliases.emplace_back(std::min(cell,previous),existing);
                    if (cell > previous) {
                        placed.x = obj.x;
                        placed.y = obj.y;
                        placed.baseZ = obj.baseZ;
                    }
                    continue;
                }
                existing = int(out->items.size());
                obj.patrolTicks = d.patrolTicks;
                // The patrol constructor also writes this heading back to the actor.
                // Only Smuta adds a quarter turn (0x423bb9, RD 0x415b05).
                if (d.patrolTicks < 0)
                    obj.yawDegrees = ((d.heading + (rd ? 0 : 90)) % 360 + 360) % 360;
                obj.health = std::abs(d.health);
                obj.moveStep = std::abs(float(d.speed)) / side;
                obj.wakeDistance = float(d.range) / side;
                obj.burst = d.burst;
                obj.reload = d.reload;
                obj.shotType = d.shot;
                obj.attackFrame = d.attackFrame;
                obj.muzzleHeight = float(d.z + d.muzzle) / side;
                obj.attackSound = d.attackSound;
                obj.deathSound = d.deathSound;
                if (!d.attack.empty())
                    obj.attackClip = resolve(d.attack, true);
                if (!d.death.empty())
                    obj.deathClip = resolve(d.death, true);
            }
            out->items.push_back(obj);
        }
    }
    for (const auto &group : out->encounterGroups)
        for (unsigned char symbol : group)
            if (definitions[symbol].type == 9 && definitions[symbol].speed != 0)
                ++out->totalEnemies;
    return out;
}
} // namespace smutard


