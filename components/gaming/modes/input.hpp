#pragma once
#include "view.hpp"
#include <SDL.h>
#include <bitset>

namespace modes {
inline Key button(int b) {
    switch (b) {
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
        return Key::left;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
        return Key::right;
    case SDL_CONTROLLER_BUTTON_DPAD_UP:
        return Key::up;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
        return Key::down;
    case SDL_CONTROLLER_BUTTON_A:
        return Key::select;
    case SDL_CONTROLLER_BUTTON_X:
        return Key::nextColumn;
    case SDL_CONTROLLER_BUTTON_Y:
        return Key::work;
    case SDL_CONTROLLER_BUTTON_B:
        return Key::back;
    default:
        return Key::none;
    }
}
// Navigate without activating a row. A reordered catalog must never start a different game.
inline bool select_play_row(Menu &menu, const Session &session, Action target) {
    if (menu.mode != 2 || menu.confirm)
        return false;
    for (int i = 0; i < catalog[2].count; ++i) {
        if (menu.selected().action == target)
            return true;
        if (menu.input(button(SDL_CONTROLLER_BUTTON_DPAD_DOWN), session) != Result::stay)
            return false;
    }
    return false;
}
struct Stick {
    bool latched = false;
    Key move(int x, int y) {
        if (std::abs(x) < 9000 && std::abs(y) < 9000)
            latched = false;
        if (latched || std::max(std::abs(x), std::abs(y)) < 20000)
            return Key::none;
        latched = true;
        if (std::abs(x) > std::abs(y))
            return x > 0 ? Key::right : Key::left;
        return y > 0 ? Key::down : Key::up;
    }
};
// Button-down events may describe a control already held when a controller
// was attached, remapped or returned to this window. Require its release.
struct PadState {
    Stick stick;
    std::bitset<SDL_CONTROLLER_BUTTON_MAX> held;
    void sync(SDL_GameController *pad) {
        held.reset();
        stick = {};
        if (!pad)
            return;
        SDL_GameControllerUpdate();
        for (int i = 0; i < SDL_CONTROLLER_BUTTON_MAX; ++i)
            held[i] = SDL_GameControllerGetButton(pad, static_cast<SDL_GameControllerButton>(i));
        stick.latched = std::abs(int(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX))) >= 9000 ||
                        std::abs(int(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY))) >= 9000;
    }
    Key event(unsigned b, bool down) {
        if (b >= held.size())
            return Key::none;
        bool fresh = down && !held[b];
        held[b] = down;
        return fresh ? button(int(b)) : Key::none;
    }
    Key route(SDL_GameController *pad, const SDL_Event &e, bool focused) {
        // A button can be queued before SDL delivers the removal notification.
        if (!focused || !pad || !SDL_GameControllerGetAttached(pad))
            return Key::none;
        const auto active = SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad));
        if (active < 0)
            return Key::none;
        if ((e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP) &&
            e.cbutton.which == active)
            return event(e.cbutton.button, e.type == SDL_CONTROLLERBUTTONDOWN);
        if (e.type == SDL_CONTROLLERAXISMOTION && e.caxis.which == active &&
            (e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTX || e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY))
            return stick.move(SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX),
                              SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY));
        return Key::none;
    }
};
// The supervised check uses normal menu navigation, but consumes Select
// and Back here so it cannot start a game or request a desktop switch.
struct PadCheck {
    enum class Step { work, play, steam, select, disconnect, reconnect, back, done };
    Step step = Step::work;
    SDL_JoystickID first = -1;

    const char *prompt(bool connected) const {
        if (!connected)
            return step == Step::reconnect ? "Reconnect your controller." : "Connect a controller.";
        switch (step) {
        case Step::work: return "Press Y to open Work.";
        case Step::play: return "Move right to Play.";
        case Step::steam: return "Move down to Steam library.";
        case Step::select: return "Press A to test selection. Steam will stay closed.";
        case Step::disconnect: return "Disconnect your controller.";
        case Step::reconnect: return "Reconnect your controller.";
        case Step::back: return "Press B to finish.";
        case Step::done: return "Controller check passed.";
        }
        return "";
    }
    void removed(SDL_JoystickID id) {
        if (id != first || first < 0)
            return;
        if (step == Step::disconnect)
            step = Step::reconnect;
        else if (step != Step::reconnect)
            *this = {};
    }
    void connected(SDL_JoystickID id) {
        if (step == Step::reconnect && id >= 0 && id != first)
            step = Step::back;
    }
    void accept(Key key, SDL_JoystickID id, Menu &menu, const Session &session) {
        if (id < 0 || key == Key::none)
            return;
        if (step == Step::back && id != first && key == Key::back) {
            step = Step::done;
            return;
        }
        if (step == Step::work && key == Key::work) {
            first = id;
            menu.input(key, session);
            step = Step::play;
        } else if (id == first && step == Step::play && key == Key::right) {
            menu.input(key, session);
            if (menu.mode == 2)
                step = Step::steam;
        } else if (id == first && step == Step::steam && key == Key::down) {
            menu.input(key, session);
            if (menu.selected().action == Action::steam)
                step = Step::select;
        } else if (id == first && step == Step::select && key == Key::select) {
            step = Step::disconnect;
        }
    }
};
inline Key keyboard(SDL_Keycode code) {
    switch (code) {
    case SDLK_ESCAPE:
        return Key::back;
    case SDLK_TAB:
        return Key::nextColumn;
    case SDLK_1:
        return Key::desktop;
    case SDLK_2:
        return Key::work;
    case SDLK_3:
        return Key::play;
    case SDLK_LEFT:
        return Key::left;
    case SDLK_RIGHT:
        return Key::right;
    case SDLK_UP:
        return Key::up;
    case SDLK_DOWN:
        return Key::down;
    case SDLK_KP_ENTER:
    case SDLK_RETURN:
        return Key::select;
    default:
        return Key::none;
    }
}
inline Key pointer(Menu &menu, int x, int y) {
    if (menu.confirm) {
        if (accept.contains(x, y))
            return Key::select;
        if (cancel.contains(x, y))
            return Key::back;
        return Key::none;
    }
    for (int i = 0; i < 3; ++i) {
        if (tile(i).contains(x, y))
            return std::array{Key::desktop, Key::work, Key::play}[i];
    }
    for (int i = 0; i < catalog[menu.mode].count; ++i) {
        if (shortcut(menu.mode, i).contains(x, y)) {
            menu.focus(menu.mode, i);
            return Key::select;
        }
    }
    return Key::none;
}
} // namespace modes
