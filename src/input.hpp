#pragma once

#include <SDL.h>
#include <array>
#include <filesystem>
#include <optional>
#include <memory>
#include <vector>

namespace smutard {

struct InputFrame {
    float forward = 0.0f;
    float right = 0.0f;
    float yawDelta = 0.0f; // Radians, positive clockwise.
    int horizon = 0;       // Vertical displacement below the middle row, in pixels.
    bool fire = false;
    bool use = false;
    bool run = false;
    // Position-only callers can instead supply a displacement from center.
    std::optional<int> aimHalfDegrees;
    // Focused keyboard input, including a released key with a neutral stick.
    bool keyboardMovement = false;
    // Continuous part of yawDelta (radians per second). Mouse motion is instantaneous.
    float yawRate = 0.0f;
};

struct InputBindings {
    SDL_Scancode forward = SDL_SCANCODE_W;
    SDL_Scancode back = SDL_SCANCODE_S;
    SDL_Scancode left = SDL_SCANCODE_A;
    SDL_Scancode right = SDL_SCANCODE_D;
    SDL_Scancode lookLeft = SDL_SCANCODE_LEFT;
    SDL_Scancode lookRight = SDL_SCANCODE_RIGHT;
    SDL_Scancode lookUp = SDL_SCANCODE_PAGEUP;
    SDL_Scancode lookDown = SDL_SCANCODE_PAGEDOWN;
    SDL_Scancode center = SDL_SCANCODE_HOME;
    SDL_Scancode automap = SDL_SCANCODE_TAB;
    SDL_Scancode toggleMouse = SDL_SCANCODE_M;
    SDL_Scancode fire = SDL_SCANCODE_LCTRL;
    SDL_Scancode use = SDL_SCANCODE_E;
    SDL_Scancode run = SDL_SCANCODE_LSHIFT;
    std::array<SDL_Scancode, 9> weapons{SDL_SCANCODE_1, SDL_SCANCODE_2, SDL_SCANCODE_3,
                                        SDL_SCANCODE_4, SDL_SCANCODE_5, SDL_SCANCODE_6,
                                        SDL_SCANCODE_7, SDL_SCANCODE_8, SDL_SCANCODE_9};
    SDL_GameControllerButton padMap = SDL_CONTROLLER_BUTTON_BACK;
    SDL_GameControllerButton padUse = SDL_CONTROLLER_BUTTON_A;
    SDL_GameControllerButton padRun = SDL_CONTROLLER_BUTTON_LEFTSTICK;
    SDL_GameControllerAxis padFire = SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
    float mouseSensitivity = 1.0f;
    float stickSensitivity = 1.0f;
    float deadZone = 0.18f;
};

class Input {
  public:
    // The window and the SDL game-controller subsystem must outlive this object.
    explicit Input(SDL_Window *window, bool mouseLook = true);
    ~Input();
    Input(const Input &) = delete;
    Input &operator=(const Input &) = delete;
    void handle(const SDL_Event &event);
    void observeController(const SDL_Event &event);
    void trackMovement(const SDL_KeyboardEvent &event);
    void beginAttempt();
    void finishAttempt();
    void resumeFromPause();
    InputFrame sample(float elapsedSeconds, int renderHeight, bool allowLook = true);
    void setMouseLook(bool enabled);
    void readBindings(const std::filesystem::path &file);
    bool mouseLook() const { return mouseLook_; }
    void centerView();
    int resizeLook(int renderHeight);
    void restoreLook(int horizon, int halfDegrees) {
        horizon_ = horizon;
        aimHalfDegrees_ = halfDegrees;
    }
    void attachWindow(SDL_Window *window);
    void clearHeld() { clearTransient(); }
    InputBindings bindings;

  private:
    void captureMouse();
    void openController(int index);
    void selectController(SDL_GameController *pad);
    void clearTransient();
    void suppressHeldPadActions();
    bool key(SDL_Scancode code) const;

    SDL_Window *window_;
    Uint32 windowId_;
    using Controller = std::unique_ptr<SDL_GameController, decltype(&SDL_GameControllerClose)>;
    std::vector<Controller> controllers_;
    SDL_GameController *pad_ = nullptr;
    SDL_JoystickID padId_ = -1;
    std::array<bool, SDL_NUM_SCANCODES> keys_{};
    bool focused_;
    bool mouseLook_;
    bool keyboardMovement_ = false;
    bool mouseFire_ = false;
    bool firePressed_ = false;
    bool triggerPressed_ = false;
    bool padUsePressed_ = false;
    bool usePressed_ = false;
    bool suppressPadUse_ = false;
    bool suppressTrigger_ = false;
    double mouseX_ = 0.0;
    double mouseY_ = 0.0;
    double horizon_ = 0.0, aimHalfDegrees_ = 0.0;
    int previousHeight_ = 0;
};

} // namespace smutard
