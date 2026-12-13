#include "world.hpp"
#include "frontend.hpp"
#include "objects.hpp"
#include "sound_bank.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <tuple>

namespace smutard {
namespace {
using Bytes = std::string_view;

std::string readFile(const std::filesystem::path &path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto length = input.tellg();
    if (length <= 0 || length > 256 * 1024 * 1024)
        throw std::runtime_error("Cannot read game file: " + path.u8string());
    std::string data(static_cast<std::size_t>(length), '\0');
    input.seekg(0);
    if (!input.read(data.data(), data.size()))
        throw std::runtime_error("Incomplete game file: " + path.u8string());
    return data;
}

std::uint32_t little(Bytes data, std::size_t offset, std::size_t count) {
    if (offset > data.size() || count > data.size() - offset)
        throw std::runtime_error("Truncated game resource");
    std::uint32_t result = 0;
    for (std::size_t i = 0; i < count; ++i)
        result |= std::uint32_t(static_cast<unsigned char>(data[offset + i])) << (8 * i);
    return result;
}

std::string key(Bytes s) {
    std::string result(s);
    for (char &ch : result) {
        const auto c = static_cast<unsigned char>(ch);
        if (c >= 'a' && c <= 'z')
            ch = static_cast<char>(c - 32);
        else if (c >= 0xe0)
            ch = static_cast<char>(c - 32); // Windows-1251
        else if (c == 0xb8)
            ch = static_cast<char>(0xa8);
    }
    return result;
}

struct Archive {
    std::string data;
    std::map<std::string, Bytes> records;

    Archive(const std::filesystem::path &path, bool rd) : data(readFile(path)) {
        const std::size_t nameLength = rd ? 256 : 16, header = rd ? 4 : 2;
        const std::size_t stride = nameLength + 14;
        const auto count = little(data, 0, header);
        if (count > (data.size() - header) / stride)
            throw std::runtime_error("Truncated DAT directory: " + path.u8string());
        for (std::size_t i = 0; i < count; ++i) {
            const auto entry = header + i * stride;
            auto name = Bytes(data).substr(entry, nameLength);
            name = name.substr(0, name.find('\0'));
            const auto size = little(data, entry + nameLength, 4);
            const auto offset = little(data, entry + nameLength + 4, 4);
            if (offset > data.size() || size > data.size() - offset)
                throw std::runtime_error("Invalid DAT entry: " + std::string(name));
            records.emplace(key(name), Bytes(data).substr(offset, size));
        }
    }

    Bytes get(const std::string &name) const {
        const auto it = records.find(key(name));
        if (it == records.end())
            throw std::runtime_error("DAT resource missing: " + name);
        return it->second;
    }
};

std::string trim(const std::string &s) {
    auto first = s.find_first_not_of(" \t");
    if (first == std::string::npos)
        return {};
    return s.substr(first, s.find_last_not_of(" \t") + 1 - first);
}

int integer(const std::string &text) {
    int value;
    auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size())
        throw std::runtime_error("Invalid level number: " + text);
    return value;
}

struct Definition {
    unsigned char mapColor = 0;
    int type = -1, floor = 0, clearance = 0, yaw = 0, speed = 0, scale = 0;
    std::string wall, ceilingTile, floorTile, upperTile, lowerTile, sprite, sound;
    int flags = 0, graphicFlags = 0, mask = 0, doorMode = 0, delayMs = 0;
    int action = 0, value = 0;
};

struct Level {
    int width = 0, height = 0, side = 0;
    std::string palette, light;
    int lightEdge = 512, lightStep = 384;
    std::array<Definition, 256> objects;
    std::vector<std::string> tmap, fcmap;
};

Level parseLevel(Bytes file) {
    Level result;
    std::string section, line, flic, sprite, sound;
    int graphicFlags = 0;
    std::istringstream input{std::string(file)};
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty() || line[0] == '#')
            continue;
        if (line[0] == '[' && line.find(']') != std::string::npos) {
            section = key(line.substr(1, line.find(']') - 1));
            continue;
        }
        if (section == "TMAP" || section == "FCMAP") {
            (section == "TMAP" ? result.tmap : result.fcmap).push_back(line);
            continue;
        }
        const auto equals = line.find('=');
        const auto field = key(trim(line.substr(0, equals)));
        if (equals != std::string::npos) {
            const auto value = trim(line.substr(equals + 1));
            if (section == "GAME INI") {
                if (field == "LEVEL WIDTH")
                    result.width = integer(value);
                if (field == "LEVEL LENGTH")
                    result.height = integer(value);
                if (field == "CELL SIDE")
                    result.side = integer(value);
                if (field == "LIGHTEDGE")
                    result.lightEdge = integer(value);
                if (field == "LIGHTSTEP")
                    result.lightStep = integer(value);
                continue;
            }
            if (section == "PALETTE" && field == "PALETTE")
                result.palette = value;
            if (section == "LIGHT" && field == "LIGHT")
                result.light = value;
            if (section == "GAME OBJECT") {
                if (field == "FLIC") {
                    std::istringstream(value) >> flic;
                    continue;
                }
                if (field == "SPRITE") {
                    graphicFlags = 0;
                    std::istringstream(value) >> sprite >> graphicFlags;
                    continue;
                }
                if (field == "SOUND") {
                    std::istringstream(value) >> sound;
                    continue;
                }
            }
        }
        if (section != "GAME OBJECT")
            continue;
        std::istringstream row(line);
        std::vector<std::string> t;
        std::string token;
        while (row >> token)
            t.push_back(token);
        if (t.size() < 6 || t[0].size() != 1)
            continue;
        const unsigned char code = t[0] == "_" ? ' ' : static_cast<unsigned char>(t[0][0]);
        Definition &obj = result.objects[code];
        obj.type = integer(t[1]);
        obj.floor = integer(t[4]);
        obj.scale = integer(t[3]);
        obj.mapColor = static_cast<unsigned char>(integer(t[5]));
        obj.flags = integer(t[2]);
        obj.wall = flic;
        obj.sprite = sprite;
        obj.sound = sound;
        obj.graphicFlags = graphicFlags;
        if (obj.type == 0 || obj.type == 12 || obj.type == 13) {
            if (t.size() < 11)
                throw std::runtime_error("Incomplete floor definition: " + t[0]);
            obj.clearance = std::abs(integer(t[6]));
            obj.ceilingTile = t[7];
            obj.floorTile = t[8];
            obj.upperTile = t[9];
            obj.lowerTile = t[10];
            if (obj.type == 12 || obj.type == 13) {
                if (t.size() < 13 || (obj.type == 13 && t[11].size() != 1))
                    throw std::runtime_error("Incomplete floor trigger definition");
                obj.action = obj.type == 12 ? integer(t[11]) : static_cast<unsigned char>(t[11][0]);
                obj.value = integer(t[12]);
            }
        } else if (obj.type == 7) {
            if (t.size() < 9)
                throw std::runtime_error("Incomplete door definition");
            obj.mask = integer(t[6]);
            obj.doorMode = integer(t[7]);
            obj.delayMs = integer(t[8]);
        } else if (obj.type == 1) {
            if (t.size() < 8)
                throw std::runtime_error("Incomplete player definition");
            if (t.size() > 21) obj.sound = t[21];
            obj.speed = integer(t[6]);
            obj.yaw = integer(t[7]);
        }
    }
    if (result.width <= 0 || result.height <= 0 || result.width > 64 || result.height > 64 ||
        result.side <= 0 || int(result.tmap.size()) != result.height ||
        int(result.fcmap.size()) != result.height)
        throw std::runtime_error("Invalid level map dimensions");
    return result;
}

Texture decodeTexture(Bytes resource, int frame, bool rd, Bytes palette, int scrollFlags) {
    if (frame >= 0) {
        const auto frames = little(resource, 4, 2);
        const auto perDirection = little(resource, 2, 2);
        const auto offset = 12 + 10 * frames;
        if (!frames || !perDirection || perDirection > frames || offset >= resource.size())
            throw std::runtime_error("Invalid Flic frame directory");
        resource.remove_prefix(offset);
        if (frame > 0 && perDirection > 1) {
            const auto firstSize = little(resource, 10, 4);
            if (resource.size() < 18 || firstSize > resource.size() - 18)
                throw std::runtime_error("Incomplete first wall frame");
            resource.remove_prefix(18 + firstSize);
        }
    }
    Texture texture;
    texture.width = int(little(resource, 0, 2));
    texture.height = int(little(resource, 2, 2));
    const auto length = little(resource, 10, 4);
    if (texture.width <= 0 || texture.height <= 0 || texture.width > 2048 || texture.height > 2048 ||
        length != unsigned(texture.width * texture.height * (rd ? 2 : 1)) || resource.size() < 18 ||
        length > resource.size() - 18)
        throw std::runtime_error("Unsupported sprite record");
    texture.pixels.resize(texture.width * texture.height);
    // RD's high-colour wall rasterizer reads these opaque square tiles by columns.
    const bool columns = rd && frame >= 0 && !(little(resource,4,1) & 9) &&
                         texture.width == texture.height &&
                         (texture.width == 64 || texture.width == 128 || texture.width == 256);
    // RD scrolls the lower wall in raw rows before its column-oriented wall lookup.
    texture.scrollFlags = columns && scrollFlags == 0x400 ? 0x1000 : scrollFlags;
    for (std::size_t i = 0; i < texture.pixels.size(); ++i) {
        std::uint32_t r, g, b;
        if (rd) {
            const auto v = little(resource, 18 + i * 2, 2);
            if (frame == -2 && v == 0)
                continue;
            r = expand5(v >> 11);
            g = expand6((v >> 5) & 63);
            b = expand5(v & 31);
        } else {
            const auto index = little(resource, 18 + i, 1) * 3;
            if (frame == -2 && index == 0)
                continue;
            r = little(palette, index, 1) * 4;
            g = little(palette, index + 1, 1) * 4;
            b = little(palette, index + 2, 1) * 4;
        }
        const auto dest = columns ? (i % texture.width) * texture.width + i / texture.width : i;
        texture.pixels[dest] = 0xff000000u | r << 16 | g << 8 | b;
    }
    return texture;
}
} // namespace

World World::load(const std::filesystem::path &gameDir, bool rd, int level, int difficulty) {
    if (level < 1 || level > (rd ? 11 : 10))
        throw std::runtime_error("Level outside game range");
    if (difficulty < 1 || difficulty > (rd ? 1 : 3))
        throw std::runtime_error("Difficulty outside game range");
    const Archive archive(gameDir / (rd ? "data/Rd-1.dat" : "SMUTA.DAT"), rd);
    const std::string number = std::to_string(level) + "-" + std::to_string(difficulty);
    std::string external;
    Bytes script;
    if (rd) {
        external = readFile(gameDir / "data" / ("Level" + number + ".lv"));
        script = external;
    } else
        script = archive.get("LEVEL" + number);
    const Level parsed = parseLevel(script);
    const Bytes palette = rd ? Bytes{} : archive.get(parsed.palette);
    if (!rd && palette.size() != 768)
        throw std::runtime_error("Invalid level palette");

    World world;
    world.floors.destinations.fill(-1);
    if (!rd) {
        for (unsigned i = 0; i < world.mapPalette.size(); ++i) {
            auto component = [&](int c) { return unsigned(static_cast<unsigned char>(palette[i*3+c])) * 4; };
            world.mapPalette[i] = 0xff000000u | component(0)<<16 | component(1)<<8 | component(2);
        }
    }
    world.light = Lighting::load(rd, parsed.lightEdge, parsed.lightStep, parsed.side,
                                 archive.get(parsed.light), palette);
    world.width = parsed.width;
    world.cellSide = float(parsed.side);
    world.doors.cellSide = parsed.side;
    world.doors.mapWidth = parsed.width;
    world.doors.mapHeight = parsed.height;
    world.doors.playerRadius = 238.f / world.cellSide;
    world.height = parsed.height;
    world.cells.resize(world.width * world.height);
    std::map<std::tuple<std::string, int, int>, int> cache;
    auto texture = [&](const std::string &name, int frame, int scrollFlags = 0) {
        auto id = std::make_tuple(key(name), frame, scrollFlags);
        auto it = cache.find(id);
        if (it != cache.end())
            return it->second;
        auto index = int(world.textures.size());
        try {
            world.textures.push_back(decodeTexture(archive.get(name), frame, rd, palette, scrollFlags));
        } catch (const std::exception &e) {
            throw std::runtime_error(name + ": " + e.what());
        }
        cache.emplace(id, index);
        return index;
    };
    bool spawn = false;
    for (int row = 0; row < world.height; ++row) {
        const int y = world.height - 1 - row;
        if (int(parsed.tmap[row].size()) < world.width || int(parsed.fcmap[row].size()) < world.width)
            throw std::runtime_error("Short level map row");
        for (int x = 0; x < world.width; ++x) {
            auto symbol = [rd](char ch) -> unsigned char { return !rd && ch == '.' ? ' ' : ch; };
            const auto &terrain = parsed.objects[symbol(parsed.fcmap[row][x])];
            const auto &object = parsed.objects[symbol(parsed.tmap[row][x])];
            if (terrain.type != 0 && terrain.type != 12 && terrain.type != 13)
                throw std::runtime_error("Unknown floor type at " + std::to_string(x) + "," +
                                         std::to_string(y));
            Cell &cell = world.cells[y * world.width + x];
            cell.terrainType = terrain.type;
            cell.mapType = object.type > 0 ? object.type : 0;
            cell.mapColor = object.mapColor;
            cell.floorColor = terrain.mapColor;
            cell.floorFlags = terrain.flags;
            cell.symbol = symbol(parsed.fcmap[row][x]);
            cell.action = terrain.action;
            cell.value = terrain.value;
            if (terrain.type == 13)
                world.floors.destinations[cell.symbol] =
                    std::max(world.floors.destinations[cell.symbol], y * world.width + x);
            const bool current = terrain.type == 12 && cell.action != 1000;
            const int bankScroll = current ? (rd ? 0x400 : 0x1000) : 0;
            if (current) cell.scrollFlags = terrain.graphicFlags;
            cell.floor = float(terrain.floor) / parsed.side;
            cell.ceiling = cell.floor + float(terrain.clearance) / parsed.side;
            cell.floorTexture = texture(terrain.type == 12 ? terrain.sprite : terrain.floorTile, -1, cell.scrollFlags);
            cell.ceilingTexture = texture(terrain.ceilingTile, -1);
            cell.upperTexture = texture(terrain.upperTile, 0);
            cell.lowerTexture = texture(terrain.lowerTile, 0, bankScroll);
            // The original separates moving actors from the TMap before tracing sight.
            const auto &sightObject = (object.type == 1 || object.type == 9) ? parsed.objects[' '] : object;
            cell.sightFlags = sightObject.type < 0 ? 16 : sightObject.flags;
            cell.sightHeight = sightObject.floor;
            if (object.type == 7) {
                cell.sightDoor = symbol(parsed.tmap[row][x]);
                // SMUTA 0x422187, RD 0x41437f. Closed opaque doors are
                // ray boundaries even when the map only supplies flag 64.
                cell.sightFlags &= ~16;
                if (!(cell.sightFlags & 8)) cell.sightFlags |= 2;
            }
            cell.solid = object.type == 2 || terrain.clearance == 0;
            cell.passableWall = object.type == 2 && (object.flags & 16) && terrain.clearance > 0;
            cell.terrainPixelSize = float(terrain.scale) / parsed.side;
            cell.lowerTextureX = texture(terrain.lowerTile, 1, bankScroll);
            cell.upperTextureX = texture(terrain.upperTile, 1);
            if (object.type == 2) {
                cell.wallPixelSize = float(object.scale) / parsed.side;
                cell.wallTexture = texture(object.wall, 0);
                cell.wallTextureX = texture(object.wall, 1);
            }
            if (terrain.type == 13 && cell.value > 0)
                world.doors.sensors.push_back({x, y, cell.symbol, cell.action, terrain.sound});
            if (object.type == 4 || object.type == 7) {
                auto adjacent = [&](int dx, int dy) {
                    const auto col = std::clamp(x + dx, 0, world.width - 1);
                    const auto r = std::clamp(row - dy, 0, world.height - 1);
                    if (int(parsed.tmap[r].size()) < world.width)
                        throw std::runtime_error("Short door map row");
                    return parsed.objects[symbol(parsed.tmap[r][col])].type;
                };
                auto openSide = [](int type) { return type != 2 && type != 4 && type != 7; };
                Door door;
                door.horizontal = openSide(adjacent(0, -1)) && openSide(adjacent(0, 1));
                door.vertical = openSide(adjacent(-1, 0)) && openSide(adjacent(1, 0));
                door.flipHorizontal = adjacent(-1, 0) == 2;
                door.flipVertical = adjacent(0, -1) == 2;
                door.x = x;
                door.y = y;
                door.symbol = symbol(parsed.tmap[row][x]);
                door.type = object.type;
                door.mask = object.mask;
                door.mode = object.doorMode;
                door.delayMs = object.delayMs;
                door.graphicFlags = object.graphicFlags;
                door.objectFlags = object.flags;
                door.sound = object.sound;
                door.texture = texture(object.sprite, -2);
                const auto &graphic = world.textures[door.texture];
                door.bottom = cell.floor;
                door.height = float(graphic.height * object.scale) / parsed.side;
                door.width = float(graphic.width * object.scale) / parsed.side;
                world.doors.panels.push_back(door);
            }
            if (object.type == 1) {
                world.playerHurtSound = object.sound;
                world.spawnX = x + 0.5f;
                world.spawnY = y + 0.5f;
                world.spawnYawDegrees = float(object.yaw);
                world.eyeHeight = float(object.floor) / parsed.side;
                world.moveSpeed = float(object.speed) * 0.75f / (0.055f * parsed.side);
                spawn = true;
            }
        }
    }
    if (!spawn)
        throw std::runtime_error("Level has no player start");
    const auto resource = [&](const std::string &name) { return archive.get(name); };
    world.objects = loadObjects(world, script, rd, palette, resource);
    // Only repair the supplied records. Custom maps keep native TMap semantics.
    const bool duplicateCells = level == 7 && difficulty == 1 && script.size() == 24041;
    const bool missingKey = level == 10 && difficulty == 2 && script.size() == 24174;
    if (!rd && (duplicateCells || missingKey)) {
        std::uint32_t fingerprint = 2166136261u;
        for (unsigned char ch : script) fingerprint = (fingerprint ^ ch) * 16777619u;
        if (duplicateCells && fingerprint == 0x02c3d6bfu) {
            // 198 and 211 have a second, invisible collision cell each.
            // Keep their final positions, shared by all three difficulties.
            world.objects->totalEnemies -= int(world.objects->initialEnemyAliases.size());
            world.objects->initialEnemyAliases.clear();
        }
        if (missingKey && fingerprint == 0x1cac864du) {
            world.objects->encounterGroups['@'].push_back(char(0xe9));
            ++world.objects->totalEnemies;
        }
    }
    world.frontend = makeFrontend(rd, palette, parsed.objects['0'].sprite, resource);
    world.soundBank = std::make_shared<SoundBank>();
    world.soundBank->raisingDead = rd;
    for (const auto &entry : archive.records)
        world.soundBank->add(entry.first, entry.second);
    return world;
}
} // namespace smutard
