// Wait for the compositor to confirm an idle seat. No keyboard or pointer data.
// Generate idle-client.h and the protocol object with wayland-scanner.
#include "idle-client.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

struct Desktop {
    wl_seat *seat = nullptr;
    ext_idle_notifier_v1 *notifier = nullptr;
    bool changed = false;
};

static void add(void *data, wl_registry *registry, uint32_t name, const char *type, uint32_t) {
    auto &d = *static_cast<Desktop *>(data);
    if (std::strcmp(type, wl_seat_interface.name) == 0) {
        if (d.seat)
            d.changed = true;
        else
            d.seat = static_cast<wl_seat *>(wl_registry_bind(registry, name, &wl_seat_interface, 1));
    } else if (std::strcmp(type, ext_idle_notifier_v1_interface.name) == 0 && !d.notifier) {
        d.notifier = static_cast<ext_idle_notifier_v1 *>(
            wl_registry_bind(registry, name, &ext_idle_notifier_v1_interface, 1));
    }
}

static void removed(void *data, wl_registry *, uint32_t) {
    static_cast<Desktop *>(data)->changed = true;
}

// The caller supplies the active user's Hyprland IPC socket and the compositor
// PID reported by the seat controller. Never print client titles or other data.
static bool no_clients(const char *path, const char *pid) {
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (std::strlen(path) >= sizeof address.sun_path)
        return false;
    std::strcpy(address.sun_path, path);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0 || connect(fd, reinterpret_cast<sockaddr *>(&address), sizeof address))
        return false;
    ucred peer{};
    socklen_t size = sizeof peer;
    char expected[32]{};
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &size) || size != sizeof peer ||
        peer.uid != getuid() || peer.pid <= 1)
        return false;
    std::snprintf(expected, sizeof expected, "%d", int(peer.pid));
    constexpr char request[] = "j/clients";
    if (std::strcmp(pid, expected) || send(fd, request, sizeof request - 1, MSG_NOSIGNAL) !=
                                        static_cast<ssize_t>(sizeof request - 1))
        return false;
    int index = 0;
    for (;;) {
        char c;
        auto n = read(fd, &c, 1);
        if (!n)
            break;
        if (n < 0)
            return false;
        if (c == ' ' || c == '\n' || c == '\t' || c == '\r')
            continue;
        if (index >= 2 || c != "[]"[index++])
            return false;
    }
    close(fd);
    return index == 2;
}

// For a supervised test, wait for an idle -> resumed transition first.
// An idle event alone gives no upper bound on time since activity.
static bool observe(wl_display *display, Desktop &d, bool await_resume, uint32_t idle_ms) {
    using namespace std::chrono;
    struct Phase {
        bool idle = false, resumed = false, invalid = false;
    } phase;
    constexpr ext_idle_notification_v1_listener events{
        [](void *p, ext_idle_notification_v1 *) {
            auto &s = *static_cast<Phase *>(p);
            if (s.idle || s.resumed)
                s.invalid = true;
            s.idle = true;
        },
        [](void *p, ext_idle_notification_v1 *) {
            auto &s = *static_cast<Phase *>(p);
            if (!s.idle || s.resumed)
                s.invalid = true;
            s.resumed = true;
        }};
    auto note = ext_idle_notifier_v1_get_idle_notification(d.notifier, idle_ms, d.seat);
    if (!note || ext_idle_notification_v1_add_listener(note, &events, &phase) != 0)
        return false;
    if (wl_display_flush(display) < 0)
        return false;
    const auto start = steady_clock::now();
    const auto deadline = start + seconds(await_resume ? 30 : 15);
    while (!(await_resume ? phase.resumed : phase.idle) && !phase.invalid && !d.changed) {
        auto left = duration_cast<milliseconds>(deadline - steady_clock::now()).count();
        pollfd fd{wl_display_get_fd(display), POLLIN, 0};
        if (left <= 0 || poll(&fd, 1, static_cast<int>(left)) != 1 || fd.revents != POLLIN ||
            wl_display_dispatch(display) < 0)
            return false;
    }
    bool ready = wl_display_roundtrip(display) >= 0 && !phase.invalid && phase.idle &&
                 phase.resumed == await_resume && !d.changed && steady_clock::now() <= deadline;
    ext_idle_notification_v1_destroy(note);
    return ready;
}

int main(int argc, char **argv) {
    const bool fresh = argc > 1 && !std::strcmp(argv[1], "--fresh");
    if (fresh) {
        --argc;
        ++argv;
    }
    if (argc != 1 && argc != 3)
        return 64;
    Desktop d;
    auto display = wl_display_connect(nullptr);
    if (!display)
        return 1;
    auto registry = wl_display_get_registry(display);
    constexpr wl_registry_listener globals{add, removed};
    wl_registry_add_listener(registry, &globals, &d);
    if (wl_display_roundtrip(display) < 0 || !d.seat || !d.notifier || d.changed)
        return 2;
    if (fresh && !observe(display, d, true, 1000))
        return 4;
    auto start = std::chrono::steady_clock::now();
    // Leave room for IPC latency without counting it as idle time.
    const bool ready = observe(display, d, false, fresh ? 12250 : 12000);
    ext_idle_notifier_v1_destroy(d.notifier);
    wl_seat_destroy(d.seat);
    wl_registry_destroy(registry);
    wl_display_disconnect(display);
    if (!ready || (argc == 3 && !no_clients(argv[1], argv[2])))
        return 5;
    if (fresh) {
        const auto elapsed = std::chrono::steady_clock::now() - start;
        if (elapsed < std::chrono::seconds(12) || elapsed > std::chrono::seconds(16))
            return 6;
        std::puts("RECENT_RESUME_THEN_IDLE");
    }
    std::puts("IDLE seat confirmed by Wayland for at least 12 seconds");
}
