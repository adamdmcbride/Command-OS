// Linux Wayland fixture. Each child connects only to its private socketpair.
#include "idle-server.h"
#include <wayland-server.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace std::chrono_literals;
enum Case { normal, fresh, missing, ambiguous, out_of_order, duplicate, activity, early, stale };
static Case scenario;
static unsigned requests;

static void destroy(wl_client *, wl_resource *r) { wl_resource_destroy(r); }

static void watch(wl_client *c, wl_resource *, uint32_t id, uint32_t ms, wl_resource *) {
    static const struct ext_idle_notification_v1_interface handler{destroy};
    auto r = wl_resource_create(c, &ext_idle_notification_v1_interface, 1, id);
    if (!r || ms != (scenario == normal ? 12000u : requests ? 12250u : 1000u))
        std::abort();
    ++requests;
    wl_resource_set_implementation(r, &handler, nullptr, nullptr);
    if (scenario == out_of_order) {
        ext_idle_notification_v1_send_resumed(r);
        return;
    }
    if (scenario == fresh || scenario == normal)
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    ext_idle_notification_v1_send_idled(r);
    if (scenario == duplicate)
        ext_idle_notification_v1_send_idled(r);
    if ((ms == 1000 && scenario != stale) || scenario == activity)
        ext_idle_notification_v1_send_resumed(r);
}

static void notifier(wl_client *c, void *, uint32_t, uint32_t id) {
    static const auto handlers = [] {
        struct ext_idle_notifier_v1_interface h{};
        h.destroy = destroy;
        h.get_idle_notification = watch;
        return h;
    }();
    auto n = wl_resource_create(c, &ext_idle_notifier_v1_interface, 1, id);
    if (!n) std::abort();
    wl_resource_set_implementation(n, &handlers, nullptr, nullptr);
}

static void seat(wl_client *c, void *, uint32_t, uint32_t id) {
    if (!wl_resource_create(c, &wl_seat_interface, 1, id)) std::abort();
}

static int run(Case test, int expected, unsigned count, char **cmd) {
    scenario = test;
    int fds[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds)) return 1;
    auto pid = fork();
    if (pid < 0) return 1;
    if (!pid) {
        close(fds[0]);
        if (setenv("WAYLAND_SOCKET", std::to_string(fds[1]).c_str(), 1)) _exit(125);
        if (scenario == normal) {
            auto end = cmd;
            while (end[1]) ++end;
            *end = nullptr; // drop the trailing --fresh
        }
        execvp(cmd[0], cmd);
        _exit(127);
    }
    close(fds[1]);
    auto d = wl_display_create();
    if (!d || !wl_global_create(d, &ext_idle_notifier_v1_interface, 1, nullptr, notifier) ||
        (test != missing && !wl_global_create(d, &wl_seat_interface, 1, nullptr, seat)) ||
        (test == ambiguous && !wl_global_create(d, &wl_seat_interface, 1, nullptr, seat)) ||
        !wl_client_create(d, fds[0])) std::abort();
    auto end = std::chrono::steady_clock::now() + 36s;
    int status = 0;
    while (true) {
        auto done = waitpid(pid, &status, WNOHANG);
        if (done == pid) break;
        if (done < 0 || std::chrono::steady_clock::now() >= end ||
            wl_event_loop_dispatch(wl_display_get_event_loop(d), 50) < 0) {
            kill(pid, SIGKILL);
            waitpid(pid, nullptr, 0);
            return 1;
        }
        wl_display_flush_clients(d);
    }
    wl_display_destroy_clients(d);
    wl_display_destroy(d);
    bool ok = WIFEXITED(status) && WEXITSTATUS(status) == expected && requests == count;
    std::fprintf(stderr, "test=%d status=%d requests=%u %s\n", test, status, requests, ok ? "OK" : "FAIL");
    return ok ? 0 : 1;
}

int main(int argc, char **argv) {
    if (argc < 3 || std::string(argv[argc - 1]) != "--fresh") return 64;
    struct Trial { Case test; int code; unsigned count; };
    const Trial trials[] = {{normal,0,1}, {fresh,0,2}, {missing,2,0}, {ambiguous,2,0},
        {out_of_order,4,1}, {duplicate,4,1}, {activity,5,2}, {early,6,2}, {stale,4,1}};
    unsigned active = 0;
    for (auto t : trials) {
        auto pid = fork();
        if (pid < 0) return 1;
        if (!pid) _exit(run(t.test, t.code, t.count, argv + 1));
        ++active;
    }
    int result = 0;
    for (unsigned i = 0; i < active; ++i) {
        int status = 0;
        if (wait(&status) < 0 || status != 0) result = 1;
    }
    return result;
}
