#pragma once
#include "game_rules.hpp"
#include <cstdint>
#include <functional>
#include <optional>
#include "objects.hpp"
#include "sound_bank.hpp"
#include "effects.hpp"
#include "enemy_queue.hpp"

struct View;
namespace smutard {
struct InputFrame;
struct Shot {
    float x, y, z, dx, dy, dz;
    int type;
    int phase = 0;
    bool hostile = false;
    int frame(const ObjectSet &, const View &) const;
    void selectFrame(const ObjectSet &, const View &, int nextPhase);
    int owner = -1, damage = -1;
    int delayMs = -1, displayed = -1;
    std::size_t flightId = 0;
};

struct Gameplay {
    GameRules rules;
    bool hasCharge(int id) const { return ammo[id] > 0 || rules.freePoleaxe(id); }
    int displayedAmmo() const { return rules.freePoleaxe(weapon) ? -1 : ammo[weapon]; }
    int health = 100, maxHealth = 100, weapon = 0, keys = 0;
    static constexpr int levelLives = 5;
    int lives = levelLives;
    std::array<int, 10> ammo{}, capacity{};
    std::array<bool, 10> owned{};
    std::vector<bool> active;
    std::vector<int> spriteFrame; // ObjectSet::frames index per item, -1 when hidden.
    std::vector<int> enemyHealth;
    std::vector<Shot> shots;
    // Launch poses include transient shots that expire before the next draw.
    std::vector<Shot> shotEvents;
    int shieldedDamage = 0; // Contact with the player intercepted by a facing wall this frame.
    std::vector<Impact> impacts;
    const std::vector<std::size_t> &flightSlots() const { return flightSlots_; }
    std::vector<SoundEvent> soundEvents;
    std::string notice; // Source text from the level, Windows-1251.
    std::vector<LevelObject> actors;
    struct CellPose {
        int actor, frame, cell;
        float x, y, baseZ;
    };
    // Each visit can yield an item followed by a moving-layer sprite.
    std::vector<CellPose> cellPoses;
    const std::vector<CellPose> &posesForView(const World &, const View &,
                                               std::vector<CellPose> &scratch) const;
    bool hasCellPass() const { return !visibleCells_.empty(); }
    int enemyRadius(std::size_t n) const { return enemyState_.at(n).radius; }
    int enemyContactFrame(std::size_t n) const {
        const int frame = enemyState_.at(n).drawnFrame;
        return frame < 0 ? spriteFrame.at(n) : frame;
    }
    bool hudOffsets = false;
    int hudFrame = -1, hudShift = 0, kills = 0;
    bool awaitingUse() const { return deathHeight_ && !deathConfirmed_; }
    double remainingFlashMs() const { return damageMs_; }
    bool damageFlash() const { return hitThisFrame_ || damageMs_ > 0.001; }
    int elapsedMinutes() const { return int(timeMs_ / 60000); }
    bool exitReached = false;
    explicit Gameplay(const World &world);
    // Returns true when the player respawns and the input horizon needs resetting.
    View renderView(const World &, const View &) const;
    bool playFrame(World &, View &, InputFrame, float seconds, int height, bool alwaysRun);
    void update(World &world, const View &view, const InputFrame &input, float seconds);
    void updateDoors(World &, const View &, float seconds) const;
    void updateDeath(World &, View &, bool usePressed, float seconds, int renderHeight);
    void resizeDeathView(View &, int renderHeight);
    bool selectWeapon(int id);
    void selectWeaponFromInput(int id);
    void restoreLevelHealth(int saved) { health = raisingDead_ ? 100 : saved; }
    void carryInventory(const Gameplay &previous);
    void cycleWeapon(int direction);
    bool enemySeesPlayer(const World &, const View &, std::size_t actor, int heading) const;
    int enemyPitch(const World &, const View &, std::size_t actor) const;
    bool movingLayerAllows(int cell, int height, bool sight = false) const;
    bool stationaryLayerAllows(const World &, int cell, int height, bool sight = false) const;
    // Keep tracking the cell after collection so it reads as empty.
    bool tracksItemCell(int cell) const { return itemAt_[cell] >= 0; }
    int enemyAtCell(int cell) const { return targetAt_.at(cell); }

  private:
    friend struct CampaignCoverage;
    void beginFrame();
    void advanceFlash(float seconds);
    void collectDoorSounds(World &);
    void activateGroup(const World &, int sensor, int playerCell);
    std::string contactCell(World &, int pickupCell);
    void updateStep(World &, const View &, const InputFrame &, float seconds, int pickupCell,
                    bool fromPlayFrame, const std::string &pickupNotice);
    bool useDown_ = false;
    struct Momentum {
        int acceleration = 0;
        bool retainedMove = false;
        float forward = 0, right = 0;
    } momentum_, beforePreview_;
    struct MovementProbe {
        float forward = 0, right = 0, yaw = 0;
        int phase = 0;
    };
    std::array<MovementProbe,2> preview_{};
    struct {
        float x = 0, y = 0, z = 0, displayOffset = 0;
        bool valid = false;
    } lastProbe_;
    bool smoothingStep_ = false;
    bool deathConfirmed_ = false, deathVoiceStopped_ = false;
    float deathFloor_ = 0;
    int deathHeight_ = 0, deathMinHeight_ = 0, deathRenderHeight_ = 0;
    void startFlash() {
        hitThisFrame_ = true;
        damageMs_ = 55;
    }
    bool hitThisFrame_ = false;
    double damageMs_ = 0;
    double deathClock_ = 0;
    bool portalFall_ = false;
    void shoot(const World &, const View &, int slot);
    void launchAimedShot(const ObjectSet &, const View &, float x, float y, float z, float yaw, float pitch, int type, int owner);
    void finishDeath(World &, const View &, std::size_t);
    bool registerFlight(const ObjectSet &, const View &, Shot &);
    bool finishFlight(World &, const View &, Shot &, std::vector<Shot> &);
    // A negative source means the player. A nonnegative result identifies
    // the enemy at the opposite end of the sight line from the player.
    int sightTarget(const World &, const View &, int source, int heading) const;
    void updateEnemies(World &, const View &, bool displayPass, const std::function<void()> &player = {});
    void prepareTimers(const ObjectSet &, const View &, bool fire, bool tick);
    int retainedDeathFrame(const ObjectSet &, const View &, std::size_t) const;
    int enemyFrame(const ObjectSet &, const View &, std::size_t) const;
    struct EnemyState {
        bool placedBySensor = false, alertedByHit = false, dying = false;
        bool awake = false, attacking = false, melee = false, patrolling = false, facePlayer = true;
        int patrolHeading = 0, patrolCounter = 0;
        // Walk, melee and ranged FL instances each retain their own viewing angle.
        std::array<int,3> frameAngles{};
        // A plate bypasses the state exit that normally cancels the FL timer.
        std::array<std::optional<int>,3> detachedFrames{};
        int pose() const { return !attacking ? 0 : melee ? 1 : 2; }
        int radius = 238, drawnFrame = -1;
        int deathCursor = -1;
        int frame = -1, movementRamp = 0, turnRamp = 0;
        bool retainedForward = false;
        bool meleeFired = false, rangedFired = false;
        int magazine = 0, reloadTicks = 0;
    };
    void resetEnemy(std::size_t index, const LevelObject &item);
    void updateVisibleCells(const World &, const View &);
    std::vector<unsigned char> visibleCells_;
    std::vector<int> visibleOrder_;
    float previousX_ = -1, previousY_ = -1;
    int previousYaw_ = -1000;
    unsigned visibilityRevision_ = 0;
    std::vector<unsigned char> doorBoundary_;
    std::array<bool, 256> activatedGroups_{};
    double noticeMs_ = 0;
    double actorClock_ = 0;
    struct ObjectClock { int phase = 0, remaining = 0; };
    std::vector<ObjectClock> objectClocks_;
    std::vector<int> timedClips_;
    std::vector<EnemyState> enemyState_;
    EnemyQueue enemyQueue_;
    std::vector<int> targetAt_;
    int displacedPlayerCell_ = -1;
    std::vector<int> itemAt_;
    unsigned shotNumber_ = 0;
    std::size_t nextFlightId_ = 0;
    // Dense ranks among the unreserved world symbols, independent of scheduler order.
    std::vector<std::size_t> flightSlots_;
    void releaseFlight(std::size_t id);
    double timeMs_ = 0;
    bool raisingDead_ = false;
    struct DetachedAction {
        int frame = 0, delay = 0;
        bool active = false;
        int shift = 0;
        bool offsets = false, rising = false;
    };
    std::array<DetachedAction, 10> detached_{};
    int weaponFrame_ = 0;
    // Pending slot -1 lowers the hand without a replacement.
    int pendingWeapon_ = 0, handDelay_ = 0;
    // Type 10 writes the target slot even when it cannot start the change.
    int registeredTarget_ = 0;
    void spendAmmo();
    bool pickUpSupply(const ObjectSet &, const LevelObject &);
    void startAction(const ObjectSet &, bool fire);
    std::array<bool, 10> handRegistered_{};
    void registerHand(int);
    void requestChange(int);
    int advanceHand(const World &, const View &, int);
    // Smuta can fire while lowered and retain a nonzero visual shift.
    bool firing_ = false, handRising_ = false;
};
} // namespace smutard


