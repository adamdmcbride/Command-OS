// SPDX-License-Identifier: MIT
// Linux only. Wrap one private Wine job inside its transient user unit.
// Only signal the process group created here. The desktop stays outside it.
#include <cerrno>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <poll.h>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>
#include <xcb/dri3.h>
#include <xcb/xcb.h>
namespace fs = std::filesystem;
using namespace std;
using Clock = chrono::steady_clock;
static volatile sig_atomic_t stopping;
static void stop(int sig) { stopping = sig; }
static void check(bool condition, const char *message) {
  if (!condition)
    throw runtime_error(message);
}
static string read_line(const string &file) {
  ifstream in(file);
  string line;
  getline(in, line);
  return line;
}
static int decimal(const string &s) {
  int n = 0;
  auto end = s.data() + s.size();
  auto rc = from_chars(s.data(), end, n);
  return rc.ec == errc{} && rc.ptr == end ? n : -1;
}
static void ready(const string &path, bool hardware) {
  alarm(3);
  int index = 0;
  auto *conn = xcb_connect(nullptr, &index);
  check(conn && !xcb_connection_has_error(conn), "X11 connection failed");
  auto screens = xcb_setup_roots_iterator(xcb_get_setup(conn));
  for (int i = 0; i < index && screens.rem; i++)
    xcb_screen_next(&screens);
  check(screens.rem > 0, "X11 screen missing");
  auto *dri = xcb_get_extension_data(conn, &xcb_dri3_id);
  bool present = dri && dri->present;
  cout << "x11-connected dri3=" << present << " hardware=" << hardware << endl;
  if (hardware) {
    check(present, "DRI3 unavailable");
    auto *reply = xcb_dri3_open_reply(
        conn, xcb_dri3_open(conn, screens.data->root, 0), nullptr);
    check(reply && reply->nfd == 1, "DRI3 device open failed");
    int fd = *xcb_dri3_open_reply_fds(conn, reply);
    struct stat st{};
    check(!fstat(fd, &st) && S_ISCHR(st.st_mode) && major(st.st_rdev) == 226,
          "invalid DRM device");
    auto device =
        "/sys/dev/char/226:" + to_string(minor(st.st_rdev)) + "/device/";
    check(read_line(device + "vendor") == "0x8086" &&
              read_line(device + "device") == "0x0a2e",
          "wrong DRI3 GPU");
    cout << "x11-drm minor=" << minor(st.st_rdev) << " pci=8086:0a2e" << endl;
    close(fd);
    free(reply);
  }
  xcb_disconnect(conn);
  int marker = open(path.c_str(),
                    O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC | O_NOFOLLOW, 0600);
  check(marker >= 0, "readiness marker");
  close(marker);
  alarm(0);
}
struct Process {
  string name;
  int parent = 0;
  unsigned long long ticks = 0, born = 0;
};
static Process sample(pid_t pid) {
  auto line = read_line("/proc/" + to_string(pid) + "/stat");
  auto start = line.find('('), end = line.rfind(')');
  if (start == string::npos || end == string::npos || end <= start)
    return {};
  istringstream in(line.substr(end + 1));
  Process p;
  char state;
  string v;
  unsigned long long user, system;
  in >> state >> p.parent;
  if (!in || state == 'Z')
    return {};
  for (int n = 5; n < 14; ++n)
    in >> v;
  in >> user >> system;
  for (int n = 16; n < 22; ++n)
    in >> v;
  if (!(in >> p.born))
    return {};
  p.ticks = user + system;
  p.name = line.substr(start + 1, end - start - 1);
  return p;
}
static string render_time(const fs::path &directory) {
  error_code ec;
  fs::directory_iterator it(directory, ec), end;
  map<string, unsigned long long> clients;
  for (; !ec && it != end; it.increment(ec)) {
    ifstream data(it->path());
    string line, id;
    unsigned long long ns = 0;
    bool reported = false;
    while (getline(data, line)) {
      istringstream s(line);
      string k;
      s >> k;
      if (k == "drm-client-id:")
        s >> id;
      if (k == "drm-engine-render:") {
        string amount, unit;
        if (!(s >> amount >> unit) || unit != "ns")
          return "unavailable";
        const char *last = amount.data() + amount.size();
        auto parsed = from_chars(amount.data(), last, ns);
        if (parsed.ec != errc{} || parsed.ptr != last)
          return "unavailable";
        reported = true;
      }
    }
    if (!id.empty() && reported)
      clients[id] = max(clients[id], ns);
  }
  if (ec || clients.empty())
    return "unavailable";
  unsigned long long total = 0;
  for (const auto &entry : clients)
    total += entry.second;
  return to_string(total);
}
// Some Command kernels omit task/*/children. Follow parent IDs from stat,
// including adopted descendants, and collect counters only inside our tree.
static map<int, Process> children() {
  vector<int> work{getpid()};
  set<int> seen{getpid()};
  multimap<int, pair<int, Process>> by_parent;
  error_code ec;
  fs::directory_iterator it("/proc", ec), end;
  check(!ec, "cannot enumerate processes");
  for (; !ec && it != end; it.increment(ec)) {
    int pid = decimal(it->path().filename().string());
    if (pid <= 1 || pid == getpid())
      continue;
    struct stat st{};
    if (stat(it->path().c_str(), &st) < 0 || st.st_uid != getuid())
      continue;
    Process state = sample(pid);
    if (!state.name.empty())
      by_parent.emplace(state.parent, make_pair(pid, state));
  }
  check(!ec, "incomplete process scan");
  map<int, Process> active;
  while (!work.empty()) {
    auto range = by_parent.equal_range(work.back());
    work.pop_back();
    for (auto child = range.first; child != range.second; ++child) {
      int pid = child->second.first;
      if (!seen.insert(pid).second)
        continue;
      check(seen.size() < 512, "child process limit");
      active.emplace(child->second);
      work.push_back(pid);
    }
  }
  return active;
}
struct Monitor {
  Clock::time_point start = Clock::now();
  long report = -1;
  map<int, Process> prev;
  set<pair<int, string>> observed;
  const long hz = sysconf(_SC_CLK_TCK);
  long ms() const {
    return chrono::duration_cast<chrono::milliseconds>(Clock::now() - start)
        .count();
  }
  int xpid = 0;
  unsigned long long xborn = 0;
  bool scan() {
    const long now = ms();
    auto group = children();
    bool due = report < 0 || now - report >= 1000;
    for (auto &[pid, p] : group) {
      if (p.name == "Xwayland" && !xpid) {
        xpid = pid;
        xborn = p.born;
      }
      auto old = prev.find(pid);
      bool same = old != prev.end() && p.born == old->second.born;
      bool first = observed.emplace(pid, p.name).second;
      if (!due && !first)
        continue;
      long pct = same && now > report && hz > 0 && p.ticks >= old->second.ticks
                     ? long((p.ticks - old->second.ticks) * 100000ULL /
                            (hz * (now - report)))
                     : -1;
      cout << "proc ms=" << now << " pid=" << pid << " ppid=" << p.parent
           << " comm=" << p.name << " ticks=" << p.ticks << " cpu_pct=" << pct
           << " drm_render_ns=" << render_time("/proc/" + to_string(pid) + "/fdinfo") << endl;
    }
    bool alive = !xpid || (group.count(xpid) && group.at(xpid).born == xborn);
    if (due) {
      report = now;
      prev = move(group);
    }
    return alive;
  }
};

struct Child {
  pid_t pid;
  bool reaped = false;
  ~Child() {
    if (pid <= 1 || reaped)
      return;
    kill(-pid, SIGTERM);
    // Do not reap the group leader until all group signals have been sent.
    usleep(160000);
    kill(-pid, SIGKILL);
    while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
    }
  }
};
static int watch(const string &marker, int deadline, char **cmd) {
  struct stat st{};
  check(lstat(marker.c_str(), &st) < 0 && errno == ENOENT,
        "stale readiness marker");
  check(deadline >= 250 && deadline <= 15000, "startup deadline");
  check(!prctl(PR_SET_CHILD_SUBREAPER, 1), "subreaper");
  int pipefd[2];
  check(!pipe2(pipefd, O_CLOEXEC), "output pipe");
  Monitor monitor;
  pid_t pid = fork();
  check(pid >= 0, "fork");
  if (!pid) {
    if (setpgid(0, 0) || dup2(pipefd[1], 1) < 0 || dup2(pipefd[1], 2) < 0)
      _exit(126);
    close(pipefd[0]);
    close(pipefd[1]);
    execvp(cmd[0], cmd);
    _exit(127);
  }
  Child owner{pid};
  close(pipefd[1]);
  if (setpgid(pid, pid) < 0)
    check(errno == EACCES || errno == ESRCH, "private process group");
  signal(SIGTERM, stop);
  signal(SIGINT, stop);
  signal(SIGHUP, stop);
  signal(SIGPIPE, SIG_IGN);
  check(fcntl(pipefd[0], F_SETFL, O_NONBLOCK) == 0, "nonblocking capture");
  bool started = false;
  string tail;
  auto abort = [&](const char *why) {
    cerr << "display-stop reason=" << why << " ms=" << monitor.ms() << endl;
    return 75;
  };
  long next = 0;
  while (true) {
    pollfd fd{pipefd[0], POLLIN, 0};
    poll(&fd, 1, 40);
    if (stopping)
      return abort("signal");
    for (int i = 0; i < 16; i++) {
      char buffer[4096];
      ssize_t n = read(pipefd[0], buffer, sizeof(buffer));
      if (n <= 0)
        break;
      cout.write(buffer, n).flush();
      tail.append(buffer, n);
      if (tail.find("Xwayland startup failed") != string::npos ||
          tail.find("Xwayland crashed") != string::npos ||
          tail.find("Failed to create backend") != string::npos)
        return abort("display-error");
      if (tail.size() > 256)
        tail.erase(0, tail.size() - 256);
    }
    if (!started && !lstat(marker.c_str(), &st)) {
      check(S_ISREG(st.st_mode) && st.st_uid == geteuid() && st.st_nlink == 1,
            "bad marker");
      cout << "display-ready ms=" << monitor.ms() << endl;
      started = true;
    }
    int status;
    pid_t ended = waitpid(pid, &status, WNOHANG);
    if (ended == pid) {
      owner.reaped = true;
      if (!started)
        return abort("exited-before-ready");
      if (!WIFEXITED(status))
        return abort("child-signal");
      cout << "display-exit rc=" << WEXITSTATUS(status)
           << " ms=" << monitor.ms() << endl;
      return WEXITSTATUS(status);
    }
    if (ended < 0 && errno != EINTR)
      return abort("wait");
    if (monitor.ms() >= next) {
      if (!monitor.scan())
        return abort("xwayland-exit");
      next = monitor.ms() + 100;
    }
    if (!started && monitor.ms() >= deadline)
      return abort("startup-deadline");
    if (monitor.ms() > 150000)
      return abort("total-deadline");
    if (fd.revents & POLLHUP)
      usleep(10000);
  }
}
int main(int argc, char **argv) try {
#ifdef CHECK_FDINFO
  if (argc == 3 && string(argv[1]) == "fixture") {
    cout << render_time(argv[2]) << endl;
    return 0;
  }
#endif
  if (argc == 3 &&
      (string(argv[1]) == "probe" || string(argv[1]) == "vm-x11")) {
    ready(argv[2], string(argv[1]) == "probe");
    return 0;
  }
  check(argc >= 5 && string(argv[1]) == "watch",
        "use watch MARKER DEADLINE_MS COMMAND... or probe MARKER");
  return watch(argv[2], decimal(argv[3]), argv + 4);
} catch (const exception &e) {
  cerr << "display-stop reason=" << e.what() << endl;
  return 74;
}
