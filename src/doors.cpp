#include "ticks.hpp"
#include "doors.hpp"
#include "angles.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace smutard {
namespace {

bool overlapsCell(const Door &door, float x, float y, float radius) {
    return x + radius >= door.x && x - radius < door.x + 1 &&
           y + radius >= door.y && y - radius < door.y + 1;
}

void addFace(std::vector<DoorFace> &faces, const Door &door, bool alongX, int frame) {
    const bool flip = alongX ? door.flipHorizontal : door.flipVertical;
    const float start = flip ? door.width : 0, end = door.width - start;
    const float mid = door.width * .5f;
    faces.push_back({door.texture, door.x + (alongX ? start : mid), door.y + (alongX ? mid : start),
                     door.x + (alongX ? end : mid), door.y + (alongX ? mid : end),
                     door.bottom, door.bottom + door.height, door.graphicFlags, frame});
}
} // namespace

std::array<int,2> DoorFace::sourceOffset(int width, int height, bool rd) const {
    // The source is shifted in whole bytes, then RD aligns the result to RGB565.
    const int bytes = rd ? 2 : 1;
    const int dx = (width * bytes / 12) * frame / bytes;
    const int dy = (height / 12) * frame;
    if (flags & 0x40) return {-dx, 0};
    if (flags & 0x80) return {dx, 0};
    if (flags & 0x100) return {0, -dy};
    if (flags & 0x200) return {0, dy};
    return {};
}

std::vector<DoorFace> Doors::faces() const {
    std::vector<DoorFace> result;
    result.reserve(panels.size());
    for (const auto &door : panels) {
        const auto &state = states[door.symbol];
        if (state.phase == DoorState::Open || state.frame >= 12)
            continue;
        if (door.horizontal)
            addFace(result, door, true, state.frame);
        if (door.vertical)
            addFace(result, door, false, state.frame);
    }
    return result;
}

bool Doors::blocks(float x, float y, float radius) const {
    for (const auto &door : panels) {
        if (door.type == 4 && (door.objectFlags & 0x10))
            continue;
        const auto &state = states[door.symbol];
        if (state.passable())
            continue;
        if (overlapsCell(door, x, y, radius))
            return true;
    }
    return false;
}

bool Doors::replaced(int cell) const {
    return std::find(replacedCells_.begin(),replacedCells_.end(),cell) != replacedCells_.end();
}

void Doors::replaceWithKey(int cell) {
    auto panel = std::find_if(panels.begin(),panels.end(),[&](const Door &d) {
        return d.y * mapWidth + d.x == cell;
    });
    if (panel == panels.end()) return;
    // The native key write precedes the type 7 occupancy decrement.
    // Other panels of this symbol therefore keep the occupied state.
    if (panel->type == 7) {
        auto &state = states[panel->symbol];
        state.heldByDrop = true;
        if (state.phase != DoorState::Closed && panel->mode != 10 &&
            std::count_if(panels.begin(),panels.end(),[&](const Door &d) {
                return d.symbol == panel->symbol;
            }) == 1)
            timerOnly_.push_back(*panel);
    }
    ++visibilityRevision;
    replacedCells_.push_back(cell);
    panels.erase(panel);
}

bool Doors::hit(float x, float y) {
    for (const auto &door : panels) {
        if (door.x != int(std::floor(x)) || door.y != int(std::floor(y)))
            continue;
        auto &state = states[door.symbol];
        if (door.type == 4) return !(door.objectFlags & 24);
        if (door.mode == 10) {
            if (state.phase == DoorState::Open) return !(door.objectFlags & 8);
            state.phase = DoorState::Open;
            ++visibilityRevision;
            return true;
        }
        // Flag 8 appears on the first opening tick, after registration.
        return !state.transparent() && !(door.objectFlags & 8);
    }
    return false;
}

std::pair<int,int> Doors::facingCell(float x, float y, float yawRadians) const {
    // The use probe is horizontal even when the player aims up or down.
    const int heading = (int(std::lround(yawRadians * (180. / 3.14159265359))) % 360 + 630) % 360;
    return probe(x,y,heading);
}

std::pair<int,int> Doors::probe(float x, float y, int heading) const {
    const auto [dx,dy] = forwardDisplacement(heading,-cellSide);
    const int tx = std::clamp((int(std::lround(x * cellSide)) + dx) / cellSide, 0, mapWidth - 1);
    const int ty = std::clamp((int(std::lround(y * cellSide)) + dy) / cellSide, 0, mapHeight - 1);
    return {tx,ty};
}

int Doors::use(float x, float y, float yawRadians, int keys) {
    const auto [tx,ty] = facingCell(x,y,yawRadians);
    return useAt(tx,ty,keys);
}

int Doors::useAt(int tx, int ty, int keys) {
    return request(tx,ty,keys,true);
}

void Doors::useByEnemy(float x, float y, int heading, int playerKeys) {
    if (panels.empty()) return;
    const auto [tx,ty] = probe(x,y,heading);
    request(tx,ty,playerKeys,false);
}

int Doors::request(int tx, int ty, int keys, bool notifyPlayer) {
    for (const auto &door : panels) {
        if (door.x != tx || door.y != ty || door.type != 7 || door.mode == 10)
            continue;
        auto &state = states[door.symbol];
        if (state.phase != DoorState::Closed)
            return 0;
        if (door.mask && !(keys & door.mask)) {
            if (!notifyPlayer) return door.mask;
            switch (door.mask) {
            case 1: notice_ = "Need a yellow key"; break;
            case 2: notice_ = "Need a blue key"; break;
            case 4: notice_ = "Need a green key"; break;
            case 8: notice_ = "Secret door"; break;
            default: notice_ = "NEED KEY?"; break;
            }
            return door.mask;
        }
        beginOpening(door);
        break;
    }
    return 0;
}

void Doors::beginOpening(const Door &door) {
    auto &state = states[door.symbol];
    state.phase = DoorState::Opening;
    state.closeCountdown = door.delayMs * 24 / 1000;
    openings_.push_back(door.symbol);
}

std::vector<int> Doors::takeOpenings() {
    std::vector<int> result;
    result.swap(openings_);
    return result;
}

void Doors::activateSensor(int symbol) {
    for (const auto &sensor : sensors) {
        if (sensor.symbol != symbol) continue;
        for (const auto &target : panels) {
            if (target.symbol == sensor.target && target.type == 7 && target.mode != 10 &&
                states[target.symbol].phase == DoorState::Closed) {
                beginOpening(target);
                break;
            }
        }
        if (!sensor.sound.empty())
            sounds_.push_back({DoorSound::Play,sensor.sound,sensor.symbol});
        return;
    }
}

void Doors::update(float seconds, float playerX, float playerY, const std::array<bool,256> &enemyOccupied) {
    openings_.clear();
    const int ticks = advanceTicks(clockMs_, seconds * 1000.);
    if (ticks == 0) return;
    auto occupied = enemyOccupied;
    std::array<bool,256> updated{};
    for (const auto &door : panels) {
        // The native occupancy counter follows the centre cell (0x41f794 /
        // 0x4113b0). Only movement collisions use the full player radius.
        if (overlapsCell(door, playerX, playerY, 0))
            occupied[door.symbol] = true;
    }
    auto updateSymbol = [&](const Door &door) {
        if (updated[door.symbol] || door.type != 7 || door.mode == 10) return;
        updated[door.symbol] = true;
        auto &state = states[door.symbol];
        for (int tick = 0; tick < ticks && state.phase != DoorState::Closed; ++tick)
            advancePanel(door,occupied[door.symbol] || state.heldByDrop);
    };
    for (const auto &door : panels) updateSymbol(door);
    for (const auto &door : timerOnly_) updateSymbol(door);
}

bool Doors::advance(int symbol, bool occupied) {
    const auto &state = states[symbol];
    for (const auto *list : {&panels, &timerOnly_}) {
        for (const auto &door : *list) {
            if (door.symbol != symbol || door.type != 7 || door.mode == 10) continue;
            advancePanel(door,occupied || state.heldByDrop);
            return state.phase == DoorState::Opening || (door.mode == 1 && state.phase != DoorState::Closed);
        }
    }
    return false;
}

void Doors::advancePanel(const Door &door, bool occupied) {
    auto &state = states[door.symbol];
    if (state.phase == DoorState::Opening) {
        if (state.frame < 13) {
            if (!door.sound.empty()) sounds_.push_back({DoorSound::Continue,door.sound,door.symbol});
            if (!state.frame) ++visibilityRevision;
            ++state.frame;
        } else {
            state.phase = DoorState::Open;
            if (!door.sound.empty()) sounds_.push_back({DoorSound::Stop,door.sound,door.symbol});
            notice_ = "Door opened";
            // Removing the opening callback preserves the other timer's pre-tick count.
            return;
        }
    }
    if (door.mode == 1) {
        if (state.closeCountdown > 0) {
            --state.closeCountdown;
        } else if (!state.closeScheduled) {
            // The initial timer only registers the closing callback.
            // It gets its own full delay before moving the panel.
            state.closeScheduled = state.phase == DoorState::Open && !occupied;
            state.closeCountdown = door.delayMs * 24 / 1000;
        } else if (occupied) {
            if (state.phase != DoorState::Closing)
                state.closeCountdown = door.delayMs * 24 / 1000;
        } else if (state.frame > 0) {
            if (!door.sound.empty()) sounds_.push_back({DoorSound::Continue,door.sound,door.symbol});
            state.phase = DoorState::Closing;
            --state.frame;
        } else {
            ++visibilityRevision;
            state = {};
            if (!door.sound.empty()) sounds_.push_back({DoorSound::Stop,door.sound,door.symbol});
            notice_ = "Door closed";
        }
    }
}

std::vector<DoorSound> Doors::takeSounds() {
    std::vector<DoorSound> events;
    events.swap(sounds_);
    return events;
}
std::string Doors::takeNotice() {
    std::string message;
    message.swap(notice_);
    return message;
}
} // namespace smutard
