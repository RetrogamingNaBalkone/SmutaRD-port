#pragma once
#include "game_rules.hpp"
#include "input.hpp"
#include <array>
#include <filesystem>
#include <string>
#include <vector>

namespace smutard {
struct Resolution {
    int w, h;
};
inline constexpr std::array<Resolution, 6> resolutions{
    {{320, 240}, {640, 480}, {800, 600}, {960, 720}, {1024, 768}, {1280, 960}}};

struct Preferences {
    std::array<GameRules, 2> rules{}; // Smuta, Raising Dead
    std::string renderer = "software";
    int resolution = 3, volume = 100;
    bool showFps = false;
    bool fullscreen = false, music = true, mouse = true, alwaysRun = false;
    std::string language = "auto";
    static Preferences load(const std::filesystem::path &);
    void save(const std::filesystem::path &) const;
};
struct KeyAction {
    const char *name;
    const char *ru;
    const char *en;
    SDL_Scancode InputBindings::*binding = nullptr;
    int slot = 0;
    template <class Bindings> auto &key(Bindings &b) const {
        return binding ? b.*binding : b.weapons.at(slot);
    }
};
extern const std::array<KeyAction, 19> actions;
void saveControls(const std::filesystem::path &, const InputBindings &);
enum class Page {
    AttemptStart,
    Attempt,
    ExitHit,
    LevelResult,
    Menu,
    Pause,
    Difficulty,
    Settings,
    Graphics,
    Sound,
    Controls,
    Keys,
    Gameplay,
    Play
};
std::string menuHint(Page, int choice, bool ru, const GameRules &);
std::string menuTitle(Page, bool ru);
std::vector<std::string> menuRows(Page, bool ru, const Preferences &, const InputBindings &,
                                  bool hasCheckpoint, bool capture, int choice, bool rd, bool switchable);
} // namespace smutard
