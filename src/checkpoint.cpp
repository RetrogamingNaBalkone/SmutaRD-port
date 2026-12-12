#include "checkpoint.hpp"
#include <SDL.h>
#include <fstream>
#include <stdexcept>

std::optional<Checkpoint> readCheckpoint(const std::filesystem::path &path, int levels) {
    std::ifstream in(path);
    if (!in)
        return {};
    std::string version;
    Checkpoint c;
    if (!(in >> version >> c.level >> c.health >> c.maxHealth >> c.weapon) ||
        (version != "SmutaRD-1" && version != "SmutaRD-2" && version != "SmutaRD-3") || c.level < 1 ||
        c.level > levels || c.health < 0 || c.maxHealth < 1 ||
        (!c.health && (levels != 10 || c.level == 1 || version != "SmutaRD-3")) ||
        c.maxHealth < c.health || c.maxHealth > 100000 || c.weapon < 0 ||
        c.weapon >= 10)
        return {};
    for (int id = 0; id < 10; ++id) {
        if (!(in >> c.ammo[id] >> c.capacity[id] >> c.owned[id]) || c.ammo[id] < 0 ||
            c.capacity[id] < c.ammo[id] || c.capacity[id] > 1000000)
            return {};
    }
    if (version != "SmutaRD-1" &&
        (!(in >> c.difficulty) || c.difficulty < 1 || c.difficulty > (levels == 11 ? 1 : 3)))
        return {};
    if (version == "SmutaRD-3" && (!(in >> c.lives) || c.lives < 1 || c.lives > 5))
        return {};
    in >> std::ws;
    if (!in.eof() || in.bad()) return {};
    if (c.weapon && !c.owned[c.weapon])
        return {};
    // Early v3 builds carried the last life through a lethal exit. Loading
    // that state used to send Continue straight back to the loss screen.
    if (!c.health && c.lives == 1) c.lives = smutard::Gameplay::levelLives;
    return c;
}
void saveCheckpoint(const std::filesystem::path &path, int level, int difficulty,
                    const smutard::Gameplay &g) {
    std::filesystem::create_directories(path.parent_path());
    auto tmp = path;
    tmp += std::string(".") + std::to_string(SDL_GetPerformanceCounter()) + ".tmp";
    {
        std::ofstream out(tmp);
        if (!out) throw std::runtime_error("Cannot create " + tmp.u8string());
        out << "SmutaRD-3 " << level << " " << g.health << " " << g.maxHealth << " " << g.weapon << "\n";
        for (int i = 0; i < 10; ++i)
            out << g.ammo[i] << " " << g.capacity[i] << " " << g.owned[i] << "\n";
        out << difficulty << " " << g.lives << "\n";
        out.close();
        if (!out) {
            std::error_code ignored;
            std::filesystem::remove(tmp, ignored);
            throw std::runtime_error("Cannot save " + path.u8string());
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        std::error_code ignored;
        std::filesystem::remove(tmp, ignored);
        throw std::runtime_error("Cannot replace " + path.u8string() + ": " + ec.message());
    }
}
void restoreInventory(const Checkpoint &c, smutard::Gameplay &g) {
    g.lives = c.lives;
    g.ammo = c.ammo;
    g.capacity = c.capacity;
    g.owned = c.owned;
    g.weapon = c.weapon;
    g.restoreLevelHealth(c.health);
    g.maxHealth = c.maxHealth;
}
