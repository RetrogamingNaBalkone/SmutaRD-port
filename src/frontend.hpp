#pragma once

#include "world.hpp"
#include <functional>
#include <string_view>

namespace smutard {

struct Frontend {
    Texture title;
    void setLanguage(std::string code); // auto uses the original language for each game.
    Texture fpsLabel(unsigned fps, int scale) const;
    Texture scaledSight(int width, int height, float scale) const;
    void drawAttempt(Texture &hud, int number) const;
    void drawResult(Texture &hud, bool final, int minutes, int kills, int total) const;
    Texture menu(int selected, bool pause = false) const;
    Texture difficulty(int choice) const; // Smuta, zero-based menu selection.
    Texture options(const std::string &heading, const std::vector<std::string> &rows, int selected, int scrollAnchor = -1,
                    std::string_view hint = {}) const;
    struct OptionHit {
        int row = -1;
        bool activate = false;
    };
    OptionHit optionAt(int logicalX, int logicalY, int selected, int count) const;
    Texture hud(int health, int ammo, int logicalWidth, int logicalHeight, std::string_view notice = {}) const;

    bool raisingDead = false;
    bool translated = false;
    Texture menuRows, cursor, hudFont, difficultyRows, sight;
    std::string hudBits;
};

std::shared_ptr<Frontend> makeFrontend(bool raisingDead, std::string_view levelPalette, const std::string &sightName,
                                       const std::function<std::string_view(const std::string &)> &resource);

} // namespace smutard

