#pragma once
#include "modes.hpp"
#include <charconv>
#include <map>
#include <string>
#include <sys/types.h>
#include <vector>

namespace modes {
using Fields = std::map<std::string, std::string>;
using Args = std::vector<std::string>;
inline constexpr char work_unit[] = "command-kde-inner.service";
inline constexpr char path_dropin[] =
    "/etc/systemd/system/command-kde-inner.path.d/60-command-modes.conf";
inline constexpr char service_dropin[] =
    "/etc/systemd/system/command-kde-inner.service.d/60-command-modes.conf";

inline bool on_demand(Fields path, Fields service) {
    return path["LoadState"] == "loaded" && path["ActiveState"] == "active" &&
           path["SubState"] == "waiting" && path["DropInPaths"] == path_dropin &&
           path["Unit"] == work_unit &&
           path["Paths"] == "/run/command-kde/command-work.request (PathChanged)" &&
           service["DropInPaths"] == service_dropin && service["RemainAfterExit"] == "no";
}

inline Fields properties(std::string_view output) {
    Fields fields;
    while (!output.empty()) {
        auto end = output.find('\n');
        auto line = output.substr(0, end);
        auto split = line.find('=');
        if (split == std::string_view::npos || split == 0 ||
            !fields.emplace(line.substr(0, split), line.substr(split + 1)).second)
            return {};
        if (end == std::string_view::npos)
            break;
        output.remove_prefix(end + 1);
    }
    return fields;
}

inline Work state(Fields f) {
    if (f["LoadState"] != "loaded")
        return Work::unknown;
    if (f["ActiveState"] == "inactive" && f["SubState"] == "dead" && f["MainPID"] == "0")
        return Work::idle;
    if (f["ActiveState"] == "active" && f["SubState"] == "running") {
        const auto &pid = f["MainPID"];
        int value = 0;
        auto end = pid.data() + pid.size();
        auto parsed = std::from_chars(pid.data(), end, value);
        if (parsed.ptr == end && parsed.ec == std::errc{} && value > 1)
            return Work::running;
    }
    // In particular, RemainAfterExit can leave an active but empty unit.
    return Work::busy;
}

// The desktop seat differs per machine. The Pi runs KDE as command-kde-console.service for
// steamos; the MacBookPro11,1 runs it as command-seat.service (its KDE drop-in) for deck, with the
// same runtime folder and socket. Omarchy is command-omarchy-console.service on both. Work
// (Omarchy nested in KDE, work_unit) is installed on the Pi only; without it Work counts as idle.
struct Seat {
    enum class Machine { pi5, macbookpro11 } machine;
    std::string_view home, kde_unit, kde_runtime, kde_socket, omarchy_unit;
    bool work;
    constexpr bool intel() const { return machine == Machine::macbookpro11; }
};
inline constexpr Seat pi_seat{Seat::Machine::pi5, "/home/steamos", "command-kde-console.service",
                              "/run/command-kde", "kde02", "command-omarchy-console.service", true};
inline constexpr Seat mac_seat{Seat::Machine::macbookpro11, "/home/deck", "command-seat.service",
                               "/run/command-kde", "kde02", "command-omarchy-console.service", false};
// product: /sys/class/dmi/id/product_name. Anything that is not the Mac is the Pi.
inline const Seat &seat_for(std::string_view product) {
    while (!product.empty() && (product.back() == '\n' || product.back() == ' '))
        product.remove_suffix(1);
    return product == "MacBookPro11,1" ? mac_seat : pi_seat;
}
const Seat &seat();
inline bool supports_live_session(const Seat &s) {
#if defined(__linux__) && defined(__aarch64__)
    return !s.intel();
#elif defined(__linux__) && defined(__x86_64__)
    return s.intel();
#else
    (void)s;
    return false;
#endif
}
// Command OS tools: /usr/local/bin on the Pi; on the Mac they come from the boot file under /run.
inline constexpr const char *tool_dirs[] = {"/usr/local/bin", "/run/command-os/bin"};

inline bool active_seat(Fields f) {
    return f["Active"] == "yes" && f["LockedHint"] == "no" && f["User"] == "1000" && f["VTNr"] == "1" &&
           f["Type"] == "wayland" && f["Seat"] == "seat0";
}

inline Args command(const Entry &app, const Seat &s) {
    if (app.action == Action::steam) {
        // KDE's window row uses the desktop client. The nested Gamescope
        // launcher forces fullscreen and -gamepadui even on a cold start.
        if (s.intel())
            return {"/usr/bin/steam", "steam://open/main"};
        return {"/usr/local/bin/command-os-gpu-client", "/usr/local/bin/command-os-steam", "steam://open/main"};
    }
    if (app.action == Action::planetary && s.intel())
        return {};
    if (!app.path || !*app.path)
        return {};
    if (app.action == Action::omarchy || app.action == Action::gaming)
        return {};
    return {app.path};
}

inline constexpr char command_play[] = "/usr/local/bin/command-play";
// A full-screen Play row runs through command-play when it is installed (play is its path,
// empty if not), which puts the game in Gaming Mode (or on the desktop if it is set to windowed).
inline Args play_command(Action a, Args route, const std::string &play) {
    if (route.empty() || play.empty() || !full_screen(a))
        return route;
    route.insert(route.begin(), {play, "--name", a == Action::game ? "command-game" : "game", "--"});
    return route;
}

bool signal_work(const char *directory);
Session inspect(bool preview);
bool wait_for_game(pid_t child);
struct Children {
    std::vector<pid_t> windows;
    pid_t assistant = -1;
    void reap();
    std::string open(const Entry &app);
};
// Wait only on the child we created. The game owns its own desktop locks.
std::string play(const Entry &app, Work expected);
} // namespace modes
