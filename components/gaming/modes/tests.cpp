#include "input.hpp"
#include "session.hpp"
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>

namespace modes {
int run(bool preview);
}
using namespace modes;

static int checks = 0;
#define CHECK(expr)                                                                                    \
    do {                                                                                               \
        ++checks;                                                                                      \
        if (!(expr)) {                                                                                 \
            std::fprintf(stderr, "%d: %s\n", __LINE__, #expr);                                         \
            std::exit(1);                                                                              \
        }                                                                                              \
    } while (false)

static void session_cases() {
    Fields fields = properties("LoadState=loaded\nMainPID=41\nActiveState=active\nSubState=running\n");
    CHECK(state(fields) == Work::running);
    CHECK(state(properties("")) == Work::unknown);
    CHECK(properties("MainPID=1\nMainPID=2").empty());
    CHECK(properties("ActiveState=active\nunparsed\n").empty());
    for (auto pid : {"0", "-1", "1", "2!", "32 ", "2147483648", ""}) {
        fields["MainPID"] = pid;
        CHECK(state(fields) != Work::running);
    }
    fields["MainPID"] = "0";
    fields["SubState"] = "exited";
    CHECK(state(fields) == Work::busy);
    fields["SubState"] = "dead";
    fields["ActiveState"] = "inactive";
    CHECK(state(fields) == Work::idle);
    fields["LoadState"] = "not-found";
    CHECK(state(fields) == Work::unknown);
    auto seat = properties("Active=yes\nUser=1000\nVTNr=1\nType=wayland\nSeat=seat0\nLockedHint=no\n");
    CHECK(active_seat(seat));
    for (auto &[k, v] : seat) {
        auto other = seat;
        other.erase(k);
        CHECK(!active_seat(other));
        other[k] = "unexpected";
        CHECK(!active_seat(other));
    }
    seat["LockedHint"] = "yes";
    CHECK(!active_seat(seat));
}

static void routes() {
    Session s = inspect(true);
    for (int m = 0; m < 3; m++)
        for (int r = 0; r < catalog[m].count; r++) {
            Menu menu;
            menu.focus(m, r);
            auto app = menu.selected();
            auto args = command(app, pi_seat);
            CHECK(menu.input(Key::select, s) != Result::launch);
            if (app.action == Action::close || (!app.path && app.action != Action::steam)) {
                CHECK(args.empty());
                continue;
            }
            if (app.action == Action::omarchy || app.action == Action::gaming)
                CHECK(args.empty());
            else if (app.action != Action::steam)
                CHECK(args.size() == 1 && args[0] == app.path);
            auto real = s;
            real.preview = false;
            CHECK(menu.input(Key::select, real) == Result::launch);
            real.ready[m][r] = false;
            CHECK(menu.input(Key::select, real) == Result::stay);
            real.ready[m][r] = true;
            real.kde = false;
            CHECK(menu.input(Key::select, real) == Result::stay);
        }
    CHECK(catalog[2].apps[0].action == Action::gaming && catalog[2].count == 4);
    CHECK(command(catalog[2].apps[1], pi_seat) ==
          (Args{"/usr/local/bin/command-os-gpu-client", "/usr/local/bin/command-os-steam", "steam://open/main"}));
    CHECK(command(catalog[2].apps[1], mac_seat) ==
          (Args{"/usr/bin/steam", "steam://open/main"}));
    CHECK(command(catalog[2].apps[2], pi_seat) ==
          Args{"/home/steamos/.local/share/command-planetary-gpu/command-planetary-gpu"});
    CHECK(command(catalog[2].apps[2], mac_seat).empty());
    Menu exercise;
    exercise.focus(1, 0);
    exercise.input(keyboard(SDLK_3), s);
    CHECK(select_play_row(exercise, s, Action::steam) && exercise.row == 1);
    CHECK(select_play_row(exercise, s, Action::planetary) && exercise.row == 2);
    CHECK(!select_play_row(exercise, s, Action::editor) && exercise.row == 2);
    CHECK(exercise.resume_row == 0 && !exercise.confirm);
    Menu menu;
    menu.focus(1, 0);
    s.preview = false;
    s.work = Work::running;
    // Switching desktops asks first, since this desktop's windows close.
    CHECK(menu.input(Key::select, s) == Result::stay && menu.confirm);
    CHECK(menu.input(Key::back, s) == Result::stay && !menu.confirm);
    for (auto w : {Work::unknown, Work::busy}) {
        s.work = w;
        menu.focus(2, 1);
        CHECK(menu.input(Key::select, s) == Result::stay && !menu.confirm);
    }
    s.work = Work::running;
    for (int r : {1, 2}) {
        menu.focus(2, r);
        CHECK(menu.input(Key::select, s) == Result::stay && menu.confirm);
        CHECK(menu.input(Key::left, s) == Result::stay && menu.mode == 2 && menu.row == r);
        CHECK(menu.input(Key::back, s) == Result::stay && !menu.confirm);
        CHECK(menu.input(Key::select, s) == Result::stay && menu.confirm);
        s.kde = false;
        CHECK(menu.input(Key::select, s) == Result::stay && !menu.confirm);
        s.kde = true;
        CHECK(menu.input(Key::select, s) == Result::stay && menu.confirm);
        CHECK(menu.input(Key::select, s) == Result::launch && !menu.confirm);
    }
}

static void request_cases() {
    Fields path = {
        {"LoadState", "loaded"}, {"ActiveState", "active"},
        {"SubState", "waiting"}, {"DropInPaths", path_dropin},
        {"Unit", work_unit},     {"Paths", "/run/command-kde/command-work.request (PathChanged)"}};
    Fields service = {{"DropInPaths", service_dropin}, {"RemainAfterExit", "no"}};
    CHECK(on_demand(path, service));
    for (const auto &pair : path) {
        auto f = path;
        f.erase(pair.first);
        CHECK(!on_demand(f, service));
    }
    for (const auto &pair : service) {
        auto f = service;
        f.erase(pair.first);
        CHECK(!on_demand(path, f));
    }
    auto stale = path;
    stale["Paths"] = "/run/command-kde/kde02 (PathExists)";
    CHECK(!on_demand(stale, service));
    auto old = service;
    old["RemainAfterExit"] = "yes";
    CHECK(!on_demand(path, old));
    path["DropInPaths"] += " /etc/other";
    CHECK(!on_demand(path, service));
    namespace fs = std::filesystem;
    char dir[] = "/tmp/modes-XXXXXX";
    CHECK(mkdtemp(dir));
    auto file = fs::path(dir) / "command-work.request";
    auto sibling = fs::path(dir) / "sibling";
    CHECK(signal_work(dir));
    CHECK(fs::file_size(file) == 0 && signal_work(dir));
    fs::create_hard_link(file, sibling);
    CHECK(!signal_work(dir));
    fs::remove(file);
    fs::create_symlink(sibling, file);
    CHECK(!signal_work(dir));
    fs::remove(file);
    fs::rename(sibling, file);
    std::ofstream(file) << "saved";
    CHECK(!signal_work(dir) && fs::file_size(file) == 5);
    fs::remove(file);
    CHECK(chmod(dir, 0755) == 0 && !signal_work(dir));
    CHECK(fs::remove(dir));
}

// Desktop's first row is KDE Plasma, Work's first row is Omarchy, from either desktop.
static void desktops() {
    Session s = inspect(true);
    s.preview = false;
    Menu menu;
    CHECK(std::string(title_of(catalog[1].apps[0], s)) == "Switch to Omarchy");
    CHECK(menu.input(Key::select, s) == Result::quit);
    menu.focus(1, 0);
    CHECK(menu.input(Key::select, s) == Result::stay && menu.confirm);
    CHECK(menu.input(Key::select, s) == Result::launch && !menu.confirm);
    s.kde = false;
    s.omarchy = true;
    CHECK(std::string(title_of(catalog[0].apps[0], s)) == "Switch to KDE Plasma");
    CHECK(std::string(title_of(catalog[1].apps[0], s)) == "Return to Omarchy");
    CHECK(menu.input(Key::select, s) == Result::quit);
    menu.focus(0, 0);
    CHECK(menu.input(Key::select, s) == Result::stay && menu.confirm);
    CHECK(menu.input(Key::back, s) == Result::stay && !menu.confirm);
    s.ready[0][0] = false;
    CHECK(menu.input(Key::select, s) == Result::stay && !menu.confirm);
    s.omarchy = false;
    menu.focus(1, 0);
    CHECK(menu.input(Key::select, s) == Result::stay && !menu.confirm); // no desktop known
}

// Play's first row is Gaming Mode, from KDE or Omarchy; it never asks, since the
// desktop stays open. Full-screen games go through command-play.
static void gaming_mode() {
    Session s = inspect(true);
    s.preview = false;
    Menu menu;
    menu.focus(2, 0);
    CHECK(menu.selected().action == Action::gaming && switches(Action::gaming) &&
          !closes_desktop(Action::gaming));
    CHECK(std::string(title_of(menu.selected(), s)) == "Gaming Mode");
    for (auto w : {Work::unknown, Work::busy, Work::idle, Work::running}) {
        s.work = w;
        CHECK(menu.input(Key::select, s) == Result::launch && !menu.confirm);
    }
    s.kde = false;
    s.omarchy = true;
    CHECK(!here(menu.selected(), s) && menu.input(Key::select, s) == Result::launch);
    s.ready[2][0] = false;
    s.reason[2][0] = "Gaming Mode is not installed.";
    CHECK(menu.input(Key::select, s) == Result::stay && menu.notice == "Gaming Mode is not installed.");
    menu.focus(2, 1);
    s.work = Work::unknown;
    CHECK(std::string(title_of(menu.selected(), s)) == "Steam library");
    CHECK(menu.input(Key::select, s) == Result::launch && !menu.confirm);
    s.ready[2][1] = false;
    CHECK(menu.input(Key::select, s) == Result::stay);
    s.ready[2][1] = true;
    s.preview = true;
    CHECK(menu.input(Key::select, s) == Result::stay && menu.notice.find("Steam library") != std::string::npos);
    s.preview = false;
    menu.focus(2, 0);
    s.omarchy = false;
    s.ready[2][0] = true;
    CHECK(menu.input(Key::select, s) == Result::stay); // no desktop known
    const Args game{"/usr/local/lib/command-os/command-battle", "play"};
    CHECK(play_command(Action::game, game, command_play) ==
          (Args{command_play, "--name", "command-game", "--", game[0], "play"}));
    CHECK(play_command(Action::game, game, "/run/command-os/bin/command-play") ==
          (Args{"/run/command-os/bin/command-play", "--name", "command-game", "--", game[0], "play"}));
    CHECK(play_command(Action::game, game, "") == game);
    CHECK(play_command(Action::game, {}, command_play).empty());
    for (auto a : {Action::steam, Action::planetary})
        CHECK(play_command(a, {"/x"}, command_play) == Args{"/x"});
    // The seat per machine: the MacBook's KDE is command-seat.service for deck.
    CHECK(seat_for("MacBookPro11,1\n").kde_unit == "command-seat.service" &&
          seat_for("MacBookPro11,1").home == "/home/deck");
    CHECK(seat_for("").kde_unit == "command-kde-console.service" && seat_for("Raspberry Pi 5").home == "/home/steamos");
    CHECK(seat_for("MacBookPro11,2").home == "/home/steamos");
    CHECK(mac_seat.kde_runtime == pi_seat.kde_runtime && mac_seat.omarchy_unit == pi_seat.omarchy_unit);
    CHECK(pi_seat.work && !mac_seat.work);
#if defined(__linux__) && defined(__x86_64__)
    CHECK(supports_live_session(mac_seat) && !supports_live_session(pi_seat));
#elif defined(__linux__) && defined(__aarch64__)
    CHECK(supports_live_session(pi_seat) && !supports_live_session(mac_seat));
#else
    CHECK(!supports_live_session(pi_seat) && !supports_live_session(mac_seat));
#endif
}

static void controls() {
    auto preview = inspect(true);
    Menu menu;
    CHECK(menu.input(button(SDL_CONTROLLER_BUTTON_DPAD_LEFT), preview) == Result::stay &&
          menu.mode == 2);
    CHECK(menu.input(button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT), preview) == Result::stay &&
          menu.mode == 0);
    menu.input(keyboard(SDLK_2), preview);
    CHECK(menu.selected().action == Action::omarchy);
    CHECK(menu.input(button(SDL_CONTROLLER_BUTTON_A), preview) == Result::stay && menu.confirm);
    CHECK(menu.input(button(SDL_CONTROLLER_BUTTON_A), preview) == Result::stay && !menu.confirm &&
          menu.notice.rfind("Preview only", 0) == 0);
    auto busy = preview;
    busy.work = Work::running;
    menu.input(keyboard(SDLK_RIGHT), busy);
    CHECK(menu.selected().action == Action::gaming);
    // Gaming Mode keeps the desktop open: no question, only the preview notice.
    CHECK(menu.input(keyboard(SDLK_RETURN), busy) == Result::stay && !menu.confirm &&
          menu.notice.rfind("Preview only. The screen would switch", 0) == 0);
    menu.input(keyboard(SDLK_DOWN), busy);
    CHECK(menu.input(keyboard(SDLK_RETURN), busy) == Result::stay && menu.confirm);
    CHECK(pointer(menu, 55, 155) == Key::none);
    CHECK(menu.input(pointer(menu, 450, 405), busy) == Result::stay && !menu.confirm);
    menu.input(button(SDL_CONTROLLER_BUTTON_DPAD_DOWN), busy);
    CHECK(menu.selected().action == Action::planetary);
    menu.input(button(SDL_CONTROLLER_BUTTON_A), busy);
    CHECK(menu.input(pointer(menu, 700, 399), busy) == Result::stay && !menu.confirm);
    menu.input(button(SDL_CONTROLLER_BUTTON_DPAD_UP), preview);
    CHECK(menu.selected().action == Action::steam);
    CHECK(menu.input(button(SDL_CONTROLLER_BUTTON_B), preview) == Result::quit);
    CHECK(menu.input(keyboard(SDLK_ESCAPE), preview) == Result::quit);
    for (int m = 0; m < 3; m++) {
        auto t = tile(m);
        menu.input(pointer(menu, t.x + 2, t.y + 3), preview);
        CHECK(menu.mode == m && menu.row == 0);
        for (int r = 0; r < catalog[m].count; r++) {
            auto l = shortcut(m, r);
            CHECK(pointer(menu, l.x, l.y) == Key::select && menu.row == r);
            CHECK(pointer(menu, l.x + l.w, l.y) == Key::none);
        }
    }
}

static void transitions() {
    Stick stick;
    CHECK(stick.move(32767, 0) == Key::right);
    CHECK(stick.move(-32768, 0) == Key::none);
    CHECK(stick.move(8000, -6000) == Key::none);
    CHECK(stick.move(0, -26000) == Key::up);
    CHECK(stick.move(0, 16000) == Key::none);
    CHECK(stick.move(0, 0) == Key::none);
    CHECK(stick.move(-32768, 1) == Key::left);
    auto s = inspect(true);
    for (int i = 0; i < catalog[1].count; ++i) {
        Menu menu;
        menu.input(button(SDL_CONTROLLER_BUTTON_Y), s);
        for (int j = 0; j < i; ++j)
            menu.input(button(SDL_CONTROLLER_BUTTON_DPAD_DOWN), s);
        CHECK(menu.mode == 1 && menu.row == i);
        menu.input(button(SDL_CONTROLLER_BUTTON_X), s);
        CHECK(menu.row == (i + 3) % 6);
        menu.input(keyboard(SDLK_TAB), s);
        CHECK(menu.row == i);
        menu.input(button(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER), s);
        CHECK(menu.resume_row == i);
        CHECK(menu.mode == 2 && menu.row == 0);
        menu.returned(i % 2);
        CHECK(menu.mode == 1 && menu.row == i && !menu.confirm);
        CHECK(menu.notice.find("error") != std::string::npos ? i % 2 == 0 : i % 2 != 0);
    }
    Menu m;
    m.focus(1, 6);
    CHECK(m.mode == 0);
    m.focus(1, 2);
    CHECK(m.input(Key::select, s) == Result::stay && m.resume_row == -1);
    CHECK(!wait_for_game(-1) && !wait_for_game(0) && !wait_for_game(1));
    for (int code : {0, 1, 78}) {
        auto child = fork();
        if (child == 0)
            _exit(code);
        CHECK(child > 1);
        CHECK(wait_for_game(child) == (code == 0));
        CHECK(!wait_for_game(child));
    }
}

static void smoke() {
    CHECK(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) == 0);
    CHECK(std::string_view(SDL_GetCurrentVideoDriver()) == "dummy");
    // Drive the real button map, without dispatching the resulting launch request.
    // The first Play row switches VTs. The second is the windowed Steam action.
    Menu menu;
    auto session = inspect(true);
    session.preview = false;
    SDL_JoystickID previous = -1;
    SDL_Event queued{};
    PadCheck check;
    Menu guided;
    for (int i = 0; i < 2; i++) {
        int id = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, SDL_CONTROLLER_AXIS_MAX,
                                           SDL_CONTROLLER_BUTTON_MAX, 0);
        CHECK(id >= 0 && SDL_IsGameController(id));
        auto pad = SDL_GameControllerOpen(id);
        CHECK(pad && SDL_GameControllerGetAttached(pad));
        auto joystick = SDL_GameControllerGetJoystick(pad);
        const auto instance = SDL_JoystickInstanceID(joystick);
        CHECK(instance >= 0 && instance != previous);
        check.connected(instance);
        PadState controls;
        if (i)
            CHECK(controls.route(pad, queued, true) == Key::none && controls.held.none());
        previous = instance;
        SDL_Event motion{};
        motion.type = SDL_CONTROLLERAXISMOTION;
        motion.caxis.which = instance;
        motion.caxis.axis = SDL_CONTROLLER_AXIS_LEFTX;
        CHECK(SDL_JoystickSetVirtualButton(joystick, SDL_CONTROLLER_BUTTON_A, SDL_PRESSED) == 0);
        CHECK(SDL_JoystickSetVirtualAxis(joystick, SDL_CONTROLLER_AXIS_LEFTX, 28000) == 0);
        controls.sync(pad);
        CHECK(controls.event(SDL_CONTROLLER_BUTTON_A, true) == Key::none);
        CHECK(controls.route(pad, motion, true) == Key::none && controls.stick.latched);
        CHECK(SDL_JoystickSetVirtualButton(joystick, SDL_CONTROLLER_BUTTON_A, SDL_RELEASED) == 0);
        CHECK(SDL_JoystickSetVirtualAxis(joystick, SDL_CONTROLLER_AXIS_LEFTX, 0) == 0);
        SDL_GameControllerUpdate();
        CHECK(controls.event(SDL_CONTROLLER_BUTTON_A, false) == Key::none);
        CHECK(controls.event(SDL_CONTROLLER_BUTTON_A, true) == Key::select);
        CHECK(controls.event(SDL_CONTROLLER_BUTTON_A, true) == Key::none);
        CHECK(controls.route(pad, motion, true) == Key::none && !controls.stick.latched);
        CHECK(SDL_JoystickSetVirtualAxis(joystick, SDL_CONTROLLER_AXIS_LEFTX, 28000) == 0);
        SDL_GameControllerUpdate();
        CHECK(controls.route(pad, motion, false) == Key::none);
        auto other = motion;
        other.caxis.which = instance + 1;
        CHECK(controls.route(pad, other, true) == Key::none);
        other = motion;
        other.caxis.axis = SDL_CONTROLLER_AXIS_RIGHTX;
        CHECK(controls.route(pad, other, true) == Key::none);
        CHECK(controls.route(pad, motion, true) == Key::right);
        CHECK(SDL_JoystickSetVirtualAxis(joystick, SDL_CONTROLLER_AXIS_LEFTX, 0) == 0);
        controls.sync(pad);
        auto press = [&](SDL_GameControllerButton b) {
            SDL_FlushEvents(SDL_CONTROLLERBUTTONDOWN, SDL_CONTROLLERBUTTONUP);
            CHECK(SDL_JoystickSetVirtualButton(joystick, b, SDL_PRESSED) == 0);
            SDL_GameControllerUpdate();
            CHECK(SDL_GameControllerGetButton(pad, b) == SDL_PRESSED);
            SDL_Event event{};
            CHECK(SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_CONTROLLERBUTTONDOWN,
                                 SDL_CONTROLLERBUTTONDOWN) == 1);
            CHECK(event.cbutton.which == instance && event.cbutton.button == b);
            queued = event;
            CHECK(controls.route(nullptr, event, true) == Key::none);
            CHECK(controls.route(pad, event, false) == Key::none);
            const auto key = controls.route(pad, event, true);
            check.accept(key, instance, guided, session);
            CHECK(key == button(b) && key != Key::none);
            CHECK(controls.route(pad, event, true) == Key::none);
            CHECK(SDL_JoystickSetVirtualButton(joystick, b, SDL_RELEASED) == 0);
            SDL_GameControllerUpdate();
            CHECK(SDL_GameControllerGetButton(pad, b) == SDL_RELEASED);
            CHECK(SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_CONTROLLERBUTTONUP,
                                 SDL_CONTROLLERBUTTONUP) == 1);
            CHECK(controls.route(pad, event, false) == Key::none && controls.held[b]);
            CHECK(controls.route(pad, event, true) == Key::none && controls.held.none());
            return menu.input(key, session);
        };
        if (!i) {
            CHECK(press(SDL_CONTROLLER_BUTTON_Y) == Result::stay);
            CHECK(press(SDL_CONTROLLER_BUTTON_DPAD_DOWN) == Result::stay);
            CHECK(press(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) == Result::stay);
            CHECK(menu.selected().action == Action::gaming);
            CHECK(press(SDL_CONTROLLER_BUTTON_DPAD_DOWN) == Result::stay);
            CHECK(menu.selected().action == Action::steam);
            CHECK(press(SDL_CONTROLLER_BUTTON_A) == Result::launch);
            CHECK(check.step == PadCheck::Step::disconnect && guided.selected().action == Action::steam);
            check.removed(instance + 1);
            CHECK(check.step == PadCheck::Step::disconnect);
            menu.returned(true);
            CHECK(menu.mode == 1 && menu.row == 1 && !menu.confirm);
        } else {
            CHECK(check.step == PadCheck::Step::back);
            check.accept(Key::back, check.first, guided, session);
            CHECK(check.step == PadCheck::Step::back);
            CHECK(press(SDL_CONTROLLER_BUTTON_B) == Result::quit);
            CHECK(check.step == PadCheck::Step::done);
            CHECK(press(SDL_CONTROLLER_BUTTON_LEFTSHOULDER) == Result::stay);
            CHECK(menu.selected().action == Action::close);
            CHECK(press(SDL_CONTROLLER_BUTTON_A) == Result::quit);
        }
        CHECK(SDL_JoystickDetachVirtual(id) == 0);
        CHECK(!SDL_GameControllerGetAttached(pad));
        CHECK(SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) == instance);
        if (!i) {
            check.removed(instance);
            check.connected(instance);
            CHECK(check.step == PadCheck::Step::reconnect);
        }
        CHECK(controls.route(pad, queued, true) == Key::none && controls.held.none());
        controls.stick.latched = true;
        CHECK(controls.route(pad, motion, true) == Key::none && controls.stick.latched);
        SDL_GameControllerClose(pad);
    }
    SDL_FlushEvents(SDL_FIRSTEVENT, SDL_LASTEVENT);
    for (SDL_Keycode k : {SDLK_2, SDLK_RETURN, SDLK_3, SDLK_RETURN, SDLK_ESCAPE, SDLK_ESCAPE}) {
        SDL_Event e{};
        e.type = SDL_KEYDOWN;
        e.key.keysym.sym = k;
        CHECK(SDL_PushEvent(&e) == 1);
    }
    CHECK(run(true) == 0);
}

int main(int argc, char **argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--seat-steam") {
        namespace fs = std::filesystem;
        // Only the private Linux seat fixture mounts these stand-ins.
        if (!fs::exists("/test/seat-check") || fs::exists("/run/systemd") ||
            !fs::equivalent("/test/seat-check", "/usr/bin/systemctl") ||
            !fs::equivalent("/test/seat-check", "/usr/bin/command-omarchy-session") ||
            !fs::equivalent("/test/seat-check", "/usr/local/bin/command-os-session"))
            return 64;
        if (inspect(false).kde) {
            if (!fs::equivalent("/test/seat-check", "/usr/bin/steam") ||
                !fs::equivalent("/test/seat-check", "/usr/local/bin/command-os-gpu-client"))
                return 64;
            return play(catalog[2].apps[1], Work::idle).empty() ? 0 : 78;
        }
        return Children{}.open(catalog[2].apps[1]).empty() ? 0 : 78;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--smoke")
        smoke();
    else if (argc == 1) {
        session_cases();
        request_cases();
        routes();
        desktops();
        gaming_mode();
        controls();
        transitions();
    } else
        return 64;
    std::printf("Passed %d checks\n", checks);
}
