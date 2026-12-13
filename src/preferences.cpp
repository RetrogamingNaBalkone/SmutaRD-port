#include "preferences.hpp"
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
namespace smutard {
const std::array<KeyAction, 19> actions{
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
        if (k == "fps")
            p.showFps = v == "1";
        if (k == "fullscreen")
            p.fullscreen = v == "1";
        if (k == "music")
            p.music = v != "0";
        if (k == "mouse")
            p.mouse = v != "0";
        for (int i = 0; i < 2; ++i) {
            const std::string prefix = i ? "rd." : "smuta.";
            if (k == prefix + "poleaxe_charge")
                p.rules[i].poleaxeCharge = v != "0";
            if (k == prefix + "vertical_aim") {
                if (v == "off") p.rules[i].verticalAim = VerticalAim::Off;
                if (v == "unlimited") p.rules[i].verticalAim = VerticalAim::Unlimited;
                if (v == "original") p.rules[i].verticalAim = VerticalAim::Original;
            }
        }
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
    for (int i = 0; i < 2; ++i) {
        const char *prefix = i ? "rd." : "smuta.";
        s << prefix << "poleaxe_charge " << rules[i].poleaxeCharge << "\n"
          << prefix << "vertical_aim "
          << (rules[i].verticalAim == VerticalAim::Off ? "off" :
              rules[i].verticalAim == VerticalAim::Unlimited ? "unlimited" : "original") << "\n";
    }
    s << "fps " << showFps << "\n";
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
std::string menuHint(Page page, int choice, bool ru, const GameRules &rules) {
    auto tr = [ru](const char *r, const char *e) { return ru ? r : e; };
    switch (page) {
    case Page::Settings:
        switch (choice) {
        case 0: return tr("Рендер, экран, язык и счётчик FPS.", "Renderer, display, language and FPS.");
        case 1: return tr("Музыка и общая громкость.", "Music and master volume.");
        case 2: return tr("Клавиши и обзор мышью.", "Key bindings and mouse look.");
        case 3: return tr("Бег, секира и автоприцеливание.", "Running, poleaxe and auto-aim.");
        }
        break;
    case Page::Graphics:
        switch (choice) {
        case 0: return tr("Выберите программную отрисовку\nили ускорение OpenGL.",
                          "Choose software rendering\nor OpenGL acceleration.");
        case 1: return tr("Размер окна и разрешение\nпрограммного рендера.",
                          "Window size and software\nrendering resolution.");
        case 2: return tr("Меняет текст в обеих играх.\nОзвучка остаётся исходной.",
                          "Changes text in both games.\nVoices stay in the original language.");
        case 3: return tr("Alt+Enter переключает полный экран.", "Alt+Enter toggles fullscreen.");
        case 4: return tr("Частота кадров в правом верхнем углу.", "Shows frame rate in the top right.");
        }
        break;
    case Page::Sound:
        if (choice == 0) return tr("Музыка не влияет на звуки игры.", "Music can be muted separately.");
        if (choice == 1) return tr("Громкость музыки, речи и эффектов.", "Adjust music, voices and effects.");
        break;
    case Page::Controls:
        switch (choice) {
        case 0: return tr("Выберите действие и нажмите клавишу.\nEsc отменяет назначение.",
                          "Choose an action and press a key.\nEsc cancels the change.");
        case 1: return tr("Чем выше значение, тем быстрее\nповорачивается камера.",
                          "Higher values turn the camera faster.");
        case 2: return tr("Двигайте мышь для обзора\nи прицеливания.", "Use the mouse to look and aim.");
        }
        break;
    case Page::Gameplay:
        if (choice == 0) return tr("Клавиша бега переключает на шаг,\nесли постоянный бег включён.",
                                   "When enabled, hold Run to walk.");
        if (choice == 1) return tr("Выключите, чтобы бить без затрат.\nСчётчик заряда исчезнет.",
                                   "Turn off for unlimited swings.\nThe charge counter will disappear.");
        if (choice == 2) {
            switch (rules.verticalAim) {
            case VerticalAim::Original:
                return tr("Игра сама корректирует высоту\nвыстрела по своим исходным правилам.",
                          "Uses the original game's rules\nfor vertical aim correction.");
            case VerticalAim::Unlimited:
                return tr("Без ограничения угла поправки.\nДальность оружия не меняется.",
                          "No vertical correction limit.\nWeapon range stays the same.");
            case VerticalAim::Off:
                return tr("Наводите прицел по высоте вручную.\nРазброс сохраняется.",
                          "Aim vertically by hand.\nWeapon spread still applies.");
            }
        }
        break;
    default: return {};
    }
    return tr("Вернуться в предыдущее меню.", "Return to the previous menu.");
}

std::string menuTitle(Page p, bool ru) {
    switch (p) {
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
                                  bool checkpoint, bool capture, int choice, bool rd, bool switchable) {
    auto tr = [ru](const char *r, const char *e) -> std::string { return ru ? r : e; };
    auto on = [&](bool enabled) { return enabled ? tr("Вкл", "On") : tr("Выкл", "Off"); };
    auto last = tr("Назад", "Back");
    auto settings = menuTitle(Page::Settings, ru);
    switch (p) {
    case Page::Menu:
        return {(switchable ? "< " : "") + (rd ? std::string("Raising Dead") : tr("Смута", "Smuta")) +
                    (switchable ? " >" : ""),
                tr("Новая игра", "New game"),
                tr("Загрузить", "Load") + (checkpoint ? "" : tr("  Нет сохранения", "  No save")),
                settings, tr("Выход", "Quit")};
    case Page::Pause:
        return {tr("Продолжить", "Resume"), tr("Начать уровень заново", "Restart level"), settings,
                tr("Главное меню", "Main menu")};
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
                tr("Показывать FPS", "Show FPS") + "  " + on(prefs.showFps),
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
        return {tr("Постоянный бег", "Always run") + "  " + on(prefs.alwaysRun),
                tr("Расход заряда секиры", "Poleaxe charge use") + "  " + on(prefs.rules[rd].poleaxeCharge),
                tr("Вертикальное автоприцеливание", "Vertical auto-aim") + "  " +
                    (prefs.rules[rd].verticalAim == VerticalAim::Original ? tr("Оригинал", "Original") :
                     prefs.rules[rd].verticalAim == VerticalAim::Unlimited ? tr("Неограниченно", "Unlimited") :
                                                                        tr("Выключено", "Off")),
                last};
    default:
        return {};
    }
}
} // namespace smutard
