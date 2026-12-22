#include "session.hpp"
#include "apps.hpp"
#include "../../intel/src/desktop-graphics.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;
namespace modes {
namespace {
std::vector<char *> arguments(Args &args) {
    std::vector<char *> result;
    for (auto &arg : args)
        result.push_back(arg.data());
    result.push_back(nullptr);
    return result;
}

// No shell or fallback executable. Bound calls to the system bus and the
// amount of text accepted from it. Treat any failed query as unknown.
std::string query(Args args) {
    args.insert(args.begin(), {"/usr/bin/timeout", "--kill-after=1s", "3s"});
    auto argv = arguments(args);
    int out[2];
    if (pipe(out) != 0)
        return {};
    posix_spawn_file_actions_t file;
    if (posix_spawn_file_actions_init(&file) != 0) {
        close(out[0]);
        close(out[1]);
        return {};
    }
    pid_t child = -1;
    bool ok = out[0] > STDERR_FILENO && out[1] > STDERR_FILENO &&
              !posix_spawn_file_actions_adddup2(&file, out[1], STDOUT_FILENO) &&
              !posix_spawn_file_actions_addclose(&file, out[0]) &&
              !posix_spawn_file_actions_addclose(&file, out[1]) &&
              !posix_spawn(&child, argv[0], &file, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&file);
    close(out[1]);
    std::string result;
    if (ok) {
        char buf[512];
        for (;;) {
            auto n = read(out[0], buf, sizeof(buf));
            if (n < 0 && errno == EINTR)
                continue;
            if (n == 0)
                break;
            if (n < 0 || result.size() + n > 4096) {
                ok = false;
                break;
            }
            result.append(buf, n);
        }
    }
    close(out[0]);
    if (child <= 0)
        return {};
    int status;
    while (waitpid(child, &status, 0) < 0)
        if (errno != EINTR)
            return {};
    if (!ok || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
        return {};
    return result;
}

std::string_view env(const char *name) {
    const char *value = std::getenv(name);
    return value ? value : "";
}
Work unit_state(const char *unit) {
    return state(properties(query({"/usr/bin/systemctl", "show", unit, "-p", "LoadState", "-p",
                                   "ActiveState", "-p", "SubState", "-p", "MainPID"})));
}
} // namespace

const Seat &seat() {
    static const Seat &once = []() -> const Seat & {
        std::string product;
        std::getline(std::ifstream("/sys/class/dmi/id/product_name"), product);
        return seat_for(product);
    }();
    return once;
}
namespace {
Work work_state() {
    return seat().work ? unit_state(work_unit) : Work::idle;
}
// An installed Command OS tool, or empty.
std::string tool(std::string_view name) {
    for (auto dir : tool_dirs) {
        auto path = std::string(dir) + "/" + std::string(name);
        struct stat st{};
        if (!stat(path.c_str(), &st) && S_ISREG(st.st_mode) && access(path.c_str(), X_OK) == 0)
            return path;
    }
    return {};
}
bool active_login() {
    auto sid = query({"/usr/bin/loginctl", "show-seat", "seat0", "-p", "ActiveSession", "--value"});
    if (!sid.empty() && sid.back() == '\n')
        sid.pop_back();
    if (sid.empty() || sid.find_first_not_of("0123456789c") != std::string::npos)
        return false;
    return active_seat(
        properties(query({"/usr/bin/loginctl", "show-session", sid, "-p", "Active", "-p", "LockedHint",
                          "-p", "User", "-p", "VTNr", "-p", "Type", "-p", "Seat"})));
}
// A stopped compositor can leave its socket inode behind after a VT switch.
// Probe without sending any protocol requests or waiting for a full queue.
static bool live_display(const std::string &path) {
    struct stat st{};
    sockaddr_un address{};
    if (path.size() >= sizeof address.sun_path || lstat(path.c_str(), &st) ||
        !S_ISSOCK(st.st_mode) || st.st_uid != getuid())
        return false;
#ifdef __linux__
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0)
        return false;
    ucred peer{};
    socklen_t size = sizeof peer;
    bool ready = !connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof address) &&
                 !getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &size) &&
                 size == sizeof peer && peer.uid == getuid() && peer.pid > 1;
    close(fd);
    return ready;
#else
    return false;
#endif
}
bool desktop() {
    const auto &s = seat();
    const auto socket = std::string(s.kde_runtime) + "/" + std::string(s.kde_socket);
    if (getuid() != 1000 || geteuid() != 1000 || env("HOME") != s.home ||
        env("XDG_SESSION_TYPE") != "wayland" || env("XDG_CURRENT_DESKTOP") != "KDE" ||
        env("XDG_RUNTIME_DIR") != s.kde_runtime || env("DBUS_SESSION_BUS_ADDRESS").empty() ||
        (env("WAYLAND_DISPLAY") != s.kde_socket && env("WAYLAND_DISPLAY") != socket))
        return false;
    if (!live_display(socket) ||
        unit_state(std::string(s.kde_unit).c_str()) != Work::running)
        return false;
    return active_login();
}
enum class Omarchy { absent, console, original };

// The original Intel boot has just one unit. Verify its actual program before
// accepting it as Omarchy. The new boot reuses that unit name for Plasma.
Omarchy omarchy_service() {
    auto full = properties(query({"/usr/bin/systemctl", "show", std::string(seat().omarchy_unit),
                                  "-p", "LoadState", "-p", "ActiveState", "-p", "SubState", "-p", "MainPID"}));
    if (state(full) == Work::running)
        return Omarchy::console;
    if (!seat().intel() || full["LoadState"] != "not-found")
        return Omarchy::absent;
    auto active = properties(query({"/usr/bin/systemctl", "show", "command-seat.service",
                                    "-p", "LoadState", "-p", "ActiveState", "-p", "SubState",
                                    "-p", "MainPID", "-p", "ExecStart"}));
    if (state(active) == Work::running && intel::omarchy_seat(active["ExecStart"]))
        return Omarchy::original;
    return Omarchy::absent;
}
// The full Omarchy desktop runs Command Modes on the host through its seat controller.
Omarchy omarchy_desktop() {
    if (getuid() != 1000 || geteuid() != 1000 || env("HOME") != seat().home ||
        env("XDG_SESSION_TYPE") != "wayland" || env("XDG_CURRENT_DESKTOP") != "Hyprland" ||
        env("XDG_RUNTIME_DIR") != "/run/user/1000" || env("WAYLAND_DISPLAY").empty())
        return Omarchy::absent;
    const auto display = env("WAYLAND_DISPLAY");
    if (display.find('/') != std::string_view::npos)
        return Omarchy::absent;
    auto socket = "/run/user/1000/" + std::string(display);
    return live_display(socket) && active_login() ? omarchy_service() : Omarchy::absent;
}

// command-desktop-switch@.service puts the other full desktop on the screen.
std::string switch_unit(std::string_view to) {
    return "command-desktop-switch@" + std::string(to) + ".service";
}
bool switch_ready(std::string_view to) {
    auto loaded = [](std::string unit) {
        return properties(query({"/usr/bin/systemctl", "show", unit, "-p", "LoadState"}))["LoadState"] == "loaded";
    };
    const auto target = to == "gaming" ? "command-gaming@steam.service" :
                        to == "kde" ? seat().kde_unit : seat().omarchy_unit;
    return loaded(switch_unit(to)) && loaded(std::string(target));
}
} // namespace

// PathChanged watches the close of a writable descriptor. No file contents
// are needed. In particular, never truncate or write an existing file.
bool signal_work(const char *directory) {
    int dir = open(directory, O_DIRECTORY | O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (dir < 0)
        return false;
    struct stat st{};
    bool ok = fstat(dir, &st) == 0 && st.st_uid == getuid() && (st.st_mode & 07777) == 0700;
    constexpr char name[] = "command-work.request";
    if (ok && fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) == 0)
        ok = S_ISREG(st.st_mode) && st.st_uid == getuid() && (st.st_mode & 07777) == 0600 &&
             st.st_size == 0 && st.st_nlink == 1;
    else if (ok)
        ok = errno == ENOENT;
    int fd =
        ok ? openat(dir, name, O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600) : -1;
    close(dir);
    return fd >= 0 && close(fd) == 0;
}

static Invocation resolve(const Entry &app, bool open = false) {
    const auto executable = [](const char *path) {
        struct stat st{};
        return path && *path && !stat(path, &st) && S_ISREG(st.st_mode) && access(path, X_OK) == 0;
    };
    switch (app.action) {
    case Action::studio:
        return resolve_app(App::Studio);
    case Action::game:
        return resolve_app(App::Game);
    case Action::projects:
        return open ? resolve_projects_on_launch() : resolve_app(App::Projects);
    case Action::assistant:
        return resolve_app(App::Assistant);
    case Action::steam: {
        auto args = command(app, seat());
        if (executable(args.front().c_str()) && (seat().intel() || executable(args[1].c_str())))
            return {args, {}};
        return {{}, "Steam desktop launcher unavailable."};
    }
    case Action::editor:
        if (executable("/usr/bin/kwrite"))
            return {{"/usr/bin/kwrite"}, {}};
        if (executable("/usr/bin/kate"))
            return {{"/usr/bin/kate", "--new"}, {}};
        if (executable("/usr/bin/konsole") && executable("/usr/bin/nano"))
            return {{"/usr/bin/konsole", "--separate", "-e", "/usr/bin/nano"}, {}};
        return {{}, "Install KWrite, Kate or Konsole with nano to edit a document."};
    default:
        auto args = command(app, seat());
        return !args.empty() && executable(args.front().c_str()) ? Invocation{args, {}} : Invocation{};
    }
}

// Use the same seat controller as Super+F9. On Intel hyprctl and the
// controller's X11 socket are inside the running desktop's capsule.
static Args omarchy_steam(Omarchy service) {
    if (service == Omarchy::absent)
        return {};
    auto owned_socket = [](const std::string &path) {
        struct stat st{};
        return !lstat(path.c_str(), &st) && S_ISSOCK(st.st_mode) && st.st_uid == getuid();
    };
    const std::string runtime = "/run/user/1000/";
    if (!seat().intel()) {
        if (!owned_socket(runtime + "command-os/session.sock") ||
            access("/usr/local/bin/command-os-session", X_OK) || access("/usr/local/bin/command-os-steam", X_OK))
            return {};
        return {"/usr/local/bin/command-os-session", "switch", "steam"};
    }
    auto display = env("DISPLAY"), signature = env("HYPRLAND_INSTANCE_SIGNATURE");
    const auto controller = env("COMMAND_OS_SESSION_BIN"), library = env("COMMAND_OMARCHY_LIB");
    const bool runtime_pair = controller == "/run/command-os/bin/command-os-session" &&
                              library == "/run/command-os/omarchy";
    const bool staged = service == Omarchy::console && runtime_pair &&
                        !access("/run/command-os/bin/command-os-session", X_OK) &&
                        !access("/run/command-os/omarchy/omarchy-session.lua", R_OK);
    // Older controllers can advertise both staging paths even on the original
    // disk-only seat. Strip this exact stale pair only in the callback process.
    auto missing = [](const char *path) {
        struct stat st{};
        return lstat(path, &st) && errno == ENOENT;
    };
    const bool stale = service == Omarchy::original && runtime_pair &&
                       missing("/run/command-os/bin/command-os-session") && missing("/run/command-os/omarchy") &&
                       !access("/usr/bin/env", X_OK);
    const bool original = service == Omarchy::original &&
                          ((controller.empty() && library.empty()) || stale ||
                           (controller == "/usr/local/bin/command-os-session" &&
                            library == "/usr/lib/command-os/omarchy")) &&
                          !access("/usr/local/bin/command-os-session", X_OK) &&
                          !access("/usr/lib/command-os/omarchy/omarchy-session.lua", R_OK);
    if ((!staged && !original) || !display.starts_with(':') || display.size() < 2 || display.size() > 10 ||
        display.find_first_not_of("0123456789", 1) != std::string_view::npos ||
        signature.empty() ||
        signature.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") !=
            std::string_view::npos ||
        !owned_socket(runtime + "command-omarchy/X11-unix/X" + std::string(display.substr(1))) ||
        !owned_socket(runtime + "hypr/" + std::string(signature) + "/.socket.sock") ||
        access("/usr/bin/command-omarchy-session", X_OK) || access("/usr/bin/steam", X_OK))
        return {};
    Args args{"/usr/bin/command-omarchy-session", "--run", "/mnt/command-host/command-os-session",
              "switch", "steam"};
    if (stale)
        args.insert(args.begin(), {"/usr/bin/env", "-u", "COMMAND_OS_SESSION_BIN", "-u", "COMMAND_OMARCHY_LIB"});
    return args;
}

Session inspect(bool preview) {
    Session s;
    s.preview = preview;
    if (!preview && !supports_live_session(seat()))
        return s;
    s.kde = preview || desktop();
    const auto service = s.kde ? Omarchy::absent : omarchy_desktop();
    s.omarchy = service != Omarchy::absent;
    if (s.kde)
        s.work = preview ? Work::idle : work_state();
    for (int m = 0; m < 3; ++m)
        for (int r = 0; r < catalog[m].count; ++r) {
            const auto &app = catalog[m].apps[r];
            if (app.action == Action::close) {
                s.ready[m][r] = true;
            } else if (preview) {
                s.ready[m][r] = app.action != Action::studio && app.action != Action::game;
            } else if (s.kde && app.action != Action::omarchy) {
                auto route = resolve(app);
                s.ready[m][r] = !route.argv.empty();
                s.reason[m][r] = route.unavailable;
            }
        }
    if (!preview && s.kde) {
        s.ready[1][0] = switch_ready("omarchy");
        s.reason[1][0] = "The desktop switch service is not installed.";
        s.ready[2][0] = switch_ready("gaming");
        s.reason[2][0] = "Gaming Mode is not installed.";
    }
    if (s.omarchy) {
        // The KDE-specific launchers cannot run on the Omarchy display.
        for (int m = 0; m < 3; ++m)
            for (int r = 0; r < catalog[m].count; ++r) {
                s.ready[m][r] = false;
                s.reason[m][r] = "Switch to KDE Plasma to open this.";
            }
        s.ready[0][0] = service == Omarchy::console && switch_ready("kde");
        s.reason[0][0] = "The desktop switch service is not installed.";
        s.ready[1][0] = true;
        s.ready[2][1] = !omarchy_steam(service).empty();
        s.reason[2][1] = "Steam workspace unavailable. Check the Omarchy session.";
        s.ready[2][0] = service == Omarchy::console && switch_ready("gaming");
        s.reason[2][0] = "Gaming Mode is not installed.";
    }
    return s;
}

static pid_t spawn(Args args) {
    if (args.empty() || args[0].empty() || args[0][0] != '/')
        return -1;
    auto argv = arguments(args);
    pid_t pid = -1;
    return posix_spawn(&pid, argv[0], nullptr, nullptr, argv.data(), environ) == 0 ? pid : -1;
}

bool wait_for_game(pid_t child) {
    if (child <= 1)
        return false;
    int status;
    pid_t result;
    do {
        result = waitpid(child, &status, 0);
    } while (result == -1 && errno == EINTR);
    return result == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

// Optional: pause unneeded desktop background work while the game runs
// (../quiet). Its watcher also resumes it if this launcher dies first.
static void quiet(const char *verb, pid_t game) {
    auto path = tool("command-game-quiet");
    if (!path.empty())
        query({path, verb, std::string_view(verb) == "start" ? "--watch" : "--holder", std::to_string(game)});
}

static bool is_game(Action a) {
    return a == Action::game || a == Action::steam || a == Action::planetary;
}

// The original Intel Omarchy seat runs an older controller outside the
// launcher. Check here as well, before it can move to the Steam workspace.
static std::string steam_preflight() {
    if (!seat().intel())
        return {};
    if (auto proc = opendir("/proc")) {
        bool running = false;
        while (auto entry = readdir(proc)) {
            std::string name = entry->d_name;
            if (name.find_first_not_of("0123456789") != std::string::npos)
                continue;
            std::string path = "/proc/" + name, comm;
            struct stat st{};
            if (!stat(path.c_str(), &st) && st.st_uid == getuid() &&
                std::getline(std::ifstream(path + "/comm"), comm) && comm == "steam") {
                running = true;
                break;
            }
        }
        closedir(proc);
        if (running)
            return {};
    }
    auto check = tool("command-steam-check");
    if (check.empty()) {
        check = "/home/deck/.local/bin/command-steam-check";
        struct stat st{};
        if (env("HOME") != "/home/deck" || getuid() != 1000 || geteuid() != getuid() ||
            lstat(check.c_str(), &st) || !S_ISREG(st.st_mode) || st.st_uid != getuid() ||
            (st.st_mode & 0022) || access(check.c_str(), X_OK))
            return "Steam storage checker unavailable. Check the desktop installation.";
    }
    if (!wait_for_game(spawn({check, "client"})))
        return "Check the Steam profile, available storage and memory before launch.";
    return {};
}

std::string play(const Entry &app, Work expected) {
    if (!is_game(app.action) || (expected != Work::idle && expected != Work::running) || !desktop() ||
        work_state() != expected)
        return "Desktop or Work changed. Check the session before playing.";
    auto route = resolve(app);
    if (route.argv.empty())
        return route.unavailable.empty() ? "The game launcher is unavailable." : route.unavailable;
    if (app.action == Action::steam) {
        if (auto issue = steam_preflight(); !issue.empty())
            return issue;
        // KWin uses the stock graphics stack. Scope both Command driver
        // architectures to its Steam child when the Intel runtime is present.
        constexpr auto wrapper = "/run/command-os/bin/command-os-graphics";
        if (seat().intel() && !access(wrapper, X_OK))
            route.argv.insert(route.argv.begin(), {wrapper, "--"});
    }
    auto game = spawn(play_command(app.action, route.argv, tool("command-play")));
    if (game < 0)
        return "The game launcher could not open.";
    std::fprintf(stderr, "Command Modes Play child %d started\n", int(game));
    quiet("start", game);
    bool ok = wait_for_game(game);
    quiet("stop", game);
    std::fprintf(stderr, "Command Modes Play child %d returned %s\n", int(game),
                 ok ? "clean" : "error");
    return ok ? "" : "Play ended with an error. Check the game launcher.";
}

void Children::reap() {
    std::erase_if(windows, [&](pid_t child) {
        int status;
        auto result = waitpid(child, &status, WNOHANG);
        if (result != child && !(result == -1 && errno == ECHILD))
            return false;
        if (child == assistant)
            assistant = -1;
        return true;
    });
}

std::string Children::open(const Entry &app) {
    reap();
    if (app.action == Action::steam) {
        auto args = omarchy_steam(omarchy_desktop());
        if (args.empty())
            return "Steam workspace unavailable. Check the Omarchy session.";
        if (auto issue = steam_preflight(); !issue.empty())
            return issue;
        return wait_for_game(spawn(args)) ? "" : "Could not open the Steam workspace.";
    }
    if (app.action == Action::gaming) {
        // Gaming Mode takes tty2; this desktop keeps running on tty1 and comes back.
        if ((!desktop() && omarchy_desktop() != Omarchy::console) || !switch_ready("gaming"))
            return "The desktop changed. Check the screen before switching.";
        auto child = spawn({"/usr/bin/systemctl", "start", "--no-block", switch_unit("gaming")});
        return wait_for_game(child) ? "" : "Could not open Gaming Mode. Check the switch service.";
    }
    if (switches(app.action)) {
        // Only from the other desktop. The switch unit stops this desktop, so do not wait on it.
        const bool to_omarchy = app.action == Action::omarchy;
        if ((to_omarchy ? !desktop() : omarchy_desktop() != Omarchy::console) ||
            !switch_ready(to_omarchy ? "omarchy" : "kde"))
            return "The desktop changed. Check the screen before switching.";
        auto child = spawn({"/usr/bin/systemctl", "start", "--no-block",
                            switch_unit(to_omarchy ? "omarchy" : "kde")});
        return wait_for_game(child) ? "" : "Could not switch desktops. Check the switch service.";
    }
    if (is_game(app.action) || !desktop())
        return "KDE session changed. Check the active desktop.";
    if (app.action == Action::assistant && assistant > 0)
        return "An assistant window is already open. Switch to it in KDE.";
    auto route = resolve(app, true);
    if (route.argv.empty())
        return route.unavailable.empty() ? "App unavailable." : route.unavailable;
    auto child = spawn(route.argv);
    if (child < 0)
        return "The app could not open. Check the installed launcher.";
    windows.push_back(child);
    if (app.action == Action::assistant)
        assistant = child;
    return {};
}
} // namespace modes
