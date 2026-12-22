// Compile for the builder. Run inside the disposable filesystem in LINUX-SEAT.md.
#include <sys/socket.h>
#include <sys/prctl.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace std::string_literals;
using Args = std::vector<std::string>;

static void require(bool ok, const std::string &message) {
    if (!ok)
        throw std::runtime_error(message);
}

static int mock(const Args &args) {
    const auto tool = fs::path(args.at(0)).filename();
    if (tool == "command-steam-check" && args.at(1) == "client") {
        return fs::exists("/run/no-steam-space") ? 1 : 0;
    } else if (tool == "hyprctl" && args == Args{"/usr/bin/hyprctl", "-j", "activeworkspace"}) {
        std::cout << "{\"id\":1}\n";
    } else if (tool == "hyprctl" && args == Args{"/usr/bin/hyprctl", "dispatch",
               "hl.dsp.focus({ workspace = \"name:steam\" })"}) {
        std::cout << "workspace focused\n";
    } else if (tool == "systemd-run" && args.size() > 3 && args[args.size()-2] == "/usr/bin/steam") {
        for (auto flag : {"--setenv=LD_LIBRARY_PATH=/opt/command-os/graphics/lib:/opt/command-os/graphics/lib32",
                          "--setenv=GBM_BACKENDS_PATH=/opt/command-os/graphics/lib/gbm:/opt/command-os/graphics/lib32/gbm",
                          "--setenv=LIBGL_DRIVERS_PATH=/opt/command-os/graphics/lib/dri:/opt/command-os/graphics/lib32/dri:/usr/lib32/dri"})
            require(std::count(args.begin(), args.end(), flag) == 1, "incorrect Intel graphics paths");
        if (args.back() == "-gamepadui")
            require(args[args.size()-4] == "/run/command-os/bin/command-steam-check" &&
                    args[args.size()-3] == "launch", "missing cold client guard");
        if (std::find(args.begin(), args.end(), "--unit=command-steam-800p") != args.end()) {
            auto has = [&](const Args &sequence) {
                return std::search(args.begin(), args.end(), sequence.begin(), sequence.end()) != args.end();
            };
            require(has({"--", "/run/command-os/bin/command-fan-max", "--", "/usr/bin/bwrap"}) &&
                    has({"--setenv=COMMAND_FAN_METHOD=applesmc"}) &&
                    has({"--tmpfs", "/tmp", "--perms", "0700", "--dir", "/tmp/session"}) &&
                    has({"--unsetenv", "DISPLAY", "--unsetenv", "XAUTHORITY"}) &&
                    has({"--setenv", "WAYLAND_DISPLAY", "/run/user/1000/wayland-1"}) &&
                    has({"--setenv", "XDG_RUNTIME_DIR", "/tmp/session"}) &&
                    has({"--setenv", "PIPEWIRE_RUNTIME_DIR", "/run/user/1000"}) &&
                    has({"--setenv", "PULSE_SERVER", "unix:/run/user/1000/pulse/native"}) &&
                    has({"/usr/bin/gamescope", "--backend", "wayland", "-f", "-w", "1280", "-h", "800",
                         "-W", "1280", "-H", "800", "-r", "30", "--",
                         "/run/command-os/bin/command-steam-check", "launch", "/usr/bin/steam", "-gamepadui"}),
                    "wrong nested Steam route");
            std::cout << "nested ";
        }
        std::cout << "request " << args.back() << '\n';
    } else if (tool == "systemd-run") {
        Args expected{"/usr/bin/systemd-run", "--user", "--quiet", "--collect",
                             "--service-type=exec", "--unit=command-modes-omarchy",
                             "--setenv=XDG_SESSION_TYPE=wayland", "--setenv=XDG_CURRENT_DESKTOP=Hyprland",
                             "--setenv=SDL_VIDEODRIVER=wayland", "--setenv=WAYLAND_DISPLAY=wayland-1"};
        if (fs::exists("/run/bridge-ready")) {
            expected.insert(expected.end(), {"--setenv=DISPLAY=:1", "--setenv=HYPRLAND_INSTANCE_SIGNATURE=test_1"});
            if (!fs::exists("/run/legacy"))
                expected.insert(expected.end(), {"--setenv=COMMAND_OS_SESSION_BIN=/run/command-os/bin/command-os-session",
                    "--setenv=COMMAND_OMARCHY_LIB=/run/command-os/omarchy"});
        }
        expected.push_back("--");
        if (fs::exists("/run/bridge-ready") && !fs::exists("/run/legacy"))
            expected.insert(expected.end(), {"/run/command-os/bin/command-os-graphics", "--"});
        expected.push_back("/home/deck/.local/share/command-modes/current/command-modes");
        require(args == expected, "unexpected host invocation");
        std::cout << "host launcher requested\n";
    } else if (tool == "command-os-graphics") {
        require(args == Args{"/run/command-os/bin/command-os-graphics", "--", "/usr/bin/steam",
                             "steam://open/main"}, "wrong Intel KDE graphics wrapper");
        std::cout << "Intel Steam window with Command graphics\n";
    } else if (tool == "steam" || tool == "command-os-gpu-client") {
        const Args expected = std::getenv("HOME") == "/home/deck"s ?
            Args{"/usr/bin/steam", "steam://open/main"} :
            Args{"/usr/local/bin/command-os-gpu-client", "/usr/local/bin/command-os-steam", "steam://open/main"};
        require(args == expected, "wrong KDE Steam route");
        std::cout << "Steam window requested\n";
    } else if (tool == "command-omarchy-session" || tool == "command-os-session") {
        const bool intel = fs::exists("/run/bridge-ready");
        const Args expected = intel ? Args{"/usr/bin/command-omarchy-session", "--run",
            "/mnt/command-host/command-os-session", "switch", "steam"} :
            Args{"/usr/local/bin/command-os-session", "switch", "steam"};
        require(args == expected, "wrong Steam route");
        if (intel && fs::exists("/run/legacy"))
            require(!std::getenv("COMMAND_OS_SESSION_BIN") && !std::getenv("COMMAND_OMARCHY_LIB"),
                    "stale stage paths leaked into original callback");
        std::cout << "Steam workspace requested\n";
    } else if (tool == "loginctl" && args.at(1) == "show-seat") {
        std::cout << "3\n";
    } else if (tool == "loginctl" && args.at(1) == "show-session" && args.at(2) == "3") {
        std::cout << "Active=yes\nUser=1000\nVTNr=1\nType=wayland\nSeat=seat0\nLockedHint="
                  << (fs::exists("/run/locked") ? "yes" : "no") << '\n';
    } else if (args == Args{"/usr/bin/systemctl", "is-active", "--quiet", "command-cooling.service"}) {
        return fs::exists("/run/cooling-active") ? 0 : 3;
    } else if (tool == "systemctl" && args.at(1) == "show") {
        const auto &unit = args.at(2);
        if (fs::exists("/run/missing-" + unit))
            std::cout << "LoadState=not-found\n";
        else if (unit == "command-kde-inner.service")
            std::cout << "LoadState=loaded\nActiveState=inactive\nSubState=dead\nMainPID=0\n";
        else if (unit == "command-seat.service" && fs::exists("/run/managed-seat")) {
            std::string command;
            std::getline(std::ifstream("/run/managed-seat"), command);
            std::cout << "LoadState=loaded\nActiveState=active\nSubState=running\nMainPID=55\n"
                      << "ExecStart={ path=/usr/bin/dbus-run-session ; argv[]=" << command << " ; }\n";
        } else if (unit == "command-seat.service" && fs::exists("/run/legacy"))
            std::cout << "LoadState=loaded\nActiveState=active\nSubState=running\nMainPID=55\n"
                      << "ExecStart={ path=/usr/bin/dbus-run-session ; argv[]=/usr/bin/dbus-run-session -- /usr/bin/command-omarchy-session ; }\n";
        else
            std::cout << "LoadState=loaded\nActiveState=active\nSubState=running\nMainPID=55\n";
    } else {
        throw std::runtime_error("unexpected command " + args.at(0));
    }
    return 0;
}

static std::string run(Args args, int expected) {
    int pipefd[2];
    require(pipe(pipefd) == 0, "pipe");
    auto pid = fork();
    require(pid >= 0, "fork");
    if (!pid) {
        close(pipefd[0]);
        if (dup2(pipefd[1], STDOUT_FILENO) < 0)
            _exit(126);
        close(pipefd[1]);
        std::vector<char *> argv;
        for (auto &s : args)
            argv.push_back(s.data());
        argv.push_back(nullptr);
        execv(argv.front(), argv.data());
        _exit(127);
    }
    close(pipefd[1]);
    std::string result;
    char buf[1024];
    for (ssize_t n; (n = read(pipefd[0], buf, sizeof buf)) > 0;)
        result.append(buf, n);
    close(pipefd[0]);
    int status;
    require(waitpid(pid, &status, 0) == pid, "wait for " + args.back());
    require(WIFEXITED(status) && WEXITSTATUS(status) == expected,
            "unexpected status for " + args.back() + " expected " + std::to_string(expected) +
            " got " + std::to_string(WIFEXITED(status) ? WEXITSTATUS(status) : -1) + " " + result);
    return result;
}

static int endpoint(const fs::path &path, int type = SOCK_STREAM) {
    fs::create_directories(path.parent_path());
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    require(path.string().size() < sizeof addr.sun_path, "test path");
    std::strcpy(addr.sun_path, path.c_str());
    int fd = socket(AF_UNIX, type | SOCK_CLOEXEC, 0);
    require(fd >= 0 && !bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) && !listen(fd, 32),
            "test endpoint");
    return fd;
}

static void check_steam(bool intel, const Args &launcher) {
    Args dispatch = launcher;
    dispatch.back() = "--seat-steam";
    dispatch[dispatch.size() - 2] = intel ? "/test/amd64/tests" : "/test/arm64/tests";
    auto check = [&](bool ready) {
        auto result = run(launcher, 0);
        require(result.find("Play/Steam library available="s + (ready ? "1" : "0")) != std::string::npos, result);
        require(run(dispatch, ready ? 0 : 78) == (ready ? "Steam workspace requested\n" : ""), "Steam dispatch");
    };
    check(false);
    const auto runtime = "/run/user/1000/"s;
    if (intel) {
        const Args host{"/usr/bin/qemu-x86_64", "/test/amd64/command-os-session", "launch", "modes"};
        const auto x = runtime + "command-omarchy/X11-unix/X1";
        const auto hypr = runtime + "hypr/test_1/.socket.sock";
        int xfd = endpoint(x), hfd = endpoint(hypr);
        fs::create_directory_symlink(fs::path(x).parent_path(), "/tmp/.X11-unix");
        setenv("DISPLAY", ":1.0", 1);
        setenv("HYPRLAND_INSTANCE_SIGNATURE", "invalid/path", 1);
        require(run(host, 0) == "host launcher requested\n", "invalid instance fallback");
        setenv("HYPRLAND_INSTANCE_SIGNATURE", "test_1", 1);
        std::ofstream{"/run/bridge-ready"};
        fs::create_directories("/run/command-os/omarchy");
        std::ofstream{"/run/command-os/omarchy/omarchy-session.lua"};
        fs::create_directories("/run/command-os/lib");
        fs::create_symlink("/usr/bin/steam", "/run/command-os/lib/command-desktop-ready");
        fs::create_symlink("/usr/bin/steam", "/run/command-os/bin/command-os-session");
        fs::create_symlink("/usr/bin/steam", "/run/command-os/bin/command-os-graphics");
        require(run(host, 0) == "host launcher requested\n", "display forwarding");
        const Args gaming{host[0], host[1], "switch", "gaming"};
        const Args library{host[0], host[1], "switch", "steam"};
        const Args nested{host[0], host[1], "switch", "gaming-800p"};
        require(run(nested, 1).empty(), "missing cooling must not switch workspace");
        fs::create_symlink("/usr/bin/steam", "/run/command-os/bin/command-fan-max");
        std::ofstream{"/run/command-cooling.request"};
        require(run(nested, 1).empty(), "stale cooling file must not switch workspace");
        std::ofstream{"/run/cooling-active"};
        fs::create_symlink("/test/seat-check", "/run/command-os/bin/command-steam-check");
        std::ofstream{"/run/no-steam-space"};
        require(run(nested, 1).empty() && run(library, 1).empty(), "low storage must preserve workspace");
        fs::remove("/run/no-steam-space");
        require(run(nested, 0) == "workspace focused\nnested request -gamepadui\n", "nested Big Picture");
        require(run(gaming, 0) == "workspace focused\nrequest -gamepadui\n", "cold Big Picture");
        require(!prctl(PR_SET_NAME, "steam"), "mock running Steam");
        std::ofstream{"/run/no-steam-space"};
        require(run(nested, 1).empty(), "do not take over a running client");
        require(run(gaming, 0) == "workspace focused\nrequest steam://open/bigpicture\n", "warm Big Picture");
        require(run(library, 0) == "workspace focused\nrequest steam://open/main\n", "warm library");
        require(!prctl(PR_SET_NAME, "seat-check"), "restore test process name");
        fs::remove("/run/no-steam-space");
        require(run(library, 0) == "workspace focused\nrequest steam://open/main\n", "cold library");
        setenv("DISPLAY", ":1", 1);
        setenv("COMMAND_OS_SESSION_BIN", "/run/command-os/bin/command-os-session", 1);
        setenv("COMMAND_OMARCHY_LIB", "/run/command-os/omarchy", 1);
        check(true);
        unsetenv("COMMAND_OS_SESSION_BIN");
        unsetenv("COMMAND_OMARCHY_LIB");
        check(false);
        std::ofstream{"/run/missing-command-omarchy-console.service"};
        run(launcher, 78);
        std::ofstream{"/run/legacy"};
        for (auto item:{"bin/command-steam-check","bin/command-fan-max","bin/command-os-graphics",
                        "bin/command-os-session","lib/command-desktop-ready","omarchy/omarchy-session.lua"})
            fs::remove("/run/command-os/"s + item);
        require(run(host, 0) == "host launcher requested\n", "original callback without staged runtime");
        require(run(nested, 1).empty(), "original seat has no 800p monitor");
        std::ofstream{"/run/no-steam-space"};
        require(run(dispatch, 78).empty(), "legacy Omarchy must guard the user launcher");
        require(!prctl(PR_SET_NAME, "steam"), "mock warm workspace");
        check(true);
        require(!prctl(PR_SET_NAME, "seat-check"), "restore process name");
        fs::remove("/run/no-steam-space");
        check(true);
        auto legacy = run(launcher, 0);
        require(legacy.find("Desktop/Switch to KDE Plasma available=0") != std::string::npos &&
                legacy.find("Play/Gaming Mode available=0") != std::string::npos, legacy);
        const std::string managed = "/usr/bin/dbus-run-session -- /usr/bin/command-omarchy-session --run /usr/bin/env "
            "LD_LIBRARY_PATH=/opt/command-os/desktop-mesa27-joint-v/lib64:/opt/command-os/desktop-mesa27-joint-v/lib32:/opt/command-os/graphics/lib:/opt/command-os/graphics/lib32 "
            "LIBGL_DRIVERS_PATH=/opt/command-os/desktop-mesa27-joint-v/lib64/dri:/opt/command-os/desktop-mesa27-joint-v/lib32/dri "
            "GBM_BACKENDS_PATH=/opt/command-os/desktop-mesa27-joint-v/lib64/gbm:/opt/command-os/desktop-mesa27-joint-v/lib32/gbm "
            "__EGL_VENDOR_LIBRARY_FILENAMES=/opt/command-os/desktop-mesa27-joint-v/egl.json __GLX_VENDOR_LIBRARY_NAME=mesa "
            "VK_DRIVER_FILES=/opt/command-os/desktop-mesa27-joint-v/hasvk.json VK_ICD_FILENAMES=/opt/command-os/desktop-mesa27-joint-v/hasvk.json "
            "/usr/bin/start-hyprland -- --config /mnt/command-omarchy/omarchy-session.lua";
        std::ofstream("/run/managed-seat") << managed << " extra";
        run(launcher, 78);
        std::ofstream("/run/managed-seat") << managed;
        check(true);
        require(run(launcher,0)==legacy,"managed seat changed original availability");
        setenv("COMMAND_OS_SESSION_BIN", "/run/command-os/bin/command-os-session", 1);
        setenv("COMMAND_OMARCHY_LIB", "/run/command-os/omarchy", 1);
        check(false);
        fs::remove("/run/command-os/omarchy");
        check(true);
        setenv("COMMAND_OMARCHY_LIB", "/tmp/unexpected", 1);
        check(false);
        unsetenv("COMMAND_OS_SESSION_BIN");
        unsetenv("COMMAND_OMARCHY_LIB");
        fs::remove(hypr);
        check(false);
        close(xfd);
        close(hfd);
    } else {
        const auto path = runtime + "command-os/session.sock";
        int fd = endpoint(path, SOCK_SEQPACKET);
        check(true);
        close(fd);
        fs::remove(path);
        check(false);
    }
}

static void check_seat(bool intel, bool kde, const Args &launcher) {
    const auto runtime = kde ? "/run/command-kde"s : "/run/user/1000"s;
    const auto display = kde ? "kde02" : "wayland-1";
    fs::create_directories(runtime + "/command-omarchy");
    setenv("XDG_RUNTIME_DIR", runtime.c_str(), 1);
    setenv("HOME", intel ? "/home/deck" : "/home/steamos", 1);
    setenv("XDG_SESSION_TYPE", "wayland", 1);
    setenv("XDG_CURRENT_DESKTOP", kde ? "KDE" : "Hyprland", 1);
    setenv("WAYLAND_DISPLAY", display, 1);
    setenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/run/fixture", 1);
    run(launcher, 78);
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    const auto path = runtime + "/" + display;
    require(path.size() < sizeof addr.sun_path, "socket path");
    std::strcpy(addr.sun_path, path.c_str());
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    require(fd >= 0 && !bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr), "bind socket");
    run(launcher, 78); // The path exists, but no compositor is listening.
    // Each availability and dispatch check opens a new connection. The fake
    // compositor has no event loop to drain them during the layout tests.
    require(!listen(fd, 128), "listen");
    auto available = run(launcher, 0);
    const auto switch_row = kde ? "Work/Switch to Omarchy"s : "Desktop/Switch to KDE Plasma"s;
    require(available.find(switch_row + " available=1") != std::string::npos &&
            available.find("Play/Gaming Mode available=1") != std::string::npos, available);
    if (kde) {
        require(available.find("Play/Steam in a window available=1") != std::string::npos, available);
        auto dispatch = launcher;
        dispatch.back() = "--seat-steam";
        dispatch[dispatch.size() - 2] = intel ? "/test/amd64/tests" : "/test/arm64/tests";
        if (intel) {
            require(run(dispatch, 78).empty(), "missing Steam checker");
            fs::path user = "/home/deck/.local/bin/command-steam-check";
            fs::create_directories(user.parent_path());
            fs::copy_file("/test/seat-check", user);
            fs::permissions(user, fs::perms::owner_all | fs::perms::group_write);
            require(run(dispatch, 78).empty(), "writable Steam checker");
            fs::permissions(user, fs::perms::owner_all);
            std::ofstream{"/run/no-steam-space"};
            require(run(dispatch, 78).empty(), "KDE must guard the user launcher");
            fs::remove("/run/no-steam-space");
        }
        require(run(dispatch, 0) == "Steam window requested\n", "KDE Steam dispatch");
        if (intel) {
            const auto wrapper = "/run/command-os/bin/command-os-graphics";
            fs::create_symlink("/test/seat-check", wrapper);
            require(run(dispatch, 0) == "Intel Steam window with Command graphics\n", "KDE packaged Steam");
            fs::remove(wrapper);
        }
    }
    const auto missing = "/run/missing-command-gaming@steam.service";
    std::ofstream{missing};
    const auto partial = run(launcher, 0);
    require(partial.find("Play/Gaming Mode available=0") != std::string::npos &&
            partial.find(switch_row + " available=1") != std::string::npos, partial);
    fs::remove(missing);
    const auto target = "/run/missing-"s + (kde ? "command-omarchy-console.service" :
                                          intel ? "command-seat.service" : "command-kde-console.service");
    std::ofstream{target};
    const auto no_desktop = run(launcher, 0);
    require(no_desktop.find(switch_row + " available=0") != std::string::npos, no_desktop);
    fs::remove(target);
    setenv("HOME", intel ? "/home/steamos" : "/home/deck", 1);
    run(launcher, 78);
    setenv("HOME", intel ? "/home/deck" : "/home/steamos", 1);
    std::ofstream{"/run/locked"};
    run(launcher, 78);
    fs::remove("/run/locked");
    if (intel && !kde)
        require(run({"/usr/bin/qemu-x86_64", "/test/amd64/command-os-session", "launch", "modes"}, 0)
                    == "host launcher requested\n", "Omarchy controller");
    if (!kde)
        check_steam(intel, launcher);
    close(fd);
    run(launcher, 78); // The old path survived a full desktop switch.
    fs::remove(path);
    std::cout << (intel ? "Intel " : "Pi ") << (kde ? "KDE" : "Omarchy") << " fixture passed\n";
}

int main(int argc, char **argv) try {
    if (fs::path(argv[0]).filename() != "seat-check")
        return mock({argv, argv + argc});
    require(getuid() == 1000 && fs::exists("/test/seat-check") &&
            fs::equivalent("/test/seat-check", "/usr/bin/systemctl") && !fs::exists("/run/systemd"),
            "use the private test root");
    for (const bool intel : {false, true}) {
        fs::create_directories("/sys/class/dmi/id");
        std::ofstream("/sys/class/dmi/id/product_name") << (intel ? "MacBookPro11,1" : "fixture") << '\n';
        const auto lib = intel ? "/test/amd64/usr/lib/x86_64-linux-gnu"s : "/test/arm64/usr/lib/aarch64-linux-gnu"s;
        Args launcher;
        if (intel)
            launcher = {"/usr/bin/qemu-x86_64", lib + "/ld-linux-x86-64.so.2"};
        else
            launcher = {"/lib/ld-linux-aarch64.so.1"};
        launcher.insert(launcher.end(), {"--library-path", lib + ":" + lib + "/pulseaudio",
                         intel ? "/test/amd64/command-modes" : "/test/arm64/command-modes", "--check-desktop"});
        for (const bool kde : {true, false})
            check_seat(intel, kde, launcher);
    }
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
