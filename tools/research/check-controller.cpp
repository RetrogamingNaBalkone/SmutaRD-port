// Read the first controller selected by Input. No virtual devices are created.
#include "input.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>

static int inspect(SDL_Window *window) {
    smutard::Input input(window, false);
    int index=0;
    while (index<SDL_NumJoysticks() && !SDL_IsGameController(index)) ++index;
    if (index>=SDL_NumJoysticks()) {
        std::cerr<<"No SDL GameController available\n";
        return 2;
    }
    const auto id=SDL_JoystickGetDeviceInstanceID(index);
    auto *pad=SDL_GameControllerFromInstanceID(id);
    if (!pad) {
        std::cerr<<"Input did not open controller "<<index<<"\n";
        return 1;
    }
    std::cout<<SDL_GameControllerName(pad)<<" index="<<index;
#if SDL_VERSION_ATLEAST(2,0,14)
    std::cout<<" SDL virtual="<<int(SDL_JoystickIsVirtual(index));
#endif
    std::cout<<" dead zone="<<input.bindings.deadZone<<"\n";
    for (auto axis:{SDL_CONTROLLER_AXIS_LEFTX,SDL_CONTROLLER_AXIS_LEFTY,
                    SDL_CONTROLLER_AXIS_RIGHTX,SDL_CONTROLLER_AXIS_RIGHTY,input.bindings.padFire})
        if (SDL_GameControllerGetBindForAxis(pad,axis).bindType==SDL_CONTROLLER_BINDTYPE_NONE) {
            std::cerr<<"Missing axis "<<SDL_GameControllerGetStringForAxis(axis)<<"\n";
            return 1;
        }
    for (auto button:{input.bindings.padUse,input.bindings.padRun,SDL_CONTROLLER_BUTTON_START,
                      SDL_CONTROLLER_BUTTON_LEFTSHOULDER,SDL_CONTROLLER_BUTTON_RIGHTSHOULDER})
        if (SDL_GameControllerGetBindForButton(pad,button).bindType==SDL_CONTROLLER_BINDTYPE_NONE) {
            std::cerr<<"Missing button "<<SDL_GameControllerGetStringForButton(button)<<"\n";
            return 1;
        }
    // Hidden test windows never receive OS keyboard focus.
    SDL_Event event{};
    event.type=SDL_WINDOWEVENT;
    event.window.windowID=SDL_GetWindowID(window);
    event.window.event=SDL_WINDOWEVENT_FOCUS_GAINED;
    input.handle(event);
    int active=0, peak=0;
    for (int i=0;i<240;++i) {
        while (SDL_PollEvent(&event)) {
            if (event.type==SDL_CONTROLLERDEVICEREMOVED && event.cdevice.which==id) return 2;
            if (event.type==SDL_CONTROLLERAXISMOTION || event.type==SDL_CONTROLLERBUTTONDOWN ||
                event.type==SDL_CONTROLLERBUTTONUP) input.handle(event);
        }
        if (!SDL_GameControllerGetAttached(pad)) return 2;
        for (int axis=0;axis<SDL_CONTROLLER_AXIS_MAX;++axis)
            peak=std::max(peak,std::abs(int(SDL_GameControllerGetAxis(pad,SDL_GameControllerAxis(axis)))));
        const auto cmd=input.sample(.008f,480);
        if (cmd.forward || cmd.right || cmd.yawDelta || cmd.horizon || cmd.fire || cmd.use || cmd.run) ++active;
        SDL_Delay(8);
    }
    std::cout<<"240 samples, largest raw axis="<<peak<<", non-neutral commands="<<active<<"\n";
    return active?1:0;
}

int main() {
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
    if (SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER)) {
        std::cerr<<SDL_GetError()<<"\n";
        return 2;
    }
    auto *window=SDL_CreateWindow("Controller check",0,0,320,240,SDL_WINDOW_HIDDEN);
    const int result=window?inspect(window):2;
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    return result;
}
