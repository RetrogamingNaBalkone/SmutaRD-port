#include "input.hpp"
#include "preferences.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <string>

namespace smutard {
namespace {
constexpr int triggerThreshold = 8192;

struct Stick {
    float x, y;
};

Stick stick(SDL_GameController *pad, SDL_GameControllerAxis xAxis, SDL_GameControllerAxis yAxis,
            float deadZone) {
    if (!pad)
        return {};
    const float x = SDL_GameControllerGetAxis(pad, xAxis) / 32768.0f;
    const float y = SDL_GameControllerGetAxis(pad, yAxis) / 32768.0f;
    const float magnitude = std::hypot(x, y);
    const float dead = std::clamp(deadZone, 0.0f, 0.999999f);
    if (magnitude <= dead)
        return {};
    const float scale = (std::min(magnitude, 1.0f) - dead) / ((1.0f - dead) * magnitude);
    return {x * scale, y * scale};
}
} // namespace

Input::Input(SDL_Window *window, bool mouseLook)
    : window_(window), windowId_(SDL_GetWindowID(window)),
      focused_((SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0), mouseLook_(mouseLook) {
    for (int i = 0; i < SDL_NumJoysticks(); ++i) openController(i);
    captureMouse();
}

Input::~Input() {
    if (SDL_GetMouseFocus() == window_)
        SDL_SetRelativeMouseMode(SDL_FALSE);
}

static SDL_JoystickID controllerId(SDL_GameController *pad) {
    return SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad));
}

void Input::openController(int index) {
    if (!SDL_IsGameController(index)) return;
    const auto id = SDL_JoystickGetDeviceInstanceID(index);
    for (const auto &device : controllers_)
        if (controllerId(device.get()) == id) return;
    Controller device(SDL_GameControllerOpen(index), SDL_GameControllerClose);
    if (!device) return;
    controllers_.push_back(std::move(device));
    if (!pad_) selectController(controllers_.back().get());
}

void Input::selectController(SDL_GameController *pad) {
    pad_ = pad;
    padId_ = pad ? controllerId(pad) : -1;
    triggerPressed_ = padUsePressed_ = suppressPadUse_ = suppressTrigger_ = false;
}

void Input::observeController(const SDL_Event &event) {
    if (!focused_ || controllers_.size() < 2) return;
    SDL_JoystickID id;
    if (event.type == SDL_CONTROLLERBUTTONDOWN) {
        id = event.cbutton.which;
    } else if (event.type == SDL_CONTROLLERAXISMOTION) {
        id = event.caxis.which;
        if (event.caxis.axis == bindings.padFire) {
            if (event.caxis.value <= triggerThreshold) return;
        } else if (event.caxis.axis > SDL_CONTROLLER_AXIS_RIGHTY) return;
    } else return;
    if (id == padId_) return;
    for (const auto &device : controllers_) {
        if (controllerId(device.get()) != id) continue;
        if (event.type == SDL_CONTROLLERAXISMOTION && event.caxis.axis <= SDL_CONTROLLER_AXIS_RIGHTY) {
            // Use the same radial threshold as sample(), including diagonal motion.
            const auto other = SDL_GameControllerAxis(event.caxis.axis ^ 1);
            if (std::hypot(float(event.caxis.value), float(SDL_GameControllerGetAxis(device.get(), other))) <=
                bindings.deadZone * 32768.f) return;
        }
        selectController(device.get());
        break;
    }
}

void Input::captureMouse() {
    carryX_ = carryY_ = driftX_ = 0;
    SDL_SetRelativeMouseMode(focused_ && mouseLook_ ? SDL_TRUE : SDL_FALSE);
    mouseX_ = mouseY_ = 0.0;
}

void Input::readBindings(const std::filesystem::path &file) {
    if (!std::filesystem::exists(file))
        return;
    std::ifstream input(file);
    if (!input)
        throw std::runtime_error("Cannot read controls: " + file.u8string());

    auto trim = [](const std::string &value) {
        const auto start = value.find_first_not_of(" \t\r");
        if (start == std::string::npos)
            return std::string();
        return value.substr(start, value.find_last_not_of(" \t\r") - start + 1);
    };

    auto options = bindings;
    std::string line;
    unsigned lineNumber = 0;
    while (std::getline(input, line)) {
        ++lineNumber;
        auto comment = line.find_first_of("#;");
        // Earlier menu builds wrote literal SDL names such as "left=;".
        // Preserve the key when it is the entire value before a comment.
        const auto equal = line.find('=');
        if (equal < comment && comment != std::string::npos &&
            line.find_first_not_of(" \t",equal+1) == comment) {
            const auto next = line.find_first_not_of(" \t\r",comment+1);
            if (next == std::string::npos || line[next] == '#' || line[next] == ';')
                comment = next;
        }
        if (comment != std::string::npos)
            line.erase(comment);
        line = trim(line);
        if (line.empty())
            continue;
        auto invalid = [&] {
            return std::runtime_error("Invalid control in " + file.u8string() + " at line " +
                                      std::to_string(lineNumber) + ": " + line);
        };
        const auto split = line.find('=');
        if (split == std::string::npos)
            throw invalid();
        const auto name = trim(line.substr(0, split));
        const auto value = trim(line.substr(split + 1));
        const auto key = std::find_if(actions.begin(), actions.end(),
                                      [&](const auto &action) { return name == action.name; });
        if (key != actions.end()) {
            auto code = SDL_GetScancodeFromName(value.c_str());
            if (value.rfind("scancode:",0) == 0) {
                int number = 0;
                const auto end = value.data()+value.size();
                const auto result = std::from_chars(value.data()+9,end,number);
                if (result.ec != std::errc{} || result.ptr != end || number <= 0 || number >= SDL_NUM_SCANCODES)
                    throw invalid();
                code = static_cast<SDL_Scancode>(number);
            }
            if (code == SDL_SCANCODE_UNKNOWN)
                throw invalid();
            key->key(options) = code;
        } else if (name == "pad_use" || name == "pad_run" || name == "pad_map") {
            auto button = SDL_GameControllerGetButtonFromString(value.c_str());
            if (button == SDL_CONTROLLER_BUTTON_INVALID)
                throw invalid();
            (name == "pad_use" ? options.padUse : name == "pad_map" ? options.padMap : options.padRun) = button;
        } else if (name == "pad_fire") {
            auto axis = SDL_GameControllerGetAxisFromString(value.c_str());
            if (axis != SDL_CONTROLLER_AXIS_TRIGGERLEFT && axis != SDL_CONTROLLER_AXIS_TRIGGERRIGHT)
                throw invalid();
            options.padFire = axis;
        } else if (name == "mouse_sensitivity" || name == "stick_sensitivity" || name == "dead_zone") {
            size_t length = 0;
            float number;
            try {
                number = std::stof(value, &length);
            } catch (const std::exception &) {
                throw invalid();
            }
            if (length != value.size() || !std::isfinite(number) || number < 0 ||
                (name == "dead_zone" && number >= 1.0f))
                throw invalid();
            if (name == "dead_zone")
                options.deadZone = number;
            if (name == "stick_sensitivity")
                options.stickSensitivity = number;
            if (name == "mouse_sensitivity")
                options.mouseSensitivity = number;
        } else {
            throw invalid();
        }
    }
    if (input.bad())
        throw std::runtime_error("Error reading controls: " + file.u8string());
    bindings = options;
}

void Input::setMouseLook(bool enabled) {
    mouseLook_ = enabled;
    captureMouse();
}

void Input::centerView() { restoreLook(0, 0); }

void Input::clearTransient() {
    carryX_ = carryY_ = driftX_ = 0;
    keys_.fill(false);
    keyboardMovement_ = false;
    firePressed_ = triggerPressed_ = padUsePressed_ = usePressed_ = mouseFire_ = false;
    mouseX_ = mouseY_ = 0.0;
}

bool Input::key(SDL_Scancode code) const {
    return code > SDL_SCANCODE_UNKNOWN && code < SDL_NUM_SCANCODES && keys_[code];
}

// The attempt screen accepts movement holds, but cannot trigger actions.
// Keep releases too, including a press and release between two draws.
void Input::trackMovement(const SDL_KeyboardEvent &event) {
    if (!focused_ || event.windowID != windowId_) return;
    const auto code = event.keysym.scancode;
    if (code <= SDL_SCANCODE_UNKNOWN || code >= SDL_NUM_SCANCODES) return;
    if (code == bindings.forward || code == bindings.back || code == bindings.left ||
        code == bindings.right || code == bindings.run)
        keys_[code] = event.type == SDL_KEYDOWN;
}

void Input::beginAttempt() {
    // SDL won't send another non-repeat keydown for movement held across death.
    const auto held = keys_;
    clearTransient();
    for (auto code : {bindings.forward, bindings.back, bindings.left, bindings.right, bindings.run})
        if (code > SDL_SCANCODE_UNKNOWN && code < SDL_NUM_SCANCODES)
            keys_[code] = held[code];
}

void Input::finishAttempt() {
    usePressed_ = false;
    suppressHeldPadActions();
}

void Input::resumeFromPause() {
    clearTransient();
    suppressHeldPadActions();
}

void Input::suppressHeldPadActions() {
    // A also confirms the message. Polling its held state must not turn
    // confirmation into a new use press when gameplay resumes.
    suppressPadUse_ = pad_ && SDL_GameControllerGetButton(pad_, bindings.padUse);
    suppressTrigger_ = pad_ && SDL_GameControllerGetAxis(pad_, bindings.padFire) > triggerThreshold;
    triggerPressed_ = false;
    padUsePressed_ = false;
}

void Input::handle(const SDL_Event &event) {
    observeController(event);
    switch (event.type) {
    case SDL_WINDOWEVENT:
        if (event.window.windowID != windowId_)
            break;
        if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST ||
            event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) {
            focused_ = event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED;
            clearTransient();
            captureMouse();
        }
        break;

    case SDL_CONTROLLERDEVICEADDED:
        openController(event.cdevice.which);
        break;
    case SDL_CONTROLLERDEVICEREMOVED:
        for (auto it = controllers_.begin(); it != controllers_.end(); ++it) {
            if (controllerId(it->get()) != event.cdevice.which) continue;
            const bool active = it->get() == pad_;
            controllers_.erase(it);
            if (active) {
                selectController(controllers_.empty() ? nullptr : controllers_.front().get());
                suppressHeldPadActions();
            }
            break;
        }
        break;

    case SDL_KEYDOWN:
    case SDL_KEYUP: {
        if (!focused_ || event.key.windowID != windowId_)
            break;
        auto code = event.key.keysym.scancode;
        if (code <= SDL_SCANCODE_UNKNOWN || code >= SDL_NUM_SCANCODES)
            break;
        const bool down = event.type == SDL_KEYDOWN;
        // A key consumed by a menu stays consumed until the next real press.
        if (down && event.key.repeat) break;
        keys_[code] = down;
        if (down) {
            if (code == bindings.toggleMouse)
                setMouseLook(!mouseLook_);
            if (code == bindings.center)
                centerView();
            if (code == bindings.fire)
                firePressed_ = true;
            if (code == bindings.use)
                usePressed_ = true;
        }
        break;
    }
    case SDL_MOUSEMOTION:
        if (focused_ && mouseLook_ && event.motion.windowID == windowId_ && SDL_GetRelativeMouseMode()) {
            mouseX_ += event.motion.xrel;
            mouseY_ += event.motion.yrel;
        }
        break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
        if (focused_ && event.button.windowID == windowId_ && event.button.button == SDL_BUTTON_LEFT) {
            mouseFire_ = event.type == SDL_MOUSEBUTTONDOWN;
            firePressed_ |= mouseFire_;
        }
        break;
    case SDL_CONTROLLERAXISMOTION:
        // A squeeze and release can both arrive before the next frame.
        if (pad_ && event.caxis.which == padId_ && event.caxis.axis == bindings.padFire) {
            if (event.caxis.value <= triggerThreshold) suppressTrigger_ = false;
            else if (focused_ && !suppressTrigger_) triggerPressed_ = true;
        }
        break;
    case SDL_CONTROLLERBUTTONUP:
        if (event.cbutton.which == padId_ && event.cbutton.button == bindings.padUse)
            suppressPadUse_ = false;
        break;
    case SDL_CONTROLLERBUTTONDOWN:
        if (focused_ && event.cbutton.which == padId_ && event.cbutton.button == bindings.padUse)
            padUsePressed_ = true;
        break;
    default:
        break;
    }
}

int Input::resizeLook(int renderHeight) {
    if (renderHeight <= 0) return 0;
    if (previousHeight_ && previousHeight_ != renderHeight)
        horizon_ *= static_cast<double>(renderHeight) / previousHeight_;
    previousHeight_ = renderHeight;
    return std::clamp(int(std::round(horizon_)), -renderHeight/3, renderHeight/3);
}

InputFrame Input::sample(float elapsedSeconds, int renderHeight, bool allowLook) {
    InputFrame frame;
    if (renderHeight <= 0)
        return frame;
    if (renderHeight != previousHeight_) resizeLook(renderHeight);
    const int limit = renderHeight / 3;
    if (focused_) {
        const float dt = std::max(elapsedSeconds, 0.0f);
        const Stick walk =
            stick(pad_, SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY, bindings.deadZone);
        const Stick look =
            stick(pad_, SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY, bindings.deadZone);
        frame.forward = key(bindings.forward) - key(bindings.back) - walk.y;
        frame.right = key(bindings.right) - key(bindings.left) + walk.x;
        const float length = std::hypot(frame.forward, frame.right);
        // A release can carry momentum. Focus loss, menus and analog
        // motion cancel it, even if focus returns before the next sample.
        if (walk.x || walk.y) keyboardMovement_ = false;
        else if (length > 0) keyboardMovement_ = true;
        frame.keyboardMovement = keyboardMovement_;
        if (length > 1.0f) {
            frame.forward /= length;
            frame.right /= length;
        }

        if (allowLook) {
            // Share small relative movements across two frames. Limit the
            // deferred turn on flicks and fade out the delay at low FPS.
            const double weight = std::clamp(1.0 - 30.0 * dt, 0.0, 0.5);
            auto smooth = [weight](double motion, double &carry) {
                const double next = std::clamp(weight * motion, -2.0, 2.0);
                const double result = motion + carry - next;
                carry = next;
                return result;
            };
            double dx = smooth(mouseX_, carryX_);
            const double dy = smooth(mouseY_, carryY_);
            // Absorb one count of lateral wobble during near-vertical look.
            // A sustained diagonal passes through once the buffer fills.
            const bool vertical = std::abs(dy) >= 2 * std::abs(dx) && dy != 0;
            const bool tail = !mouseX_ && !mouseY_ && driftX_ && dx;
            if (std::abs(dx) <= 1 && (vertical || tail)) {
                const double total = driftX_ + dx;
                driftX_ = std::clamp(total, -1.0, 1.0);
                dx = total - driftX_;
            } else {
                driftX_ = 0;
            }
            frame.yawRate = 2.8f * (look.x * bindings.stickSensitivity +
                                    key(bindings.lookRight) - key(bindings.lookLeft));
            frame.yawDelta =
                static_cast<float>(dx * 0.0025 * bindings.mouseSensitivity) + dt * frame.yawRate;
            const float verticalRate =
                key(bindings.lookUp) - key(bindings.lookDown) - look.y * bindings.stickSensitivity;
            const double delta = renderHeight * (0.65 * dt * verticalRate - dy * 0.0015 * bindings.mouseSensitivity);
            horizon_ += delta;
            // Keep fractional SDL motion but apply the two original limits independently.
            aimHalfDegrees_ = std::clamp(aimHalfDegrees_ + delta * 5 / std::max(renderHeight/40,1), -66., 66.);
        } else {
            carryX_ = carryY_ = driftX_ = 0;
        }
        const bool trigger = pad_ && SDL_GameControllerGetAxis(pad_, bindings.padFire) > triggerThreshold;
        if (!trigger) suppressTrigger_ = false;
        frame.fire = firePressed_ || triggerPressed_ || mouseFire_ || key(bindings.fire) ||
                     (trigger && !suppressTrigger_);
        const bool padUse = pad_ && SDL_GameControllerGetButton(pad_, bindings.padUse);
        if (!padUse) suppressPadUse_ = false;
        frame.use = usePressed_ || padUsePressed_ || key(bindings.use) || (padUse && !suppressPadUse_);
        frame.run = key(bindings.run) || (pad_ && SDL_GameControllerGetButton(pad_, bindings.padRun));
    }
    horizon_ = std::clamp(horizon_, -static_cast<double>(limit), static_cast<double>(limit));
    frame.horizon = static_cast<int>(std::round(horizon_));
    frame.aimHalfDegrees = int(std::trunc(aimHalfDegrees_ + std::copysign(1e-6,aimHalfDegrees_)));
    mouseX_ = mouseY_ = 0.0;
    firePressed_ = triggerPressed_ = usePressed_ = padUsePressed_ = false;
    return frame;
}
} // namespace smutard
