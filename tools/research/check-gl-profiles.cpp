// Run with two installed directories, e.g. build/windows/smuta build/windows/rd.
#include "../../src/scene.hpp"
#include <iostream>
#include <stdexcept>

static std::string attempts, reject;
static std::unique_ptr<Backend> probeGL(SDL_Window *w, const Scene &scene, bool es) {
    char profile = es ? 'E' : 'D';
    attempts += profile;
    if (reject.find(profile) != std::string::npos)
        throw std::runtime_error("injected profile failure");
    auto backend = opengl(w, scene, es);
    int mask = 0;
    if (SDL_GL_GetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, &mask) ||
        bool(mask & SDL_GL_CONTEXT_PROFILE_ES) != es)
        throw std::runtime_error("wrong active profile");
    return backend;
}

static int pollMenu(SDL_Event *event) {
    constexpr auto enter = SDL_SCANCODE_RETURN, down = SDL_SCANCODE_DOWN;
    constexpr SDL_Scancode keys[]{enter, down, down, down, enter,
                                  enter, SDL_SCANCODE_RIGHT, down, SDL_SCANCODE_LEFT, SDL_SCANCODE_UP,
                                  SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT, SDL_SCANCODE_ESCAPE,
                                  SDL_SCANCODE_ESCAPE, SDL_SCANCODE_ESCAPE};
    static unsigned step = 0;
    if (step++ % 2)
        return 0;
    *event = {};
    if (step / 2 >= std::size(keys)) {
        event->type = SDL_QUIT;
        return 1;
    }
    event->type = SDL_KEYDOWN;
    event->key.keysym.scancode = keys[step / 2];
    event->key.keysym.sym = SDL_GetKeyFromScancode(event->key.keysym.scancode);
    return 1;
}

#define SDL_ShowWindow(w) ((void)0)
#define main appMain
#define opengl probeGL
#define SDL_PollEvent pollMenu
#include "../../src/main.cpp"
#undef SDL_PollEvent
#undef opengl
#undef main
#undef SDL_ShowWindow

int main(int argc, char **argv) try {
    if (argc != 3)
        throw std::runtime_error("expected smuta and rd directories");
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
    Options o;
    o.data = fs::absolute("build/windows/profile-runs") / std::to_string(SDL_GetPerformanceCounter());
    fs::create_directories(o.data.parent_path());
    if (!fs::create_directory(o.data)) throw std::runtime_error("Profile directory already exists");
    struct Cleanup {
        fs::path path;
        ~Cleanup() {
            std::error_code ec;
            for (const char *name : {"smuta","rd"})
                if (fs::is_symlink(path/name,ec)) fs::remove(path/name,ec);
            fs::remove_all(path/"user-data",ec);
            fs::remove(path,ec);
        }
    } cleanup{o.data};
    fs::create_directories(o.data / "user-data/smuta");
    for (int i = 1; i <= 2; ++i)
        fs::create_directory_symlink(fs::absolute(argv[i]), o.data / (i == 1 ? "smuta" : "rd"));
    auto settings = o.data / "user-data/settings.ini";
    reject = "D";
    run(o);
    if (attempts != "DEE" || smutard::Preferences::load(settings).renderer != "opengl")
        throw std::runtime_error("menu sequence " + attempts);
    o.game = "smuta";
    o.frames = 1;
    attempts.clear();
    reject = "DE";
    run(o);
    if (attempts != "DE")
        throw std::runtime_error("saved GL fallback " + attempts);
    for (auto api : {"opengl", "gles2"}) {
        o.choseRenderer = true;
        o.renderer = api;
        attempts.clear();
        try {
            run(o);
            throw std::runtime_error("forced profile silently substituted");
        } catch (const std::runtime_error &e) {
            if (std::string(e.what()) != "injected profile failure" ||
                attempts != (o.renderer == "opengl" ? "D" : "E"))
                throw;
        }
    }
    std::cout << "GL profile menu, resolution, recovery and forced profiles passed\n";
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
