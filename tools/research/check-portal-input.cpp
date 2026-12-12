#include "../../src/input.hpp"
#include <cassert>
#include <iostream>

int main() {
    SDL_SetMainReady();
    // Isolate this process from physical controllers before the virtual pad is attached.
    for (const char *name : {"SDL_XINPUT_ENABLED","SDL_JOYSTICK_HIDAPI","SDL_JOYSTICK_RAWINPUT",
                             "SDL_JOYSTICK_WGI","SDL_DIRECTINPUT_ENABLED"})
        SDL_SetHint(name, "0");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) == 0);
    auto *window = SDL_CreateWindow("Input test", 0, 0, 320, 240, SDL_WINDOW_HIDDEN);
    assert(window);
    {
        smutard::Input input(window);
        SDL_Event event{};
        event.type = SDL_WINDOWEVENT;
        event.window.windowID = SDL_GetWindowID(window);
        event.window.event = SDL_WINDOWEVENT_FOCUS_GAINED;
        input.handle(event);
        auto key = [&](Uint32 type, bool down = false) {
            SDL_Event e{};
            e.type = type;
            e.key.windowID = SDL_GetWindowID(window);
            e.key.keysym.scancode = down ? input.bindings.lookDown : input.bindings.lookUp;
            input.handle(e);
        };
        // A full step after saturation changes 66 half-degrees to 61,
        // even at heights where recomputing from the horizon would give 62.
        key(SDL_KEYDOWN);
        const auto top = input.sample(1.f,768);
        assert(top.horizon == 256 && top.aimHalfDegrees == 66);
        key(SDL_KEYUP);
        key(SDL_KEYDOWN,true);
        const auto back = input.sample(19.f/(768*.65f),768);
        assert(back.horizon == 237 && back.aimHalfDegrees == 61);
        key(SDL_KEYUP,true);
        const auto resized = input.sample(0,480);
        assert(resized.horizon == 148 && resized.aimHalfDegrees == 61);
        for (int h : {240,480,600,720,768,960,768,720,600,480,240}) {
            const int projected=input.resizeLook(h);
            const auto held=input.sample(.055f,h,false);
            assert(projected==(237*h+384)/768 && held.horizon==projected);
            assert(held.aimHalfDegrees==61 && held.yawDelta==0);
        }
        input.centerView();
        assert(input.sample(0,240).aimHalfDegrees == 0);
        key(SDL_KEYDOWN);
        const int initial = input.sample(.1f, 240).horizon;
        assert(initial > 0);
        const bool relative = SDL_GetRelativeMouseMode();
        SDL_Event mouse{};
        mouse.type = SDL_MOUSEMOTION;
        mouse.motion.windowID = SDL_GetWindowID(window);
        mouse.motion.xrel = 17;
        mouse.motion.yrel = 240;
        input.handle(mouse);
        const auto locked = input.sample(.15f, 240, false);
        assert(locked.horizon == initial && locked.yawDelta == 0);
        key(SDL_KEYUP);
        const auto released = input.sample(.1f, 240);
        assert(released.horizon == initial && released.yawDelta == 0);
        if (relative) {
            input.handle(mouse);
            const auto look = input.sample(0,240);
            assert(look.horizon < initial && look.yawDelta > 0);
        }
        auto walkKey = [&](Uint32 type) {
            SDL_Event e{};
            e.type = type;
            e.key.windowID = SDL_GetWindowID(window);
            e.key.keysym.scancode = input.bindings.forward;
            input.handle(e);
        };
        walkKey(SDL_KEYDOWN);
        assert(input.sample(.055f,240).keyboardMovement);
        walkKey(SDL_KEYUP);
        const auto coast = input.sample(.055f,240);
        assert(!coast.forward && coast.keyboardMovement);
        event.window.event = SDL_WINDOWEVENT_FOCUS_LOST;
        input.handle(event);
        event.window.event = SDL_WINDOWEVENT_FOCUS_GAINED;
        input.handle(event);
        assert(!input.sample(.055f,240).keyboardMovement);
        walkKey(SDL_KEYDOWN);
        assert(input.sample(.055f,240).keyboardMovement);
        input.clearHeld();
        assert(!input.sample(.055f,240).keyboardMovement);
        int device = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,6,16,0);
        assert(device >= 0);
        auto *pad = SDL_JoystickOpen(device);
        assert(pad);
        while (SDL_PollEvent(&event)) input.handle(event);
        walkKey(SDL_KEYDOWN);
        assert(input.sample(.055f,240).keyboardMovement);
        walkKey(SDL_KEYUP);
        assert(SDL_JoystickSetVirtualAxis(pad, SDL_CONTROLLER_AXIS_LEFTY, -32768) == 0);
        SDL_GameControllerUpdate();
        const auto analog = input.sample(.055f,240);
        assert(analog.forward > .99f && !analog.keyboardMovement);
        assert(SDL_JoystickSetVirtualAxis(pad, SDL_CONTROLLER_AXIS_LEFTY, 0) == 0);
        SDL_GameControllerUpdate();
        const auto centered = input.sample(.055f,240);
        assert(!centered.forward && !centered.keyboardMovement);
        assert(SDL_JoystickSetVirtualAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY, -32768) == 0);
        assert(SDL_JoystickSetVirtualAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX, 32767) == 0);
        SDL_GameControllerUpdate();
        input.centerView();
        const auto held = input.sample(.15f, 240, false);
        assert(held.horizon == 0 && held.yawDelta == 0);
        const auto active = input.sample(.15f, 240);
        assert(active.horizon > 0 && active.yawDelta > 0 && active.aimHalfDegrees.value() > 0);
        SDL_JoystickClose(pad);
        SDL_JoystickDetachVirtual(device);
        std::cout << "Portal keyboard and virtual stick passed, relative mouse "
                  << (relative ? "passed" : "unavailable") << std::endl;
    }
    SDL_DestroyWindow(window);
    SDL_Quit();
}
