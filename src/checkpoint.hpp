#pragma once
#include "gameplay.hpp"
#include <filesystem>
#include <optional>

struct Checkpoint {
    int level = 1, health = 100, maxHealth = 100, weapon = 0;
    std::array<int, 10> ammo{}, capacity{};
    std::array<bool, 10> owned{};
    int difficulty = 1, lives = 5;
};
std::optional<Checkpoint> readCheckpoint(const std::filesystem::path &, int levels);
void saveCheckpoint(const std::filesystem::path &, int level, int difficulty, const smutard::Gameplay &);
void restoreInventory(const Checkpoint &, smutard::Gameplay &);
