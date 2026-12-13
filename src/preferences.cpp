#include "preferences.hpp"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
namespace smutard {
const std::array<KeyAction, 23> actions{
    {{"forward", "Вперёд", "Forward", &InputBindings::forward},
     {"back", "Назад", "Backward", &InputBindings::back},
     {"left", "Шаг влево", "Strafe left", &InputBindings::left},
     {"right", "Шаг вправо", "Strafe right", &InputBindings::right},
     {"look_left", "Поворот влево", "Turn left", &InputBindings::lookLeft},
     {"look_right", "Поворот вправо", "Turn right", &InputBindings::lookRight},
     {"look_up", "Взгляд вверх", "Look up", &InputBindings::lookUp},
     {"look_down", "Взгляд вниз", "Look down", &InputBindings::lookDown},
     {"center", "Центрировать обзор", "Center view", &InputBindings::center},
     {"toggle_mouse", "Обзор мышью", "Toggle mouse look", &InputBindings::toggleMouse},
     {"fire", "Атака", "Attack", &InputBindings::fire},
     {"use", "Действие", "Use", &InputBindings::use},
     {"run", "Бег", "Run", &InputBindings::run},
     {"weapon1", "Оружие 1", "Weapon 1", nullptr, 0},
     {"weapon2", "Оружие 2", "Weapon 2", nullptr, 1},
     {"weapon3", "Оружие 3", "Weapon 3", nullptr, 2},
     {"weapon4", "Оружие 4", "Weapon 4", nullptr, 3},
     {"weapon5", "Оружие 5", "Weapon 5", nullptr, 4},
     {"weapon6", "Оружие 6", "Weapon 6", nullptr, 5},
     {"weapon7", "Оружие 7", "Weapon 7", nullptr, 6},
     {"weapon8", "Оружие 8", "Weapon 8", nullptr, 7},
     {"weapon9", "Оружие 9", "Weapon 9", nullptr, 8},
     {"automap", "Карта", "Map", &InputBindings::automap}}};
static void writeFile(const std::filesystem::path &path, const std::string &data) {
    std::filesystem::create_directories(path.parent_path());
    auto tmp = path;
    tmp += "." + std::to_string(SDL_GetPerformanceCounter()) + ".tmp";
    std::ofstream out(tmp);
    out << data;
    out.close();
    if (!out)
        throw std::runtime_error("Cannot write " + path.u8string());
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        std::filesystem::remove(tmp);
        throw std::runtime_error("Cannot replace " + path.u8string());
    }
}
Preferences Preferences::load(const std::filesystem::path &path) {
    Preferences p;
    std::ifstream in(path);
    std::string k, v;
    while (in >> k >> v) {
        if (k == "language" && (v == "auto" || v == "ru" || v == "en"))
            p.language = v;
        if (k == "renderer" && (v == "software" || v == "opengl" || v == "gles2"))
            p.renderer = v;
        if (k == "fullscreen")
            p.fullscreen = v == "1";
        if (k == "music")
            p.music = v != "0";
        if (k == "mouse")
            p.mouse = v != "0";
        if (k == "always_run")
            p.alwaysRun = v == "1";
        if (k == "volume" || k == "resolution") {
            std::istringstream number(v);
            int i;
            if (number >> i) {
                if (k == "volume")
                    p.volume = std::clamp(i, 0, 100);
                else if (i >= 0 && i < int(resolutions.size()))
                    p.resolution = i;
            }
        }
    }
    return p;
}
void Preferences::save(const std::filesystem::path &path) const {
    std::ostringstream s;
    s << "renderer " << (renderer == "gles2" ? "opengl" : renderer) << "\nresolution " << resolution << "\nvolume " << volume << "\nmusic "
      << music << "\nmouse " << mouse << "\nalways_run " << alwaysRun << "\n";
    s << "fullscreen " << fullscreen << "\n";
    s << "language " << language << "\n";
    writeFile(path, s.str());
}
void saveControls(const std::filesystem::path &path, const InputBindings &b) {
    std::ostringstream s;
    for (const auto &a : actions) {
        const auto code = a.key(b);
        const std::string name = SDL_GetScancodeName(code);
        s << a.name << "=";
        if (name.empty() || name.find_first_of("#;") != std::string::npos ||
            SDL_GetScancodeFromName(name.c_str()) != code)
            s << "scancode:" << int(code);
        else
            s << name;
        s << "\n";
    }
    s << "pad_map=" << SDL_GameControllerGetStringForButton(b.padMap) << "\n"
      << "pad_use=" << SDL_GameControllerGetStringForButton(b.padUse)
      << "\npad_run=" << SDL_GameControllerGetStringForButton(b.padRun)
      << "\npad_fire=" << SDL_GameControllerGetStringForAxis(b.padFire)
      << "\nmouse_sensitivity=" << b.mouseSensitivity << "\nstick_sensitivity=" << b.stickSensitivity
      << "\ndead_zone=" << b.deadZone << "\n";
    writeFile(path, s.str());
}
std::string menuTitle(Page p, bool ru) {
    switch (p) {
    case Page::Games:
        return ru ? "Выбор игры" : "Choose game";
    case Page::Menu:
        return ru ? "Главное меню" : "Main menu";
    case Page::Pause:
        return ru ? "Пауза" : "Pause";
    case Page::Settings:
        return ru ? "Настройки" : "Settings";
    case Page::Graphics:
        return ru ? "Графика и интерфейс" : "Graphics and interface";
    case Page::Sound:
        return ru ? "Звук" : "Sound";
    case Page::Controls:
        return ru ? "Управление" : "Controls";
    case Page::Keys:
        return ru ? "Назначение клавиш" : "Key bindings";
    case Page::Gameplay:
        return ru ? "Геймплей" : "Gameplay";
    default:
        return {};
    }
}
static std::string keyLabel(SDL_Scancode code, bool ru) {
    if (ru) {
        switch (code) {
        case SDL_SCANCODE_LEFT: return "Стрелка влево";
        case SDL_SCANCODE_RIGHT: return "Стрелка вправо";
        case SDL_SCANCODE_UP: return "Стрелка вверх";
        case SDL_SCANCODE_DOWN: return "Стрелка вниз";
        case SDL_SCANCODE_LSHIFT: return "Левый Shift";
        case SDL_SCANCODE_RSHIFT: return "Правый Shift";
        case SDL_SCANCODE_LCTRL: return "Левый Ctrl";
        case SDL_SCANCODE_RCTRL: return "Правый Ctrl";
        case SDL_SCANCODE_LALT: return "Левый Alt";
        case SDL_SCANCODE_RALT: return "Правый Alt";
        case SDL_SCANCODE_SPACE: return "Пробел";
        default: break;
        }
    }
    auto name = SDL_GetScancodeName(code);
    if (*name) return name;
    return (ru ? "Код " : "Code ") + std::to_string(int(code));
}
std::vector<std::string> menuRows(Page p, bool ru, const Preferences &prefs, const InputBindings &b,
                                  bool checkpoint, bool capture, int choice, bool smuta, bool rd) {
    auto tr = [ru](const char *r, const char *e) -> std::string { return ru ? r : e; };
    auto on = [&](bool enabled) { return enabled ? tr("Вкл", "On") : tr("Выкл", "Off"); };
    auto last = tr("Назад", "Back");
    auto game = menuTitle(Page::Games, ru), settings = menuTitle(Page::Settings, ru);
    switch (p) {
    case Page::Menu:
        return {tr("Новая игра", "New game"),
                checkpoint ? tr("Продолжить", "Continue") : tr("Нет сохранения", "No checkpoint"), game,
                settings, tr("Выход", "Quit")};
    case Page::Pause:
        return {tr("Продолжить", "Resume"), tr("Начать уровень заново", "Restart level"), settings,
                tr("Главное меню", "Main menu")};
    case Page::Games:
        return {tr("Смута", "Smuta") + (smuta ? "" : tr(" (нет данных)", " (missing data)")),
                std::string("Raising Dead") + (rd ? "" : tr(" (нет данных)", " (missing data)")), last};
    case Page::Settings:
        return {menuTitle(Page::Graphics, ru), menuTitle(Page::Sound, ru), menuTitle(Page::Controls, ru),
                menuTitle(Page::Gameplay, ru), last};
    case Page::Graphics: {
        auto r = resolutions.at(prefs.resolution);
        return {tr("Рендерер", "Renderer") + "  " +
                    (prefs.renderer == "software" ? tr("Программный", "Software")
                                                 : "OpenGL"),
                tr("Разрешение", "Resolution") + "  " + std::to_string(r.w) + "x" + std::to_string(r.h),
                tr("Язык  Русский", "Language  English"),
                tr("Режим экрана", "Display mode") + "  " +
                    (prefs.fullscreen ? tr("Полный экран", "Fullscreen") : tr("Оконный", "Windowed")),
                last};
    }
    case Page::Sound:
        return {tr("Музыка", "Music") + "  " + on(prefs.music),
                tr("Громкость", "Volume") + "  " + std::to_string(prefs.volume) + "%", last};
    case Page::Controls: {
        std::ostringstream s;
        s << std::fixed << std::setprecision(1) << b.mouseSensitivity;
        return {menuTitle(Page::Keys, ru), tr("Чувствительность мыши", "Mouse sensitivity") + "  " + s.str(),
                tr("Обзор мышью", "Mouse look") + "  " + on(prefs.mouse), last};
    }
    case Page::Keys: {
        std::vector<std::string> rows;
        for (const auto &a : actions)
            rows.push_back(tr(a.ru, a.en) + "  " +
                           (capture && int(rows.size()) == choice ? tr("Нажмите клавишу", "Press a key")
                                                                  : keyLabel(a.key(b), ru)));
        rows.push_back(last);
        return rows;
    }
    case Page::Gameplay:
        return {tr("Постоянный бег", "Always run") + "  " + on(prefs.alwaysRun), last};
    default:
        return {};
    }
}
} // namespace smutard
