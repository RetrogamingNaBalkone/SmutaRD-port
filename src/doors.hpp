#pragma once

#include <array>
#include <string>
#include <utility>
#include <vector>

namespace smutard {
struct World;

struct Door {
    int x = 0, y = 0, symbol = 0, type = 0, texture = -1;
    std::string sound;
    int mask = 0, mode = 0, delayMs = 0, graphicFlags = 0, objectFlags = 0;
    float bottom = 0, height = 0, width = 0;
    bool horizontal = false, vertical = false, flipHorizontal = false, flipVertical = false;
};

struct DoorState {
    int frame = 0, closeCountdown = 0;
    bool closeScheduled = false;
    bool heldByDrop = false;
    enum Phase { Closed, Opening, Open, Closing } phase = Closed;

    bool passable() const { return phase == Open || (phase == Opening && frame >= 4); }
    bool transparent() const { return phase == Open || phase == Closing || (phase == Opening && frame > 0); }
    bool admitsHeight(int height, int base) const {
        return passable() && base < height && height <= base + 20000;
    }
};

struct DoorSound {
    enum Action { Play, Continue, Stop } action;
    std::string name;
    int symbol;
};

struct DoorFace {
    int texture;
    float x0, y0, x1, y1, bottom, top;
    int flags, frame;
    std::array<int,2> sourceOffset(int width, int height, bool rd) const;
};

struct Doors {
    int cellSide = 512, mapWidth = 64, mapHeight = 64;
    float playerRadius = 0;
    std::vector<Door> panels;
    unsigned visibilityRevision = 0;
    struct Sensor {
        int x, y, symbol, target;
        std::string sound;
    };
    std::vector<Sensor> sensors;
    void activateSensor(int symbol);
    DoorState states[256]; // All map cells with the same object code use one original door state.
    std::vector<DoorFace> faces() const;
    bool blocks(float x, float y, float radius) const;
    bool hit(float x, float y);
    bool replaced(int cell) const;
    void replaceWithKey(int cell);
    // Returns a required key mask for a locked door, zero otherwise.
    int use(float x, float y, float yawRadians, int keys);
    void useByEnemy(float x, float y, int heading, int playerKeys);
    std::pair<int,int> facingCell(float x, float y, float yawRadians) const;
    int useAt(int tx, int ty, int keys);
    void update(float seconds, float playerX, float playerY, const std::array<bool,256> &enemyOccupied = {});
    std::vector<int> takeOpenings();
    bool advance(int symbol, bool occupied);
    std::vector<DoorSound> takeSounds();
    std::string takeNotice();

  private:
    std::pair<int,int> probe(float x, float y, int heading) const;
    int request(int tx, int ty, int keys, bool notifyPlayer);
    void beginOpening(const Door &);
    void advancePanel(const Door &, bool occupied);
    std::vector<int> openings_;
    std::vector<int> replacedCells_;
    // A key can replace the last cell while the symbol still owns a timer.
    std::vector<Door> timerOnly_;
    double clockMs_ = 0;
    std::vector<DoorSound> sounds_;
    std::string notice_;
};
} // namespace smutard
