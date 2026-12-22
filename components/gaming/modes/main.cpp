#include "input.hpp"
#include "session.hpp"
#include <cstdio>
#include <memory>
#include <stdexcept>

namespace modes {
namespace {
struct Frame {
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
    cairo_t *cr = cairo_create(surface);
    Frame() = default;
    Frame(const Frame &) = delete;
    ~Frame() {
        cairo_destroy(cr);
        cairo_surface_destroy(surface);
    }

    void paint(const Menu &menu, const Session &session, bool pad) {
        draw(cr, menu, session, pad);
        cairo_surface_flush(surface);
        if (cairo_status(cr) || cairo_surface_status(surface))
            throw std::runtime_error("Cannot render the launcher");
    }
};
struct Shutdown {
    ~Shutdown() { SDL_Quit(); }
};

} // namespace

enum class Check { none, window, game, restored, controller };

// Internal navigation only. Never post events to another app or click the desktop.
template <typename Paint>
static Result exercise(SDL_Window *window, Menu &menu, Check check, Paint paint) {
    auto require = [](bool ok) {
        if (!ok)
            throw std::runtime_error("Modes check interrupted or its session changed");
    };
    auto driver = SDL_GetCurrentVideoDriver();
    require(driver && std::string_view(driver) == "wayland");
    auto pump = [&](Uint32 duration, bool await_focus) {
        auto begin = SDL_GetTicks();
        do {
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                require(e.type != SDL_QUIT && e.type != SDL_KEYDOWN && e.type != SDL_MOUSEBUTTONDOWN &&
                        e.type != SDL_CONTROLLERBUTTONDOWN && e.type != SDL_JOYBUTTONDOWN &&
                        e.type != SDL_FINGERDOWN &&
                        (e.type != SDL_WINDOWEVENT || (e.window.event != SDL_WINDOWEVENT_FOCUS_LOST &&
                                                       e.window.event != SDL_WINDOWEVENT_CLOSE)));
            }
            const bool focused =
                SDL_GetKeyboardFocus() == window &&
                (SDL_GetWindowFlags(window) & (SDL_WINDOW_SHOWN | SDL_WINDOW_INPUT_FOCUS)) ==
                    (SDL_WINDOW_SHOWN | SDL_WINDOW_INPUT_FOCUS);
            if (await_focus && focused)
                return;
            require(await_focus || focused);
            SDL_Delay(16);
        } while (SDL_GetTicks() - begin < duration);
        require(!await_focus);
    };
    pump(5000, true);
    require(menu.mode == 1 && menu.row == 0 && !menu.confirm);
    auto report = [&](const char *stage) {
        int w = 0, h = 0;
        SDL_GetWindowSize(window, &w, &h);
        require(w >= 800 && h >= 480);
        std::fprintf(stderr, "MODES_PAINT stage=%s driver=%s focused=1 size=%dx%d mode=%d row=%d\n",
                     stage, driver, w, h, menu.mode, menu.row);
    };
    report(check == Check::restored ? "return" : "work");
    pump(2000, false);
    if (check == Check::restored)
        return Result::quit;
    auto session = inspect(false);
    require((session.kde && session.work == Work::idle) || (check == Check::window && session.omarchy));
    require(menu.input(keyboard(SDLK_3), session) == Result::stay);
    require(select_play_row(menu, session, check == Check::game ? Action::planetary : Action::steam));
    require(menu.resume_row == 0 && !menu.confirm);
    paint(session);
    pump(1250, false);
    report("play");
    if (check == Check::window)
        return Result::quit;
    auto live = inspect(false);
    pump(50, false);
    require(check == Check::game && live.kde && live.work == Work::idle &&
            menu.input(button(SDL_CONTROLLER_BUTTON_A), live) == Result::launch);
    return Result::launch;
}

// Leaving this scope releases the window, graphics buffers and controller before Play starts.
static Result show(Menu &menu, Session &session, Children &children, Check check) {
    const bool preview = session.preview;
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER))
        throw std::runtime_error(SDL_GetError());
    Shutdown cleanup;
    using Window = std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)>;
    Window window(SDL_CreateWindow("Command Modes", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                   width, height, SDL_WINDOW_RESIZABLE),
                  SDL_DestroyWindow);
    if (!window)
        throw std::runtime_error(SDL_GetError());
    SDL_SetWindowMinimumSize(window.get(), 800, 480);
    Frame frame;
    using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_FreeSurface)>;
    Surface buffer(SDL_CreateRGBSurfaceWithFormatFrom(
                       cairo_image_surface_get_data(frame.surface), width, height, 32,
                       cairo_image_surface_get_stride(frame.surface), SDL_PIXELFORMAT_ARGB8888),
                   SDL_FreeSurface);
    if (!buffer)
        throw std::runtime_error(SDL_GetError());
    using Pad = std::unique_ptr<SDL_GameController, decltype(&SDL_GameControllerClose)>;
    Pad pad(nullptr, SDL_GameControllerClose);
    PadState controls;
    PadCheck guide;
    const bool checking = check == Check::controller;
    const auto started = SDL_GetTicks();
    auto instance = [&] {
        return pad ? SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad.get())) : -1;
    };
    auto find_pad = [&] {
        pad.reset();
        for (int i = 0; !pad && i < SDL_NumJoysticks(); ++i)
            if (SDL_IsGameController(i))
                pad.reset(SDL_GameControllerOpen(i));
        controls.sync(pad.get());
        if (checking)
            guide.connected(instance());
    };
    find_pad();
    bool hints = bool(pad);
    bool dirty = true;
    SDL_Rect dest{};
    auto paint = [&](const Session &current) {
        SDL_Surface *screen = SDL_GetWindowSurface(window.get());
        if (!screen)
            throw std::runtime_error(SDL_GetError());
        double scale = std::min(double(screen->w) / width, double(screen->h) / height);
        int w = int(scale * width), h = int(scale * height);
        dest = {(screen->w - w) / 2, (screen->h - h) / 2, w, h};
        frame.paint(menu, current, hints);
        if (SDL_FillRect(screen, nullptr, SDL_MapRGB(screen->format, 12, 16, 23)) ||
            SDL_BlitScaled(buffer.get(), nullptr, screen, &dest) ||
            SDL_UpdateWindowSurface(window.get()))
            throw std::runtime_error(SDL_GetError());
    };
    for (;;) {
        if (checking && SDL_GetTicks() - started >= 90000)
            throw std::runtime_error("Controller check timed out");
        if (dirty) {
            if (checking)
                menu.notice = guide.prompt(bool(pad));
            paint(session);
            dirty = false;
            if (checking && guide.step == PadCheck::Step::done) {
                std::fprintf(stderr, "MODES_CONTROLLER_OK navigation=1 reconnect=1\n");
                return Result::quit;
            }
            if (!checking && check != Check::none)
                return exercise(window.get(), menu, check, paint);
        }
        SDL_Event event;
        if (checking) {
            if (!SDL_WaitEventTimeout(&event, 250))
                continue;
            if (event.type == SDL_QUIT || event.type == SDL_KEYDOWN || event.type == SDL_MOUSEBUTTONDOWN ||
                (event.type == SDL_WINDOWEVENT && (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST ||
                                                   event.window.event == SDL_WINDOWEVENT_CLOSE)))
                throw std::runtime_error("Controller check cancelled");
        } else if (!SDL_WaitEvent(&event))
            throw std::runtime_error(SDL_GetError());
        children.reap();
        Key key = Key::none;
        switch (event.type) {
        case SDL_QUIT:
            return Result::quit;
        case SDL_WINDOWEVENT:
            if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                menu.confirm = false;
                controls.stick.latched = true;
            }
            if (event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) {
                controls.sync(pad.get());
                session = inspect(preview);
            }
            dirty = true;
            break;
        case SDL_CONTROLLERDEVICEADDED:
            if (!pad) {
                find_pad();
                hints = bool(pad);
                dirty = true;
            }
            break;
        case SDL_CONTROLLERDEVICEREMOVED:
            if (pad && event.cdevice.which == instance() && !SDL_GameControllerGetAttached(pad.get())) {
                if (checking)
                    guide.removed(event.cdevice.which);
                menu.confirm = false;
                find_pad();
                hints = bool(pad);
                dirty = true;
            }
            break;
        case SDL_CONTROLLERDEVICEREMAPPED:
            if (pad && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad.get())) == event.cdevice.which) {
                menu.confirm = false;
                controls.sync(pad.get());
                dirty = true;
            }
            break;
        case SDL_CONTROLLERAXISMOTION:
        case SDL_CONTROLLERBUTTONUP:
        case SDL_CONTROLLERBUTTONDOWN:
            key = controls.route(pad.get(), event, SDL_GetWindowFlags(window.get()) & SDL_WINDOW_INPUT_FOCUS);
            if (key != Key::none)
                hints = true;
            break;
        case SDL_KEYDOWN:
            if (!event.key.repeat && !(event.key.keysym.mod & (KMOD_ALT | KMOD_CTRL | KMOD_GUI))) {
                key = keyboard(event.key.keysym.sym);
                hints = false;
            }
            break;
        case SDL_MOUSEBUTTONDOWN:
            if (event.button.button == SDL_BUTTON_LEFT && event.button.clicks == 1 && dest.w > 0 &&
                dest.h > 0 && event.button.x >= dest.x && event.button.x < dest.x + dest.w &&
                event.button.y >= dest.y && event.button.y < dest.y + dest.h) {
                int x = (event.button.x - dest.x) * width / dest.w;
                int y = (event.button.y - dest.y) * height / dest.h;
                key = pointer(menu, x, y);
                hints = false;
            }
            break;
        }
        if (key == Key::none)
            continue;
        if (checking) {
            guide.accept(key, instance(), menu, session);
            dirty = true;
            continue;
        }
        if (key == Key::select)
            session = inspect(preview);
        dirty = true;
        switch (menu.input(key, session)) {
        case Result::quit:
            return Result::quit;
        case Result::stay:
            break;
        case Result::launch:
            if (menu.mode == 2 && !switches(menu.selected().action) && !session.omarchy)
                return Result::launch;
            menu.notice = children.open(menu.selected());
            if (menu.notice.empty()) {
                if (menu.mode == 0 || session.omarchy || switches(menu.selected().action))
                    return Result::quit;
                menu.remember();
                std::fprintf(stderr, "Command Modes Work shortcut %d requested\n", menu.row);
            }
            session = inspect(preview);
            break;
        }
    }
}

static int start(bool preview, int mode, Check check = Check::none) {
    Menu menu;
    menu.focus(mode, 0);
    Children children;
    bool failed = false;
    for (;;) {
        auto session = inspect(preview);
        if (!session.kde && !session.omarchy)
            throw std::runtime_error("Open from the active KDE Plasma or Omarchy desktop");
        if (check != Check::none && check != Check::controller && !(check == Check::window && session.omarchy) &&
            (preview || session.work != Work::idle))
            throw std::runtime_error("Modes checks require an idle Work session");
        if (show(menu, session, children, check) == Result::quit)
            return failed ? 1 : 0;
        if (preview || menu.mode != 2)
            throw std::runtime_error("Invalid Play request");
        if (check == Check::game) {
            if (menu.selected().action != Action::planetary || SDL_WasInit(0) != 0)
                throw std::runtime_error("Unexpected check target or SDL still active");
            std::fprintf(stderr, "MODES_RELEASED_SDL\n");
            check = Check::restored;
        }
        const auto status = play(menu.selected(), session.work);
        failed = !status.empty();
        menu.returned(status.empty());
        if (!status.empty())
            menu.notice = status;
        std::fprintf(stderr, "Command Modes return mode=%d row=%d\n", menu.mode, menu.row);
    }
}

int run(bool preview) {
    return start(preview, 0);
}
} // namespace modes

#ifndef MODES_TEST
int main(int argc, char **argv) try {
    using namespace modes;
    if (argc == 4 && std::string_view(argv[1]) == "--snapshot") {
        Menu menu;
        for (int i = 0; i < 3; i++)
            if (std::string_view(argv[2]) == catalog[i].title) {
                menu.focus(i, 0);
                Frame frame;
                frame.paint(menu, inspect(true), false);
                return cairo_surface_write_to_png(frame.surface, argv[3]) == CAIRO_STATUS_SUCCESS ? 0
                                                                                                  : 1;
            }
    }
    if (argc == 2 && std::string_view(argv[1]) == "--preview")
        return run(true);
    if (argc == 2 && std::string_view(argv[1]) == "--check-controller")
        return start(true, 0, Check::controller);
    const bool live_supported = supports_live_session(seat());
    if (!live_supported && argc == 1)
        return run(true);
    if (live_supported && argc == 2 && std::string_view(argv[1]) == "--check-window")
        return start(false, 1, Check::window);
    if (live_supported && !seat().intel() && argc == 2 &&
        std::string_view(argv[1]) == "--check-planetary-return")
        return start(false, 1, Check::game);
    if (argc == 2 && std::string_view(argv[1]) == "--check-desktop") {
        const auto live = inspect(false);
        if (!live.kde && !live.omarchy)
            return 78;
        std::printf("MODES_DESKTOP_OK work=%d desktop=%s\n", int(live.work), live.kde ? "kde" : "omarchy");
        for (int m = 0; m < 3; ++m)
            for (int r = 0; r < catalog[m].count; ++r)
                std::printf("%s/%s available=%d\n", catalog[m].title, title_of(catalog[m].apps[r], live),
                            int(live.ready[m][r]));
        return 0;
    }
    if (live_supported && argc == 2 && std::string_view(argv[1]) == "--work")
        return start(false, 1);
    if (argc == 1)
        return run(false);
    std::fprintf(stderr, "Usage: command-modes [--preview | --snapshot Desktop|Work|Play output.png]\n"
                         "Use --check-controller for guided navigation and reconnect.\n"
                         "Command OS supports --work, --check-desktop and --check-window.\n"
                         "Pi only: --check-planetary-return opens the installed offline game.\n");
    return 64;
} catch (const std::exception &e) {
    std::fprintf(stderr, "Command Modes: %s\n", e.what());
    return 1;
}
#endif
