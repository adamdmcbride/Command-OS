// SPDX-License-Identifier: MIT
// A bounded Wayland status window, owned only by one visible test job.
#include "idle-inhibit-unstable-v1.h"
#include "xdg-shell.h"
#include <cairo/cairo.h>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <iostream>
#include <poll.h>
#include <stdexcept>
#include <string>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wayland-client.h>

using namespace std;
using Clock = chrono::steady_clock;
static volatile sig_atomic_t cancelled;
static void cancel(int) { cancelled = 1; }
static void require(bool ok, const char *why) {
  if (!ok)
    throw runtime_error(why);
}
struct Window {
  wl_display *d = nullptr;
  wl_registry *registry = nullptr;
  wl_compositor *compositor = nullptr;
  wl_shm *shm = nullptr;
  xdg_wm_base *wm = nullptr;
  zwp_idle_inhibit_manager_v1 *manager = nullptr;
  wl_surface *surface = nullptr;
  xdg_surface *xdg = nullptr;
  xdg_toplevel *top = nullptr;
  wl_buffer *pixels = nullptr;
  wl_callback *frame = nullptr;
  zwp_idle_inhibitor_v1 *inhibitor = nullptr;
  bool configured = false, shown = false;
  static constexpr int w = 452, h = 128;

  static void global(void *obj, wl_registry *r, uint32_t name, const char *key,
                     uint32_t) {
    auto &a = *static_cast<Window *>(obj);
    if (!strcmp(key, "wl_compositor"))
      a.compositor = static_cast<wl_compositor *>(
          wl_registry_bind(r, name, &wl_compositor_interface, 1));
    if (!strcmp(key, "wl_shm"))
      a.shm = static_cast<wl_shm *>(
          wl_registry_bind(r, name, &wl_shm_interface, 1));
    if (!strcmp(key, "xdg_wm_base"))
      a.wm = static_cast<xdg_wm_base *>(
          wl_registry_bind(r, name, &xdg_wm_base_interface, 1));
    if (!strcmp(key, "zwp_idle_inhibit_manager_v1"))
      a.manager = static_cast<zwp_idle_inhibit_manager_v1 *>(
          wl_registry_bind(r, name, &zwp_idle_inhibit_manager_v1_interface, 1));
  }
  static void configure(void *arg, xdg_surface *obj, uint32_t serial) {
    xdg_surface_ack_configure(obj, serial);
    auto &a = *static_cast<Window *>(arg);
    if (!a.configured) {
      a.configured = true;
      static const wl_callback_listener listener{
          [](void *p, wl_callback *cb, uint32_t) {
            auto &app = *static_cast<Window *>(p);
            wl_callback_destroy(cb);
            app.frame = nullptr;
            app.shown = true;
          }};
      a.frame = wl_surface_frame(a.surface);
      wl_callback_add_listener(a.frame, &listener, &a);
      wl_surface_attach(a.surface, a.pixels, 0, 0);
      wl_surface_damage(a.surface, 0, 0, w, h);
    }
    wl_surface_commit(a.surface);
  }

  void paint(const string &bits) {
    constexpr int stride = w * 4, len = stride * h;
    int fd = memfd_create("Iris test status", MFD_CLOEXEC);
    require(fd >= 0 && ftruncate(fd, len) == 0, "window storage");
    auto *data = static_cast<unsigned char *>(
        mmap(nullptr, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0));
    require(data != MAP_FAILED, "window mapping");
    auto *backing = cairo_image_surface_create_for_data(
        data, CAIRO_FORMAT_RGB24, w, h, stride);
    auto *c = cairo_create(backing);
    cairo_set_source_rgb(c, 0.055, 0.078, 0.11);
    cairo_paint(c);
    cairo_set_source_rgb(c, 0.34, 0.88, 0.74);
    cairo_rectangle(c, 0, 0, 5, h);
    cairo_fill(c);
    auto label = [&](double y, double size, const string &title, bool bold) {
      cairo_select_font_face(c, "sans-serif", CAIRO_FONT_SLANT_NORMAL,
                             bold ? CAIRO_FONT_WEIGHT_BOLD
                                  : CAIRO_FONT_WEIGHT_NORMAL);
      cairo_set_font_size(c, size);
      cairo_move_to(c, 24, y);
      cairo_show_text(c, title.c_str());
    };
    label(29, 13, "COMMAND OS    /    IRIS 5100", true);
    cairo_set_source_rgb(c, 0.98, 0.99, 1);
    label(59, 21, "Testing " + bits + "-bit Direct3D", true);
    cairo_set_source_rgb(c, 0.79, 0.84, 0.90);
    label(86, 14, "The display stays awake during this test.", false);
    label(108, 14, "Close this window to stop. Limit 130 seconds.", false);
    require(cairo_status(c) == CAIRO_STATUS_SUCCESS, "drawing failed");
    cairo_destroy(c);
    cairo_surface_destroy(backing);
    munmap(data, len);
    auto *pool = wl_shm_create_pool(shm, fd, len);
    close(fd);
    require(pool, "shared memory pool");
    pixels = wl_shm_pool_create_buffer(pool, 0, w, h, stride,
                                       WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    require(pixels, "shared memory buffer");
  }
  void pump() {
    require(wl_display_dispatch_pending(d) >= 0, "dispatch");
    int rc = wl_display_flush(d);
    require(rc >= 0 || errno == EAGAIN, "flush");
    pollfd event{wl_display_get_fd(d), short(POLLIN | (rc < 0 ? POLLOUT : 0)),
                 0};
    rc = poll(&event, 1, 75);
    require(rc >= 0 || errno == EINTR, "poll");
    require(!(event.revents & (POLLHUP | POLLERR | POLLNVAL)),
            "display disconnected");
    if (event.revents & POLLIN)
      require(wl_display_dispatch(d) >= 0, "dispatch failed");
  }
  void open(const string &bits) {
    static const wl_registry_listener globals{
        global, [](void *, wl_registry *, uint32_t) {}};
    static const xdg_wm_base_listener ping{
        [](void *, xdg_wm_base *p, uint32_t s) { xdg_wm_base_pong(p, s); }};
    static const xdg_surface_listener configuredListener{configure};
    static const auto topListener = []() {
      xdg_toplevel_listener l{};
      l.configure = [](void *, xdg_toplevel *, int32_t, int32_t, wl_array *) {};
      l.close = [](void *, xdg_toplevel *) { cancelled = 1; };
      return l;
    }();
    d = wl_display_connect(nullptr);
    require(d, "connect Wayland");
    registry = wl_display_get_registry(d);
    require(registry && !wl_registry_add_listener(registry, &globals, this),
            "registry");
    require(wl_display_roundtrip(d) >= 0 && compositor && shm && wm,
            "desktop protocols");
    require(manager, "no surface idle protocol");
    xdg_wm_base_add_listener(wm, &ping, this);
    paint(bits);
    surface = wl_compositor_create_surface(compositor);
    require(surface, "surface");
    xdg = xdg_wm_base_get_xdg_surface(wm, surface);
    require(xdg, "xdg surface");
    xdg_surface_add_listener(xdg, &configuredListener, this);
    top = xdg_surface_get_toplevel(xdg);
    require(top, "toplevel");
    xdg_toplevel_add_listener(top, &topListener, this);
    xdg_toplevel_set_title(top, "Command OS graphics test");
    xdg_toplevel_set_app_id(top, "org.commandos.IrisTest");
    xdg_toplevel_set_min_size(top, w, h);
    xdg_toplevel_set_max_size(top, w, h);
    wl_surface_commit(surface);
    auto limit = Clock::now() + chrono::seconds(5);
    while (!shown && !cancelled && Clock::now() < limit)
      pump();
    require(!cancelled && shown, "status window unavailable");
    inhibitor = zwp_idle_inhibit_manager_v1_create_inhibitor(manager, surface);
    require(inhibitor && wl_display_roundtrip(d) >= 0 && !cancelled,
            "inhibitor request failed");
    cout << "test-window visible=1 requested=1 bits=" << bits << endl;
  }
  ~Window() {
    if (inhibitor)
      zwp_idle_inhibitor_v1_destroy(inhibitor);
    if (frame)
      wl_callback_destroy(frame);
    if (top)
      xdg_toplevel_destroy(top);
    if (xdg)
      xdg_surface_destroy(xdg);
    if (surface)
      wl_surface_destroy(surface);
    if (pixels)
      wl_buffer_destroy(pixels);
    if (manager)
      zwp_idle_inhibit_manager_v1_destroy(manager);
    if (wm)
      xdg_wm_base_destroy(wm);
    if (shm)
      wl_shm_destroy(shm);
    if (compositor)
      wl_compositor_destroy(compositor);
    if (registry)
      wl_registry_destroy(registry);
    if (d) {
      wl_display_flush(d);
      wl_display_disconnect(d);
    }
    if (inhibitor)
      cout << "test-window released=1" << endl;
  }
};
struct Job {
  pid_t pid = -1;
  ~Job() {
    if (pid <= 1)
      return;
    kill(-pid, SIGTERM);
    usleep(200000);
    kill(-pid, SIGKILL);
    while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
    }
  }
};

int main(int argc, char **argv) try {
  require(argc >= 3 && (string(argv[1]) == "32" || string(argv[1]) == "64"),
          "usage: window 32|64 program [args]");
  require(geteuid() != 0, "run as normal user");
  signal(SIGPIPE, SIG_IGN);
  signal(SIGTERM, cancel);
  signal(SIGHUP, cancel);
  signal(SIGINT, cancel);
  auto start = Clock::now();
  Window window;
  alarm(8);
  window.open(argv[1]);
  alarm(0);
  Job job;
  const pid_t parent = getpid();
  job.pid = fork();
  require(job.pid >= 0, "fork");
  if (!job.pid) {
    if (setpgid(0, 0) || prctl(PR_SET_PDEATHSIG, SIGTERM) ||
        getppid() != parent)
      _exit(126);
    signal(SIGPIPE, SIG_DFL);
    unsetenv("WAYLAND_DISPLAY");
    unsetenv("WAYLAND_SOCKET");
    unsetenv("XDG_RUNTIME_DIR");
    execvp(argv[2], argv + 2);
    _exit(127);
  }
  if (setpgid(job.pid, job.pid) < 0)
    require(errno == EACCES || errno == ESRCH, "group");
  while (!cancelled && Clock::now() - start < chrono::seconds(130)) {
    int status = 0;
    pid_t rc = waitpid(job.pid, &status, WNOHANG);
    if (rc == job.pid) {
      job.pid = -1;
      return WIFEXITED(status) ? WEXITSTATUS(status) : 75;
    }
    require(rc == 0 || errno == EINTR, "wait");
    window.pump();
  }
  cerr << "test-window stop=" << (cancelled ? "cancelled" : "timeout") << endl;
  return 75;
} catch (const exception &e) {
  cerr << "test-window refused=" << e.what() << endl;
  return 74;
}
