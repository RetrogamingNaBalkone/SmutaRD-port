// Included by check-menu.cpp on Windows. The window stays hidden. Queue SDL
// focus and mouse events against each replacement window, never the desktop.
namespace videoStress {
using Page = smutard::Page;
int cycles, half, step, walkFrames;
std::vector<unsigned char> image, before;
bool sent;
Uint32 oldWindow;
View saved;
std::vector<int> hitPoints;
std::array<int,10> ammo;
std::array<int,7> state;
std::ofstream report;
std::string api;
std::filesystem::path settings;

void sampleResources() {
    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb = sizeof(memory);
    DWORD handles = 0;
    HANDLE process = GetCurrentProcess();
    if (!GetProcessMemoryInfo(process,reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&memory),sizeof(memory)) ||
        !GetProcessHandleCount(process,&handles))
        throw std::runtime_error("Cannot sample process memory");
    report << half/2+1 << ',' << (half%2 ? api : "software") << ',' << memory.PrivateUsage << ','
           << memory.WorkingSetSize << ',' << handles << ',' << GetGuiResources(process,GR_GDIOBJECTS)
           << ',' << GetGuiResources(process,GR_USEROBJECTS) << '\n' << std::flush;
}

int poll(SDL_Event *event, Page page, int choice, const smutard::Preferences &prefs,
         SDL_Window *window, Backend &backend, const Scene &scene, const View &view,
         const smutard::World &world, const smutard::Gameplay &game) {
    if (sent) { sent=false; return 0; }
    // Drain actual SDL window events as well. Focus is supplied below since
    // hidden test windows never receive normal desktop input.
    SDL_Event ignored;
    while (SDL_PollEvent(&ignored)) {}
    *event={};
    const auto id=SDL_GetWindowID(window);
    auto require=[&](bool ok,const char *reason) {
        if (!ok) throw std::runtime_error("video half "+std::to_string(half)+" step "+
                                        std::to_string(step)+" "+reason);
    };
    auto key=[&](SDL_Keycode code) {
        event->type=SDL_KEYDOWN;
        event->key.windowID=id;
        event->key.keysym.sym=code;
        event->key.keysym.scancode=SDL_GetScancodeFromKey(code);
        sent=true;
        ++step;
        return 1;
    };
    const bool sw=half%2==0;
    const auto expected=sw ? "software" : api;
    const std::array<int,7> current{game.health,game.lives,game.keys,game.weapon,game.kills,
                                   game.hudFrame,int(world.floors.surfaceFrame)};
    if (step==0) {
        require(page==Page::Play,"not in gameplay");
        if (half==2*cycles) { event->type=SDL_QUIT; return 1; }
        saved=view;
        hitPoints=game.enemyHealth;
        state=current;
        ammo=game.ammo;
        oldWindow=id;
        return key(SDLK_ESCAPE);
    }
    if (step<=13) {
        require(saved.x==view.x && saved.y==view.y && saved.z==view.z &&
                saved.yaw==view.yaw && saved.pitchHalfDegrees==view.pitchHalfDegrees,
                "camera moved during pause");
        require(hitPoints==game.enemyHealth && current==state && ammo==game.ammo,
                "level advanced during pause");
    }
    if (step==6 || step==8) {
        const int index=step==6 ? (sw?2:1) : (sw?1:2);
        if (step==6) require(id!=oldWindow && !SDL_GetWindowFromID(oldWindow),"renderer window lifetime");
        else require(id==oldWindow,"resolution replaced focused window");
        oldWindow=id;
        const auto disk=smutard::Preferences::load(settings);
        require(prefs.renderer==expected && disk.renderer==(sw?"software":"opengl"),"renderer");
        require(prefs.resolution==index && disk.resolution==index &&
                backend.height()==smutard::resolutions[index].h,"resolution");
        require(bool(SDL_GL_GetCurrentContext())==!sw,"GL context lifetime");
        if (!sw) {
            int mask=0;
            require(!SDL_GL_GetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,&mask) &&
                    bool(mask&SDL_GL_CONTEXT_PROFILE_ES)==(api=="gles2"),"GL profile");
        }
    }
    switch (step) {
    case 1: require(page==Page::Pause && !choice,"pause"); return key(SDLK_DOWN);
    case 2: return key(SDLK_DOWN);
    case 3: return key(SDLK_RETURN);
    case 4: require(page==Page::Settings && !choice,"settings"); return key(SDLK_RETURN);
    case 5: require(page==Page::Graphics && !choice,"graphics"); return key(SDLK_RIGHT);
    case 6: return key(SDLK_DOWN);
    case 7: require(page==Page::Graphics && choice==1,"size"); return key(sw?SDLK_LEFT:SDLK_RIGHT);
    case 8: return key(SDLK_DOWN);
    case 9:
        require(page==Page::Graphics && choice==2,"language row");
        return key(sw?SDLK_RETURN:SDLK_LEFT);
    case 10: {
        const bool russian=world.frontend->raisingDead==sw;
        const auto language=russian?"ru":"en";
        require(id==oldWindow && world.frontend->translated==sw && prefs.language==language &&
                smutard::Preferences::load(settings).language==language,"language switch");
        const auto rows=smutard::menuRows(page,russian,prefs,{},false,false,choice,true,true);
        auto expectedMenu=world.frontend->options(smutard::menuTitle(page,russian),rows,choice);
        require(scene.overlay && scene.overlay->pixels==expectedMenu.pixels,"stale graphics menu");
        return key(SDLK_ESCAPE);
    }
    case 11: return key(SDLK_ESCAPE);
    case 12:
        require(page==Page::Pause && choice==2,"return to pause");
        event->type=SDL_WINDOWEVENT;
        event->window.windowID=id;
        event->window.event=SDL_WINDOWEVENT_FOCUS_GAINED;
        ++step;
        sent=true;
        return 1;
    case 13: return key(SDLK_ESCAPE);
    case 14:
        require(page==Page::Play && SDL_GetRelativeMouseMode(),"mouse capture");
        event->type=SDL_MOUSEMOTION;
        event->motion.windowID=id;
        event->motion.xrel=sw?-40:40;
        ++step;
        sent=true;
        return 1;
    case 15:
        require(page==Page::Play && std::abs(saved.yaw-view.yaw)>.01,"mouse ignored after resume");
        if (half >= 2*cycles-2) {
            // Exercise held input in the last software and GL passes. Read
            // actual rendered frames before and after the same-camera walk.
            backend.captureRGB=&image;
            ++step;
            return 0;
        }
        break;
    case 16:
        require(!image.empty(),"missing frame before walk");
        before=image;
        backend.captureRGB=nullptr;
        saved=view;
        return key(SDLK_w);
    case 17:
        if (++walkFrames<18) return 0;
        walkFrames=0;
        backend.captureRGB=&image;
        key(SDLK_w);
        event->type=SDL_KEYUP;
        return 1;
    case 18: {
        backend.captureRGB=nullptr;
        require(std::hypot(view.x-saved.x,view.y-saved.y)>.05f,"W ignored after resume");
        require(image.size()==before.size() && view.yaw==saved.yaw,"unexpected viewport or turn");
        std::size_t changed=0;
        for(std::size_t i=image.size()/2;i<image.size()*4/5;++i)
            changed+=image[i]!=before[i];
        require(changed>image.size()/100,"stale world after walk");
        std::cout << expected << " walk changed " << changed << " RGB bytes\n";
        break;
    }
    default: throw std::runtime_error("Unexpected switch step");
    }
    sampleResources();
    ++half;
    step=0;
    return poll(event,page,choice,prefs,window,backend,scene,view,world,game);
}
} // namespace videoStress
