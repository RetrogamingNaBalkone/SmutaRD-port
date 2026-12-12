#include "../../src/scene.hpp"
#include "../../src/frontend.hpp"
#include <SDL.h>
#include <stdexcept>

static int pollResult(SDL_Event *);
static Uint64 testClock();
static View enterExit(const smutard::World &);
static std::unique_ptr<Backend> captureResult(SDL_Window *, int, int);
static std::unique_ptr<Backend> captureGL(SDL_Window *, const Scene &, bool);
#include "../../src/checkpoint.hpp"
#include "../../src/input.hpp"
static int exitHealth, hitFrames;
static bool hitPending;
namespace smutard {
struct ResultGameplay : Gameplay {
    using Gameplay::Gameplay;
    bool playFrame(World &w, View &v, InputFrame input, float dt, int height, bool run) {
        // Launch a hostile flight in the exit cell before the first timer pass.
        // Turn away from solid walls which would consume the damage packet.
        if (hitPending) {
            hitPending = false;
            lives = 1; // A lethal exit on the last life still starts a fresh map.
            for (int i = 0; i < 4; ++i) {
                const auto [x,y] = w.doors.facingCell(v.x,v.y,v.yaw);
                if (!w.cells[y*w.width+x].wallAbsorbsHit() && !w.doors.hit(float(x),float(y))) break;
                v.yaw += 1.570796327f;
            }
            auto &shot = shots.emplace_back();
            shot.x = v.x;
            shot.y = v.y;
            shot.z = v.z - 10.f/w.cellSide;
            shot.type = 2;
            shot.hostile = true;
            shot.damage = 100 - exitHealth;
        }
        const bool revived = Gameplay::playFrame(w,v,input,dt,height,run);
        if (exitReached && (health != exitHealth || lives != (exitHealth<100?1:5) || revived || awaitingUse() ||
                            damageFlash() != (exitHealth < 100)))
            throw std::runtime_error("Exit contact mismatch at HP " + std::to_string(health));
        if (!exitReached && v.x==w.spawnX && v.y==w.spawnY && lives!=5)
            throw std::runtime_error("Previous level's lives leaked to next map");
        return revived;
    }
};
}
#define Gameplay ResultGameplay
#define main resultAppEntry
#define SDL_PollEvent pollResult
#define SDL_GetPerformanceCounter testClock
#define spawnView enterExit
#define software captureResult
#define opengl captureGL
#define SDL_ShowWindow(w) ((void)0)
#include "../../src/main.cpp"
#undef SDL_ShowWindow
#undef opengl
#undef software
#undef spawnView
#undef SDL_GetPerformanceCounter
#undef SDL_PollEvent
#undef main
#undef Gameplay

namespace {
int renders, loads;
bool beforeTick, atExit, confirmed, finished, finalLevel, rd;
std::filesystem::path evidence;
std::string lang;
smutard::Texture expected;
Uint64 ticks;
}

static Uint64 testClock() {
    // Simulation stops exactly at the exit tick. Present its 55 ms flash
    // at two different rates while the level remains frozen.
    return ticks += SDL_GetPerformanceFrequency() / (hitFrames && exitHealth == 0 ? 50 : 20);
}

static View enterExit(const smutard::World &w) {
    auto v = spawnView(w);
    if (!atExit) {
        const auto it = std::find(w.objects->exits.begin(), w.objects->exits.end(), 1);
        if (it == w.objects->exits.end()) throw std::runtime_error("Missing exit");
        const int cell = int(it - w.objects->exits.begin());
        v.x = cell % w.width + .5f;
        v.y = cell / w.width + .5f;
        v.z = w.cells[cell].floor + w.eyeHeight / 4;
        atExit = true;
    }
    return v;
}

struct ResultCapture : Backend {
    std::unique_ptr<Backend> real;
    explicit ResultCapture(std::unique_ptr<Backend> backend) : real(std::move(backend)) {}
    int height() const override { return real->height(); }
    void draw(const Scene &s,const View &v,const std::string &file) override {
        std::string capture = file;
        if (loads == 1 && beforeTick && !renders && (!s.damageFlash || !hitFrames)) {
            const auto name = (rd ? std::string("rd") : "smuta") + "-" + lang +
                (finalLevel ? "-final" : "-stats") + (s.damageFlash ? "-hit" : "");
            if (s.damageFlash || exitHealth == 100)
                capture = (evidence / (name + ".bmp")).string();
        }
        real->draw(s,v,capture);
        // The first 50 ms frame precedes the 55 ms floor callback.
        if (loads == 1 && !beforeTick) {
            if (!s.sight || !s.overlay) throw std::runtime_error("Premature level result");
            beforeTick = true;
            return;
        }
        if (loads == 1 && s.damageFlash) {
            if (!s.sight || renders || exitHealth == 100 || ++hitFrames > 3)
                throw std::runtime_error("Invalid final hit frame");
            return;
        }
        if (loads == 1 && hitFrames != (exitHealth == 100 ? 0 : exitHealth == 0 ? 3 : 2))
            throw std::runtime_error("Exit at HP " + std::to_string(exitHealth) + " displayed " + std::to_string(hitFrames) + " hit frames");
        if (bool(s.sight) != (loads != 1 && !finalLevel)) throw std::runtime_error("Wrong sight state");
        if (!s.overlay) throw std::runtime_error("No overlay on exit");
        ++renders;
        if (loads == 1) {
            if (s.overlay->pixels != expected.pixels || renders > 3)
                throw std::runtime_error("Missing or unstable exit message");
        } else {
            if (!confirmed || s.overlay->pixels != expected.pixels)
                throw std::runtime_error("Wrong screen after confirmation " + std::to_string(rd) + "/" + lang + "/" + std::to_string(finalLevel) + "/" + std::to_string(exitHealth));
            finished = true;
        }
    }
};

static std::unique_ptr<Backend> captureResult(SDL_Window *w,int width,int height) {
    ++loads;
    return std::make_unique<ResultCapture>(software(w,width,height));
}

static std::unique_ptr<Backend> captureGL(SDL_Window *w,const Scene &scene,bool es) {
    ++loads;
    return std::make_unique<ResultCapture>(opengl(w,scene,es));
}

static smutard::Texture nextScreen;
static int pollResult(SDL_Event *e) {
    *e = {};
    if (finished) { e->type = SDL_QUIT; return 1; }
    if (renders == 3 && !confirmed) {
        expected = nextScreen;
        confirmed = true;
        if (rd) {
            e->type = SDL_CONTROLLERBUTTONDOWN;
            e->cbutton.button = SDL_CONTROLLER_BUTTON_A;
        } else {
            e->type = SDL_KEYDOWN;
            e->key.keysym.sym = SDLK_RETURN;
        }
        return 1;
    }
    return 0;
}

int main(int argc,char **argv) {
    if (argc != 3 && argc != 4) return 2;
    const std::string option = argc == 4 ? argv[3] : "";
    const bool gpu = option == "opengl" || option == "gles2";
    const bool disk = argc == 4 && !gpu;
    if (!gpu) SDL_setenv("SDL_VIDEODRIVER","dummy",1);
    SDL_setenv("SDL_AUDIODRIVER","dummy",1);
    evidence = "research/evidence/windows-runtime/results";
    if (gpu) evidence /= option;
    std::filesystem::create_directories(evidence);
    try {
        for (bool raisingDead : {false,true}) for (bool final : {false,true})
            for (const char *language : {"ru","en"}) for (int hp : {100,37,0}) {
                exitHealth = hp;
                hitFrames = 0;
                hitPending = hp < 100;
                rd = raisingDead; finalLevel = final; lang = language;
                renders = loads = 0; confirmed = finished = atExit = beforeTick = false;
                Options o;
                o.game = rd ? "rd" : "smuta";
                o.language = lang;
                const auto data = std::filesystem::absolute(argv[rd ? 2 : 1]);
                o.data = disk ? std::filesystem::absolute(argv[3]) : data.parent_path();
                o.frames = disk ? 0 : 10;
                o.direct = true;
                o.level = final ? (rd ? 11 : 10) : 1;
                o.choseRenderer = true;
                o.renderer = gpu ? option : "software";
                const auto world = smutard::World::load(data,rd,o.level);
                world.frontend->setLanguage(lang);
                if (!final && world.objects->totalEnemies != (rd ? 69 : 32))
                    throw std::runtime_error("Incorrect first-level enemy total");
                const auto prefs = smutard::Preferences::load(o.data/"user-data"/o.game/"settings.ini");
                const auto size = smutard::resolutions.at(prefs.resolution);
                nextScreen = world.frontend->hud(rd ? 100 : hp,0,rd ? 640 : size.w,rd ? 480 : size.h,
                                                 !rd && hp == 0 ? "Press Use to continue" : "");
                expected = world.frontend->hud(hp,0,rd ? 640 : 320,rd ? 480 : 200);
                world.frontend->drawResult(expected,final,0,0,world.objects->totalEnemies);
                if (final) {
                    const bool ru = lang == "ru";
                    const auto checkpoint = readCheckpoint(o.data/"user-data"/o.game/"checkpoint.txt",rd ? 11 : 10);
                    auto rows = smutard::menuRows(smutard::Page::Menu,ru,{}, {},disk || checkpoint.has_value(),
                                                  false,0,true,true);
                    nextScreen = world.frontend->options(smutard::menuTitle(smutard::Page::Menu,ru),rows,0);
                }
                if (run(o) || !finished || loads != 2) throw std::runtime_error("Transition failed");
                if (disk) {
                    auto saved = readCheckpoint(o.data/"user-data"/o.game/"checkpoint.txt",rd ? 11 : 10);
                    if (!saved || saved->level != (final ? o.level : 2) || saved->health != (final || rd ? 100 : hp) || saved->lives != 5)
                        throw std::runtime_error("Wrong checkpoint after confirmation");
                }
            }
    } catch (const std::exception &err) { std::cerr << err.what() << '\n'; return 1; }
    std::cout << "24 SDL exit and confirmation paths verified\n";
}
