#include "audio.hpp"
#include "automap.hpp"
#include "checkpoint.hpp"
#include "frontend.hpp"
#include "input.hpp"
#include "objects.hpp"
#include "preferences.hpp"
#include "scene.hpp"
#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <shellapi.h>
#endif

namespace fs = std::filesystem;
struct Options {
    std::string game, renderer = "software", capture, language;
    fs::path data;
    int level = 1, frames = 0, difficulty = 1;
    bool mouse = true, direct = false, choseRenderer = false;
};
Options parse(int argc, char **argv) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        std::string key = argv[i];
        auto value = [&]() -> std::string {
            if (++i >= argc)
                throw std::runtime_error("Missing value for " + key);
            return argv[i];
        };
        if (key == "--game")
            o.game = value();
        else if (key == "--renderer") {
            o.renderer = value();
            o.choseRenderer = true;
        } else if (key == "--language") {
            o.language = value();
            if (o.language != "auto" && o.language != "ru" && o.language != "en")
                throw std::runtime_error("Choose --language auto, ru or en");
        } else if (key == "--data-root")
            o.data = fs::u8path(value());
        else if (key == "--level") {
            o.level = std::stoi(value());
            o.direct = true;
        } else if (key == "--difficulty")
            o.difficulty = std::stoi(value());
        else if (key == "--frames")
            o.frames = std::stoi(value());
        else if (key == "--capture")
            o.capture = value();
        else if (key == "--no-mouselook")
            o.mouse = false;
        else
            throw std::runtime_error("Unknown option " + key);
    }
    if (!o.game.empty() && o.game != "smuta" && o.game != "rd")
        throw std::runtime_error("Choose --game smuta or rd");
    if (o.renderer != "software" && o.renderer != "opengl" && o.renderer != "gles2")
        throw std::runtime_error("Unknown renderer");
    if (o.level < 1 || o.frames < 0)
        throw std::runtime_error("Invalid level or frame count");
    return o;
}

float viewScale(const fs::path &gameDir, bool rd) {
    if (!rd)
        return 1.f;
    std::ifstream in(gameDir / "data" / "Rd.ini");
    std::string line;
    while (std::getline(in, line)) {
        if (line.rfind("Win=", 0) != 0)
            continue;
        try {
            return std::clamp(std::stoi(line.substr(4)), 1, 32) / 32.f;
        } catch (const std::exception &) {
            break;
        }
    }
    return 1.f;
}

std::string preferredGL() {
#if defined(__linux__) && (defined(__arm__) || defined(__aarch64__))
    return "gles2";
#else
    const char *driver = SDL_GetCurrentVideoDriver();
    return driver && SDL_strcasecmp(driver, "kmsdrm") == 0 ? "gles2" : "opengl";
#endif
}

using Window = std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)>;
Window createWindow(const Options &o, const smutard::Preferences &prefs, bool fullscreen = false) {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    auto r = smutard::resolutions.at(prefs.resolution);
    auto create = [&](Uint32 flags) {
        return Window(SDL_CreateWindow(o.game == "rd" ? "Raising Dead" : "Смута", SDL_WINDOWPOS_CENTERED,
                                SDL_WINDOWPOS_CENTERED, r.w, r.h,
                                SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN | flags),
               SDL_DestroyWindow);
    };
    // Reserve a compatible pixel format, without requiring a context for software.
    auto window = create(SDL_WINDOW_OPENGL);
    if (!window && prefs.renderer == "software")
        window = create(0);
    if (!window)
        throw std::runtime_error(SDL_GetError());
    if (fullscreen && SDL_SetWindowFullscreen(window.get(), SDL_WINDOW_FULLSCREEN_DESKTOP) < 0)
        throw std::runtime_error(SDL_GetError());
    return window;
}
// Keep the latch across game changes so a held stick cannot switch back.
struct MenuStick {
    int x = 0, y = 0;
    int move(const SDL_ControllerAxisEvent &axis) {
        int &held = axis.axis == SDL_CONTROLLER_AXIS_LEFTX ? x : y;
        const int value = axis.value;
        if (std::abs(value) < 10000) held = 0;
        const int direction = value > 18000 ? 1 : value < -18000 ? -1 : 0;
        if (!direction || direction == held) return 0;
        held = direction;
        return direction;
    }
};

int playGame(Options &o, Window &window, MenuStick &stick, bool hasSmuta, bool hasRD) {
    const auto settings = o.data / "user-data";
    const auto savePath = settings / o.game / "checkpoint.txt";
    auto sharedFile = [&](const char *name) {
        const auto dest = settings / name;
        if (fs::exists(dest)) return dest;
        fs::path latest;
        for (auto game : {"smuta", "rd"}) {
            const auto old = settings / game / name;
            if (fs::is_regular_file(old) && (latest.empty() ||
                fs::last_write_time(old) > fs::last_write_time(latest))) latest = old;
        }
        if (latest.empty()) return dest;
        // Never overwrite an existing shared profile or modify the old ones.
        if (o.frames) return latest;
        std::error_code ec;
        fs::copy_file(latest, dest, ec);
        if (!ec || fs::exists(dest)) return dest;
        SDL_Log("Could not import %s: %s", name, ec.message().c_str());
        return latest;
    };
    const bool rd = o.game == "rd";
    const int levelCount = rd ? 11 : 10;
    auto checkpoint = readCheckpoint(savePath, levelCount);
    std::error_code readError;
    bool unreadableSave = !checkpoint && (fs::exists(savePath, readError) || readError);
    bool saveFailed = false;
    const std::string saveWarning = "Progress not saved";
    auto prefs = smutard::Preferences::load(sharedFile("settings.ini"));
    // A command-line override lasts for this run, even across map transitions.
    auto language = o.language.empty() ? prefs.language : o.language;
    bool ru = language == "ru" || (language == "auto" && !rd);
    if (!o.mouse)
        prefs.mouse = false;
    const bool forcedGL = o.choseRenderer && o.renderer != "software";
    std::string hardware = forcedGL ? o.renderer : preferredGL();
    if (o.choseRenderer || prefs.renderer != "software")
        prefs.renderer = o.choseRenderer && !forcedGL ? "software" : hardware;
    std::unique_ptr<smutard::Input> controls;
    smutard::Audio audio;
    using Mode = smutard::Page;
    audio.setVolume(prefs.volume);
    audio.setMusicEnabled(prefs.music);
    Mode mode = (o.direct || o.frames) ? Mode::Play : Mode::Menu;
    Mode settingsParent = Mode::Menu;
    bool capturing = false;
    int choice = 0, frame = 0;
    bool resumeCheckpoint = false;
    for (;;) {
        auto world = smutard::World::load(o.data / o.game, rd, o.level, o.difficulty);
        world.frontend->setLanguage(language);
        Scene scene = makeScene(world);
        scene.scale = viewScale(o.data / o.game, rd);
        View camera = spawnView(world);
        smutard::Gameplay game(world);
        game.rules = prefs.rules[rd];
        smutard::Automap map;
        bool wasMap = false;
        if (resumeCheckpoint && checkpoint)
            restoreInventory(*checkpoint, game);
        resumeCheckpoint = false;
        float saveWarningSeconds = 0;
        if (mode == Mode::Play && !o.frames) {
            checkpoint = Checkpoint{o.level,       game.health, game.maxHealth, game.weapon, game.ammo,
                                    game.capacity, game.owned,  o.difficulty,   game.lives};
            unreadableSave = false;
            try {
                saveCheckpoint(savePath, o.level, o.difficulty, game);
                saveFailed = false;
            } catch (const std::exception &e) {
                saveFailed = true;
                saveWarningSeconds = 5;
                SDL_Log("%s", e.what());
            }
        }
        audio.music(o.data / o.game, rd, mode == Mode::Play ? o.level : 0);
        auto makeBackend = [&](SDL_Window *win, const smutard::Preferences &options) {
            auto r = smutard::resolutions.at(options.resolution);
            return options.renderer == "software" ? software(win, r.w, r.h)
                                                  : opengl(win, scene, options.renderer == "gles2");
        };
        std::unique_ptr<Backend> backend;
        auto changeVideo = [&](smutard::Preferences &next, bool startup) {
            const bool full = next.fullscreen && !o.frames;
            auto oldContext = SDL_GL_GetCurrentContext();
            bool alternate = !forcedGL;
            for (;;) {
                try {
                    const bool first = !window;
                    const bool es = (next.renderer == "software" ? hardware : next.renderer) == "gles2";
                    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, es ? 0 : 1);
                    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, es ? SDL_GL_CONTEXT_PROFILE_ES : 0);
                    if (first)
                        window = createWindow(o, next, full);
                    backend = makeBackend(window.get(), next);
                    if (first && !o.frames)
                        SDL_ShowWindow(window.get());
                    if (next.renderer != "software")
                        hardware = next.renderer;
                    return;
                } catch (const std::exception &error) {
                    if (oldContext)
                        SDL_GL_MakeCurrent(window.get(), oldContext);
                    if (next.renderer == "software" || forcedGL)
                        throw;
                    SDL_Log("Could not start %s: %s", next.renderer.c_str(), error.what());
                    if (alternate) {
                        next.renderer = next.renderer == "opengl" ? "gles2" : "opengl";
                        alternate = false;
                    } else if (startup) {
                        next.renderer = "software";
                    } else {
                        throw;
                    }
                }
            }
        };
        changeVideo(prefs, true);
        if (!controls) {
            SDL_SetWindowTitle(window.get(), rd ? "Raising Dead" : "Смута");
            controls = std::make_unique<smutard::Input>(window.get(), false);
            controls->readBindings(sharedFile("controls.ini"));
        }
        auto &input = *controls;
        // A release while a menu is open never reaches gameplay input.
        // Restart and Continue reuse the same Input and SDL window.
        input.clearHeld();
        input.centerView();
        int attempt = 0, attemptTicks = 0;
        double attemptMs = 0;
        // Direct level launches and frame captures start in live gameplay.
        const bool showAttempts = !o.direct && !o.frames;
        auto beginAttempt = [&] {
            ++attempt;
            input.beginAttempt();
            input.setMouseLook(false);
            attemptTicks = 0;
            attemptMs = 0;
            mode = Mode::AttemptStart;
            choice = 0;
        };
        if (mode == Mode::Play && showAttempts)
            beginAttempt();
        else
            input.setMouseLook(mode == Mode::Play && prefs.mouse);
        auto previous = SDL_GetPerformanceCounter();
        smutard::Texture layer, sight, fpsLabel;
        Uint64 fpsStart = 0;
        unsigned fpsFrames = 0, fpsValue = 0;
        int sightHeight = 0;
        int scrollAnchor = 0;
        int previousChoice = -1, previousHealth = -1, previousAmmo = -1;
        std::string previousNotice;
        Mode previousMode = Mode::Play;
        std::string videoError;
        auto toggleFullscreen = [&] {
            videoError.clear();
            const bool full = !prefs.fullscreen;
            if (SDL_SetWindowFullscreen(window.get(), full ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0) < 0) {
                videoError = SDL_GetError();
                previousChoice = -1;
                return;
            }
            prefs.fullscreen = full;
            if (!full) {
                const auto r = smutard::resolutions.at(prefs.resolution);
                SDL_SetWindowSize(window.get(), r.w, r.h);
            }
            prefs.save(settings / "settings.ini");
            previousChoice = -1;
        };
        double exitFlashMs = 0;
        bool reload = false;
        while (!reload) {
            const bool awaitingAttempt = mode == Mode::Attempt;
            bool refreshWindow = false;
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                if (e.type == SDL_WINDOWEVENT || e.type == SDL_RENDER_TARGETS_RESET ||
                    e.type == SDL_RENDER_DEVICE_RESET)
                    refreshWindow = true;
                if (e.type == SDL_CONTROLLERDEVICEREMOVED || mode == Mode::Play) stick = {};
                if (e.type == SDL_QUIT)
                    return 0;
                // Explicit game bindings take priority over F3 and F11.
                if (!capturing && e.type == SDL_KEYDOWN && !e.key.repeat &&
                    (e.key.keysym.sym == SDLK_F11 || (mode == Mode::Play && e.key.keysym.sym == SDLK_F3) ||
                     (e.key.keysym.sym == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT)))) {
                    const bool playing = mode == Mode::Play || mode == Mode::AttemptStart || mode == Mode::Attempt;
                    const bool bound = playing && e.key.keysym.sym != SDLK_RETURN &&
                        std::any_of(smutard::actions.begin(), smutard::actions.end(), [&](const auto &action) {
                            return action.key(input.bindings) == e.key.keysym.scancode;
                        });
                    if (!bound) {
                        if (e.key.keysym.sym == SDLK_F3) {
                            prefs.showFps = !prefs.showFps;
                            prefs.save(settings / "settings.ini");
                        } else {
                            toggleFullscreen();
                        }
                        continue;
                    }
                }
                if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_FOCUS_LOST)
                    map.keyHeld = map.buttonHeld = false;
                if (mode == Mode::Play && game.health > 0) {
                    const bool mapKey = (e.type == SDL_KEYDOWN || e.type == SDL_KEYUP) &&
                        e.key.keysym.scancode == input.bindings.automap;
                    const bool mapButton = (e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP) &&
                        e.cbutton.button == input.bindings.padMap;
                    if (mapKey || mapButton) {
                        auto &held = mapKey ? map.keyHeld : map.buttonHeld;
                        if (e.type == SDL_KEYUP || e.type == SDL_CONTROLLERBUTTONUP) {
                            if (held) map.open = !map.open;
                            held = false;
                        } else if (mapButton || (!e.key.repeat && !(e.key.keysym.mod & KMOD_ALT))) held = true;
                        continue;
                    }
                }
                if (mode == Mode::Play || e.type == SDL_WINDOWEVENT || e.type == SDL_CONTROLLERDEVICEADDED ||
                    e.type == SDL_CONTROLLERDEVICEREMOVED)
                    input.handle(e);
                else
                    input.observeController(e);
                if (capturing) {
                    if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                        auto code = e.key.keysym.scancode;
                        if (code != SDL_SCANCODE_ESCAPE && code != SDL_SCANCODE_UNKNOWN) {
                            auto &field = smutard::actions.at(choice).key(input.bindings);
                            auto old = field;
                            for (auto &action : smutard::actions)
                                if (action.key(input.bindings) == code)
                                    action.key(input.bindings) = old;
                            field = code;
                            smutard::saveControls(settings / "controls.ini", input.bindings);
                        }
                        capturing = false;
                        previousChoice = -1;
                    } else if ((e.type == SDL_CONTROLLERBUTTONDOWN &&
                                e.cbutton.button == SDL_CONTROLLER_BUTTON_B) ||
                               (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_RIGHT)) {
                        capturing = false;
                        previousChoice = -1;
                    }
                    continue;
                }
                bool key = e.type == SDL_KEYDOWN && !e.key.repeat;
                bool pad = e.type == SDL_CONTROLLERBUTTONDOWN;
                auto code = key ? e.key.keysym.sym : SDLK_UNKNOWN;
                int button = pad ? e.cbutton.button : -1;
                bool back = code == SDLK_ESCAPE || button == SDL_CONTROLLER_BUTTON_B;
                bool enter = code == SDLK_RETURN || code == SDLK_SPACE || button == SDL_CONTROLLER_BUTTON_A ||
                             (mode != Mode::Play && e.type == SDL_MOUSEBUTTONDOWN &&
                              e.button.button == SDL_BUTTON_LEFT);
                auto open = [&](Mode next, int selected = 0) {
                    mode = next;
                    choice = selected;
                    scrollAnchor = selected;
                    previousChoice = -1;
                };
                auto resume = [&] {
                    audio.setEffectsPaused(false);
                    input.resumeFromPause();
                    input.setMouseLook(prefs.mouse);
                    open(Mode::Play);
                };
                if ((mode == Mode::AttemptStart || mode == Mode::Attempt) &&
                    (e.type == SDL_KEYUP || (key && !enter && !back &&
                     e.key.keysym.scancode != input.bindings.use && e.key.keysym.scancode != input.bindings.fire)))
                    input.trackMovement(e.key);
                if (mode == Mode::ExitHit || mode == Mode::AttemptStart) continue;
                if (mode == Mode::Attempt) {
                    if (enter || back || button == SDL_CONTROLLER_BUTTON_START ||
                        (key && (e.key.keysym.scancode == input.bindings.use ||
                                 e.key.keysym.scancode == input.bindings.fire))) {
                        input.finishAttempt();
                        input.setMouseLook(prefs.mouse);
                        open(Mode::Play);
                    }
                    continue;
                }
                if (mode == Mode::LevelResult) {
                    if (!(enter || back || (key && e.key.keysym.scancode == input.bindings.use))) continue;
                    if (!game.lives || o.level == levelCount) {
                        mode = Mode::Menu;
                        choice = !game.lives && checkpoint ? 2 : 0;
                        o.level = 1;
                    } else {
                        mode = Mode::Play;
                        ++o.level;
                        checkpoint =
                            Checkpoint{o.level,       game.health, game.maxHealth, game.weapon, game.ammo,
                                       game.capacity, game.owned,  o.difficulty,   smutard::Gameplay::levelLives};
                        resumeCheckpoint = true;
                    }
                    reload = true;
                    break;
                }
                if (mode != Mode::Play) {
                    int dx = 0, dy = 0;
                    if (e.type == SDL_CONTROLLERAXISMOTION) {
                        if (e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX) dx = stick.move(e.caxis);
                        if (e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) dy = stick.move(e.caxis);
                    }
                    const bool up = dy < 0 || code == SDLK_UP || button == SDL_CONTROLLER_BUTTON_DPAD_UP;
                    const bool down = dy > 0 || code == SDLK_DOWN || button == SDL_CONTROLLER_BUTTON_DPAD_DOWN;
                    const bool left = dx < 0 || code == SDLK_LEFT || button == SDL_CONTROLLER_BUTTON_DPAD_LEFT;
                    const bool right = dx > 0 || code == SDLK_RIGHT || button == SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
                    auto rows = smutard::menuRows(mode, ru, prefs, input.bindings, checkpoint.has_value(),
                                                  capturing, choice, rd, hasSmuta && hasRD);
                    int n = mode == Mode::Difficulty ? 3 : int(rows.size());
                    if (e.type == SDL_MOUSEWHEEL && n > 0) {
                        const int delta = std::clamp(e.wheel.y, -n, n);
                        if (delta) {
                            const int step = e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? delta : -delta;
                            scrollAnchor = choice = std::clamp(choice + step, 0, n - 1);
                        }
                        continue;
                    }
                    const bool hover = e.type == SDL_MOUSEMOTION;
                    if (hover || (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)) {
                        int w, h;
                        SDL_GetWindowSize(window.get(), &w, &h);
                        auto box = gameViewport(w, h);
                        // GL measures the viewport from the bottom of the window.
                        if (prefs.renderer != "software") box.y = h - box.y - box.h;
                        const SDL_Point point = hover ? SDL_Point{e.motion.x, e.motion.y} : SDL_Point{e.button.x, e.button.y};
                        int idx = -1;
                        if (SDL_PointInRect(&point,&box)) {
                            auto sample = [](int pixel, int size, int extent) {
                                return int(1LL * pixel * size / extent);
                            };
                            int x = sample(point.x - box.x,world.frontend->title.width,box.w);
                            int y = sample(point.y - box.y,world.frontend->title.height,box.h);
                            if (mode == Mode::Difficulty) {
                                if (x >= 70 && x < 95 + world.frontend->difficultyRows.width && y >= 50 &&
                                    y < 50 + 23 * 3)
                                    idx = (y - 50) / 23;
                            } else {
                                const auto hit = world.frontend->optionAt(x, y, scrollAnchor, n);
                                if (!hit.activate && hover) continue;
                                if (!hit.activate && hit.row >= 0) scrollAnchor = hit.row;
                                idx = hit.row;
                                enter = hit.activate;
                            }
                        }
                        if (idx >= 0)
                            choice = idx;
                        else
                            enter = false;
                        if (hover) continue;
                    }
                    if (up || down)
                        scrollAnchor = choice = (choice + n + (up ? -1 : 1)) % n;
                    int dir = left ? -1 : 1;
                    const bool change = left || right || enter;
                    if (mode == Mode::Difficulty) {
                        if (back)
                            open(Mode::Menu, 1);
                        else if (enter) {
                            o.difficulty = choice + 1;
                            open(Mode::Play);
                            reload = true;
                        }
                    } else if (mode == Mode::Menu) {
                        if (back || (enter && choice == 4))
                            return 0;
                        if (change && choice == 0 && hasSmuta && hasRD) {
                            o.game = rd ? "smuta" : "rd";
                            o.direct = false;
                            o.level = o.difficulty = 1;
                            return 2;
                        } else if (enter && choice == 3) {
                            settingsParent = Mode::Menu;
                            open(Mode::Settings);
                        } else if (enter && (choice == 1 || (choice == 2 && checkpoint))) {
                            resumeCheckpoint = choice == 2;
                            o.level = resumeCheckpoint ? checkpoint->level : 1;
                            o.difficulty = resumeCheckpoint ? checkpoint->difficulty : 1;
                            if (!rd && !resumeCheckpoint)
                                open(Mode::Difficulty);
                            else {
                                open(Mode::Play);
                                reload = true;
                            }
                        }
                    } else if (mode == Mode::Pause) {
                        if (back || (enter && choice == 0))
                            resume();
                        else if (enter && choice == 1) {
                            resumeCheckpoint = checkpoint && checkpoint->level == o.level;
                            open(Mode::Play);
                            reload = true;
                        } else if (enter && choice == 2) {
                            settingsParent = Mode::Pause;
                            open(Mode::Settings);
                        } else if (enter && choice == 3) {
                            open(Mode::Menu);
                            reload = true;
                        }
                    } else if (mode == Mode::Settings) {
                        static constexpr Mode pages[] = {Mode::Graphics, Mode::Sound, Mode::Controls,
                                                         Mode::Gameplay};
                        if (back || (enter && choice == 4))
                            open(settingsParent, settingsParent == Mode::Pause ? 2 : 3);
                        else if (enter)
                            open(pages[choice]);
                    } else if (back || (enter && choice == n - 1)) {
                        if (mode == Mode::Keys)
                            open(Mode::Controls);
                        else
                            open(Mode::Settings, mode == Mode::Graphics   ? 0
                                                 : mode == Mode::Sound    ? 1
                                                 : mode == Mode::Controls ? 2
                                                                          : 3);
                    } else if (change && choice != n - 1) {
                        if (mode == Mode::Graphics && choice == 3) {
                            toggleFullscreen();
                            continue;
                        }
                        if (mode == Mode::Graphics && choice == 4) {
                            prefs.showFps = !prefs.showFps;
                        } else if (mode == Mode::Graphics && choice == 2) {
                            ru = !ru;
                            language = prefs.language = ru ? "ru" : "en";
                            world.frontend->setLanguage(language);
                            videoError.clear();
                        } else if (mode == Mode::Graphics) {
                            videoError.clear();
                            auto next = prefs;
                            if (choice == 0)
                                next.renderer = prefs.renderer == "software" ? hardware : "software";
                            else
                                next.resolution = (next.resolution + int(smutard::resolutions.size()) + dir) %
                                                  smutard::resolutions.size();
                            try {
                                if (next.renderer != prefs.renderer) {
                                    changeVideo(next, false);
                                } else {
                                    // Keep the native window, input focus and GL context alive.
                                    if (next.renderer == "software")
                                        backend = makeBackend(window.get(), next);
                                    if (!prefs.fullscreen) {
                                        const auto size = smutard::resolutions.at(next.resolution);
                                        SDL_SetWindowSize(window.get(), size.w, size.h);
                                    }
                                }
                                if (settingsParent == Mode::Pause && prefs.resolution != next.resolution) {
                                    // A change in pixel units is not a look command at a door.
                                    const int h = backend->height();
                                    const int horizon = input.resizeLook(h);
                                    if (game.awaitingUse())
                                        game.resizeDeathView(camera, h);
                                    else
                                        camera.setHorizon(horizon, h, camera.pitchHalfDegrees);
                                }
                                prefs = next;
                            } catch (const std::exception &ex) {
                                videoError = ex.what();
                            }
                        } else if (mode == Mode::Sound) {
                            if (choice == 0)
                                prefs.music = !prefs.music;
                            else
                                prefs.volume = std::clamp(prefs.volume + dir * 10, 0, 100);
                            audio.setMusicEnabled(prefs.music);
                            audio.setVolume(prefs.volume);
                        } else if (mode == Mode::Controls) {
                            if (choice == 0) {
                                if (enter)
                                    open(Mode::Keys);
                                continue;
                            }
                            if (choice == 1) {
                                input.bindings.mouseSensitivity = std::clamp(
                                    std::round(input.bindings.mouseSensitivity * 10 + dir) / 10, .1f, 5.f);
                                smutard::saveControls(settings / "controls.ini", input.bindings);
                            } else
                                prefs.mouse = !prefs.mouse;
                        } else if (mode == Mode::Keys)
                            capturing = enter;
                        else if (mode == Mode::Gameplay) {
                            if (choice == 0)
                                prefs.alwaysRun = !prefs.alwaysRun;
                            else if (choice == 1)
                                prefs.rules[rd].poleaxeCharge = !prefs.rules[rd].poleaxeCharge;
                            else if (choice == 2)
                                prefs.rules[rd].verticalAim = smutard::VerticalAim((int(prefs.rules[rd].verticalAim) + dir + 3) % 3);
                            game.rules = prefs.rules[rd];
                        }
                        prefs.save(settings / "settings.ini");
                        previousChoice = -1;
                    }
                } else if (mode == Mode::Play) {
                    if (key && e.key.keysym.scancode == input.bindings.toggleMouse) {
                        prefs.mouse = input.mouseLook();
                        prefs.save(settings / "settings.ini");
                    }
                    if (map.open && back) {
                        map.close();
                        continue;
                    }
                    if (back || button == SDL_CONTROLLER_BUTTON_START) {
                        map.close();
                        prefs.mouse = input.mouseLook();
                        input.setMouseLook(false);
                        audio.setEffectsPaused(true);
                        mode = Mode::Pause;
                        choice = 0;
                    } else if (key) {
                        auto &slots = input.bindings.weapons;
                        auto slot = std::find(slots.begin(), slots.end(), e.key.keysym.scancode);
                        if (slot != slots.end())
                            game.selectWeaponFromInput(1 + int(slot - slots.begin()));
                    } else if (e.type == SDL_MOUSEWHEEL)
                        game.cycleWeapon(e.wheel.y);
                    else if (button == SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)
                        game.cycleWeapon(1);
                    else if (button == SDL_CONTROLLER_BUTTON_LEFTSHOULDER)
                        game.cycleWeapon(-1);
                }
            }
            if (reload)
                break;
            auto now = SDL_GetPerformanceCounter();
            const double elapsed = double(now - previous) / SDL_GetPerformanceFrequency();
            float dt = std::min(.15f, float(elapsed));
            previous = now;
            // While the attempt message is up the original timer keeps its
            // reference edge. On confirmation, run at most the current tick
            // plus two overdue ticks (SMUTA 0x4254b7, RD 0x40214e).
            if (awaitingAttempt) {
                attemptMs = std::min(165., attemptMs + elapsed * 1000.);
                if (mode == Mode::Play) dt = float(attemptMs * .001);
            }
            if (mode == Mode::ExitHit) {
                exitFlashMs -= dt * 1000.;
                if (exitFlashMs <= .001) mode = Mode::LevelResult;
            }
            const bool starting = mode == Mode::AttemptStart;
            if (starting) {
                // Both games wait for a 55 ms clock edge before each of the
                // five startup passes. Present each step and dispatch its own
                // sounds before the next one, including after a respawn.
                attemptMs += dt * 1000.;
                if (attemptMs < 55. - .00001) {
                    SDL_Delay(1);
                    continue;
                }
                attemptMs -= 55.;
                dt = .055f;
            }
            if (mode == Mode::Play || starting) {
                const int height = backend->height();
                const bool waiting = game.awaitingUse();
                const auto commands = (starting || awaitingAttempt) ? smutard::InputFrame{} :
                    input.sample(dt, height, game.health > 0 && !waiting && !world.floors.teleporting());
                const bool revived = game.playFrame(world, camera, commands, dt, height, prefs.alwaysRun);
                if (revived)
                    input.centerView();
                else if (waiting && !game.awaitingUse())
                    input.restoreLook(camera.horizon, camera.pitchHalfDegrees);
                for (const auto &event : game.soundEvents)
                    audio.dispatch(*world.soundBank, event);
                // Smuta may carry zero HP through the exit. The attempt
                // counter still advances before the player confirms death.
                if (starting && ++attemptTicks == 5) mode = Mode::Attempt;
                if (revived && showAttempts && !game.exitReached) {
                    beginAttempt();
                    continue;
                }
                // Losing the last life opens the same statistics as a normal
                // exit, even on the final map (0x425967 / 0x4026a2).
                if (!game.lives || game.exitReached) {
                    // Both originals present the hit before testing the exit flag.
                    // Freeze simulation and finish the flash before drawing results.
                    exitFlashMs = game.remainingFlashMs();
                    mode = game.damageFlash() ? Mode::ExitHit : Mode::LevelResult;
                    audio.stopDoorLoops();
                    input.clearHeld();
                    input.setMouseLook(false);
                }
            }
            if (mode != Mode::Play || game.health <= 0) map.close();
            if (mode == Mode::Play || mode == Mode::AttemptStart) map.discover(world,camera,scene.scale);
            const int outputHeight = backend->height();
            int ammo = game.displayedAmmo();
            const bool showWorld = mode == Mode::Play || mode == Mode::ExitHit || mode == Mode::AttemptStart;
            if (mode == Mode::Play && saveWarningSeconds > 0) saveWarningSeconds -= dt;
            const std::string &notice = saveWarningSeconds > 0 && game.health && game.notice.empty()
                ? saveWarning : game.notice;
            const bool overlayChanged = map.open ? map.needsRedraw(world,game) :
                ammo != previousAmmo || notice != previousNotice || (showWorld && sightHeight != outputHeight);
            const bool rebuildOverlay = map.open != wasMap || overlayChanged || mode != previousMode ||
                                        choice != previousChoice || game.health != previousHealth;
            // A paused screen has no animation. Keep pumping input and the attempt
            // clock, but only present on change or when the window needs repainting.
            if (!showWorld && !rebuildOverlay && !refreshWindow && !o.frames) {
                SDL_Delay(16);
                continue;
            }
            if (rebuildOverlay) {
                if (map.open)
                    layer = map.draw(world,game,camera,o.level);
                else if (showWorld || mode == Mode::Attempt || mode == Mode::LevelResult) {
                    const int hudHeight = rd ? 480 : showWorld ? outputHeight : 200;
                    const int hudWidth = rd ? 640 : showWorld ? outputHeight * 4 / 3 : 320;
                    layer = world.frontend->hud(game.health, ammo, hudWidth, hudHeight,
                                                game.lives ? notice : "");
                    if (mode == Mode::Attempt)
                        world.frontend->drawAttempt(layer, attempt);
                    if (mode == Mode::LevelResult)
                        world.frontend->drawResult(layer, game.lives && o.level == levelCount, game.elapsedMinutes(),
                                                   game.kills, world.objects->totalEnemies);
                } else if (mode == Mode::Difficulty)
                    layer = world.frontend->difficulty(choice);
                else {
                    auto rows = smutard::menuRows(mode, ru, prefs, input.bindings, checkpoint.has_value(),
                                                  capturing, choice, rd, hasSmuta && hasRD);
                    auto title = smutard::menuTitle(mode, ru);
                    if (mode == Mode::Menu && unreadableSave)
                        title = ru ? "Сохранение недоступно" : "Cannot load save";
                    if ((mode == Mode::Pause || mode == Mode::Menu) && saveFailed)
                        title = ru ? "Прогресс не сохранён" : "Progress not saved";
                    if (mode == Mode::Graphics && !videoError.empty())
                        title = ru ? "Видеорежим недоступен" : "Video mode unavailable";
                    layer = world.frontend->options(title, rows, choice, scrollAnchor,
                            smutard::menuHint(mode, choice, ru, game.rules));
                }
                scene.overlay = &layer;
                // Attempt and results use a transparent HUD over the frozen world.
                scene.opaqueOverlay = map.open || (!showWorld && mode != Mode::Attempt && mode != Mode::LevelResult);
                ++scene.overlayRevision;
                wasMap = map.open;
                previousMode = mode;
                previousChoice = choice;
                previousHealth = game.health;
                previousAmmo = ammo;
                previousNotice = notice;
            }
            if (showWorld && sightHeight != outputHeight) {
                sight = world.frontend->scaledSight(outputHeight*4/3,outputHeight,scene.scale);
                sightHeight = outputHeight;
                ++scene.sightRevision;
            }
            const auto renderCamera = game.renderView(world, camera);
            if (!scene.opaqueOverlay) {
                beginSprites(scene);
                addDoors(scene, world);
                addActors(scene, renderCamera, outputHeight, world, game);
                scene.sortBillboards();
                updateHand(scene, *world.objects, outputHeight, game.hudFrame, game.hudShift, game.hudOffsets);
            }
            scene.damageFlash = showWorld && game.damageFlash();
            scene.sight = showWorld && !map.open && !sight.pixels.empty() ? &sight : nullptr;
            scene.fps = nullptr;
            if (prefs.showFps && mode == Mode::Play) {
                // Count rendered frames only. Restart the sample after menus or pause.
                const unsigned oldValue = fpsValue;
                if (!fpsFrames) {
                    fpsStart = now;
                    fpsValue = 0;
                } else {
                    const double seconds = double(now - fpsStart) / SDL_GetPerformanceFrequency();
                    if (seconds >= 0.5) {
                        fpsValue = unsigned(fpsFrames / seconds + 0.5);
                        fpsFrames = 0;
                        fpsStart = now;
                    }
                }
                ++fpsFrames;
                const int scale = outputHeight >= 480 ? 2 : 1;
                if (oldValue != fpsValue || fpsLabel.height != 12 * scale) {
                    fpsLabel = world.frontend->fpsLabel(fpsValue, scale);
                    ++scene.fpsRevision;
                }
                scene.fps = &fpsLabel;
            } else {
                fpsFrames = 0;
            }
            ++frame;
            backend->draw(scene, renderCamera, frame == std::max(1, o.frames) ? o.capture : "");
            if (o.frames && frame >= o.frames) {
                std::cout << o.game << " " << prefs.renderer << " frames=" << frame
                          << " cells=" << world.cells.size() << " textures=" << world.textures.size()
                          << " camera=" << camera.x << "," << camera.y << "," << camera.z << "\n";
                return 0;
            }
            if (!backend->vsync && (prefs.renderer == "software" || mode != Mode::Play))
                SDL_Delay(mode == Mode::Play ? 1 : 16);
        }
    }
    return 0;
}
int run(Options o) {
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_TIMER) < 0)
        throw std::runtime_error(SDL_GetError());
    struct Quit {
        ~Quit() { SDL_Quit(); }
    } quit;
    if (o.data.empty()) {
        char *path = SDL_GetBasePath();
        if (!path)
            throw std::runtime_error(SDL_GetError());
        o.data = fs::u8path(path);
        SDL_free(path);
    }
    // The main menu loads the first map for its background. A standalone RD
    // archive without that map must not be offered as a playable installation.
    const bool hasSmuta = fs::is_regular_file(o.data / "smuta" / "SMUTA.DAT");
    const auto rdData = o.data / "rd" / "data";
    const bool rdArchive = fs::is_regular_file(rdData / "Rd-1.dat");
    const bool hasRD = rdArchive && fs::is_regular_file(rdData / "Level1-1.lv");
    bool chooser = o.game.empty();
    if (chooser) {
        if (!hasSmuta && !hasRD && !o.direct) {
            std::string message;
            if (o.language != "en")
                message += "Скопируйте установленную игру в папку smuta или rd, сохранив вложенность файлов.\n";
            if (o.language != "ru")
                message += "Copy either installed game into smuta or rd, keeping its folder structure.\n";
            throw std::runtime_error(message + "\n" + o.data.u8string() +
                                     "\n\nSmuta\n  smuta/SMUTA.DAT\n\nRaising Dead\n  rd/data/Rd-1.dat"
                                     "\n  rd/data/Level1-1.lv ... Level11-1.lv");
        }
        o.game = !hasSmuta && rdArchive ? "rd" : "smuta";
    }
    Window window(nullptr, SDL_DestroyWindow);
    MenuStick stick;
    for (;;) {
        int result = playGame(o, window, stick, hasSmuta, hasRD);
        if (result != 2)
            return result;
    }
}
int main(int argc, char **argv) {
#ifdef _WIN32
    int count = 0;
    auto wide = CommandLineToArgvW(GetCommandLineW(), &count);
    std::vector<std::string> utf8;
    std::vector<char *> args;
    if (wide) {
        for (int i = 0; i < count; ++i)
            utf8.push_back(fs::path(wide[i]).u8string());
        LocalFree(wide);
        for (auto &argument : utf8)
            args.push_back(argument.data());
        argc = count;
        argv = args.data();
    }
#endif
    if (argc == 2 && std::string(argv[1]) == "--help") {
        std::puts(
            "smutard [--game smuta|rd] [--renderer software|opengl|gles2] [--level N] [--difficulty 1..3]\n"
            "        [--data-root DIR] [--language auto|ru|en] [--no-mouselook] [--frames N] [--capture "
            "FILE.png]");
        return 0;
    }
    try {
        return run(parse(argc, argv));
    } catch (const std::exception &e) {
        std::cerr << "SmutaRD: " << e.what() << "\n";
        if (argc == 1)
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "SmutaRD", e.what(), nullptr);
        return 1;
    }
}
