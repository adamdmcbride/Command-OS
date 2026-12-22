// command-game-quiet: pause unneeded desktop background work while a game runs.
//
//   command-game-quiet start [--watch PID] [--dry-run]
//   command-game-quiet stop [--holder PID]
//   command-game-quiet run -- COMMAND [ARGS...]
//   command-game-quiet reconcile | status
//
// User units are frozen with `systemctl --user freeze` (cgroup v2 freezer).
// Named daemons that share the KDE console's login scope with kwin cannot be
// frozen as a cgroup without freezing kwin, so those few exact process names
// get SIGSTOP/SIGCONT instead. Every pause is written to the state file and
// fsynced before it is made, so `stop` thaws exactly what may have been paused.
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <optional>
#include <poll.h>
#include <spawn.h>
#include <string>
#include <string_view>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <vector>
#ifdef __linux__
#include <sys/syscall.h>
#endif
#ifdef __APPLE__
#include <sys/event.h>
#endif

extern char **environ;

namespace {
enum class Kind { user, system, proc };
struct Entry {
    Kind kind;
    std::string name;
    bool needs_game = false; // only when the game is known to run outside it
};

const char *kind_name(Kind k) {
    return k == Kind::user ? "user" : k == Kind::system ? "system" : "proc";
}

// Order matters: clients and indexers first, the activity daemon they call last.
// `stop` thaws in reverse. proc names are the kernel's 15-character comm.
std::vector<Entry> builtin() {
    return {
        {Kind::user, "app-org.kde.discover.notifier@autostart.service"},
        {Kind::proc, "DiscoverNotifie"},
        {Kind::user, "kde-baloo.service"},
        {Kind::user, "app-baloo_file@autostart.service"},
        {Kind::proc, "baloo_file"},
        {Kind::proc, "baloo_file_extr"},
        {Kind::user, "plasma-baloorunner.service"},
        {Kind::proc, "baloorunner"},
        {Kind::user, "plasma-krunner.service"},
        {Kind::proc, "krunner"},
        {Kind::user, "app-org.kde.kalendarac@autostart.service"},
        {Kind::proc, "kalendarac"},
        {Kind::user, "plasma-ksystemstats.service"},
        {Kind::proc, "ksystemstats"},
        {Kind::user, "localsearch-3.service"},
        {Kind::user, "tracker-miner-fs-3.service"},
        {Kind::system, "packagekit.service"},
        // Omarchy inside KDE (Hyprland nested in KWin): never on screen during a KDE game.
        {Kind::system, "command-kde-inner.service", true},
        {Kind::user, "plasma-kactivitymanagerd.service"},
        {Kind::proc, "kactivitymanage"},
    };
}

// Audio, network, compositors, buses, input, secrets and anything that can
// hold unsaved work. Matched case-insensitively as substrings, and applied to
// the built-in list and to the user's extra list alike.
constexpr std::string_view never_pause[] = {
    "pipewire", "wireplumber", "pulseaudio", "kwin", "dbus", "networkmanager", "wpa_supplicant",
    "iwd", "connman", "bluetooth", "bluez", "obex", "kded", "ksecretd", "kwallet", "secret",
    "xdg-desktop-portal", "xdg-document-portal", "xdg-permission-store", "polkit", "kglobalaccel",
    "ksmserver", "maliit", "ibus", "fcitx", "inputplumber", "xwayland", "hyprland",
    "gamescope", "steam", "konsole", "yakuake", "terminal", "ghostty", "alacritty", "kitty",
    "foot", "kate", "kwrite", "nano", "vim", "emacs", "code", "dolphin", "systemd", "sshd",
    "login", "command-kde-console", "command-seat", "command-omarchy-console", "command-modes",
    "command-game-quiet",
};

bool refused(std::string_view name) {
    std::string lower(name);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    for (auto word : never_pause)
        if (lower.find(word) != std::string::npos)
            return true;
    return false;
}

std::string env_or(const char *name, std::string fallback) {
    const char *v = std::getenv(name);
    return v && *v ? v : fallback;
}
std::string user_runtime() {
    return env_or("COMMAND_GAME_QUIET_USER_RUNTIME", "/run/user/" + std::to_string(getuid()));
}
std::string state_dir() { return env_or("COMMAND_GAME_QUIET_STATE_DIR", user_runtime() + "/command-game-quiet"); }
std::string proc_root() { return env_or("COMMAND_GAME_QUIET_PROC", "/proc"); }
std::string extra_file() {
    return env_or("COMMAND_GAME_QUIET_EXTRA", env_or("HOME", "/nonexistent") + "/.config/command-game-quiet/extra");
}

void say(const std::string &s) { std::fprintf(stderr, "command-game-quiet: %s\n", s.c_str()); }

std::optional<std::string> slurp(const std::string &path) {
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return std::nullopt;
    std::string out;
    char buf[4096];
    for (;;) {
        auto n = read(fd, buf, sizeof buf);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        out.append(buf, size_t(n));
        if (out.size() > (1 << 20))
            break;
    }
    close(fd);
    return out;
}

std::vector<std::string> words(std::string_view line) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t'))
            ++i;
        size_t j = i;
        while (j < line.size() && line[j] != ' ' && line[j] != '\t')
            ++j;
        if (j > i)
            out.emplace_back(line.substr(i, j - i));
        i = j;
    }
    return out;
}

std::vector<std::string> lines(std::string_view text) {
    std::vector<std::string> out;
    while (!text.empty()) {
        auto end = text.find('\n');
        out.emplace_back(text.substr(0, end));
        if (end == std::string_view::npos)
            break;
        text.remove_prefix(end + 1);
    }
    return out;
}

// ---- /proc -----------------------------------------------------------------
struct Proc {
    char state = '?';
    unsigned long long start = 0;
};
std::optional<Proc> proc_stat(pid_t pid) {
    auto s = slurp(proc_root() + "/" + std::to_string(pid) + "/stat");
    if (!s)
        return std::nullopt;
    auto close_paren = s->rfind(')');
    if (close_paren == std::string::npos)
        return std::nullopt;
    auto f = words(std::string_view(*s).substr(close_paren + 1));
    if (f.size() < 20)
        return std::nullopt;
    Proc p;
    p.state = f[0].empty() ? '?' : f[0][0];
    p.start = std::strtoull(f[19].c_str(), nullptr, 10); // field 22, starttime
    return p;
}
std::string proc_field(pid_t pid, const char *file) {
    auto s = slurp(proc_root() + "/" + std::to_string(pid) + "/" + file);
    if (!s)
        return {};
    while (!s->empty() && (s->back() == '\n' || s->back() == '\0'))
        s->pop_back();
    return *s;
}
std::string proc_cgroup(pid_t pid) {
    for (auto &l : lines(proc_field(pid, "cgroup")))
        if (l.rfind("0::", 0) == 0)
            return l.substr(3);
    return {};
}
long proc_uid(pid_t pid) {
    for (auto &l : lines(proc_field(pid, "status")))
        if (l.rfind("Uid:", 0) == 0) {
            auto w = words(std::string_view(l).substr(4));
            return w.empty() ? -1 : std::strtol(w[0].c_str(), nullptr, 10);
        }
    return -1;
}
unsigned long long start_of(pid_t pid) {
    auto p = proc_stat(pid);
    return p ? p->start : 0;
}
// A recorded process is still the same one when its start time matches.
bool alive(pid_t pid, unsigned long long start) {
    if (pid <= 1)
        return false;
    if (auto p = proc_stat(pid))
        return p->state != 'Z' && p->state != 'X' && (start == 0 || p->start == start);
    return kill(pid, 0) == 0 || errno == EPERM;
}

// ---- systemctl ---------------------------------------------------------------
struct Result {
    bool ok = false;
    std::string out;
};
Result spawn_wait(std::vector<std::string> args, char **envp, bool capture, int timeout_ms) {
    std::vector<char *> argv;
    for (auto &a : args)
        argv.push_back(a.data());
    argv.push_back(nullptr);
    int fds[2] = {-1, -1};
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    if (capture) {
        if (pipe(fds) != 0) {
            posix_spawn_file_actions_destroy(&fa);
            return {};
        }
        posix_spawn_file_actions_adddup2(&fa, fds[1], STDOUT_FILENO);
        posix_spawn_file_actions_addclose(&fa, fds[0]);
        posix_spawn_file_actions_addclose(&fa, fds[1]);
    } else {
        posix_spawn_file_actions_addopen(&fa, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    }
    pid_t child = -1;
    int rc = posix_spawnp(&child, argv[0], &fa, nullptr, argv.data(), envp);
    posix_spawn_file_actions_destroy(&fa);
    if (capture)
        close(fds[1]);
    Result r;
    if (rc != 0) {
        if (capture)
            close(fds[0]);
        return r;
    }
    timespec t0{};
    clock_gettime(CLOCK_MONOTONIC, &t0);
    auto elapsed = [&] {
        timespec t{};
        clock_gettime(CLOCK_MONOTONIC, &t);
        return (t.tv_sec - t0.tv_sec) * 1000 + (t.tv_nsec - t0.tv_nsec) / 1000000;
    };
    bool open_pipe = capture, reaped = false;
    int status = 0;
    while (!reaped || open_pipe) {
        if (open_pipe) {
            pollfd p{fds[0], POLLIN, 0};
            if (poll(&p, 1, 20) > 0) {
                char buf[4096];
                auto n = read(fds[0], buf, sizeof buf);
                if (n > 0 && r.out.size() < (1 << 20))
                    r.out.append(buf, size_t(n));
                else if (n == 0 || (n < 0 && errno != EINTR))
                    open_pipe = false;
            }
        } else {
            timespec ten{0, 10000000};
            nanosleep(&ten, nullptr);
        }
        if (!reaped && waitpid(child, &status, WNOHANG) == child)
            reaped = true;
        if (elapsed() > timeout_ms) {
            if (!reaped) {
                kill(child, SIGKILL);
                waitpid(child, &status, 0);
            }
            if (capture)
                close(fds[0]);
            say("timed out: " + args[0] + " " + (args.size() > 3 ? args[3] : ""));
            return {};
        }
    }
    if (capture)
        close(fds[0]);
    r.ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    return r;
}

// The KDE console sets XDG_RUNTIME_DIR=/run/command-kde and a private session
// bus. `systemctl --user` must reach the real user manager at /run/user/UID.
std::vector<std::string> user_env_store;
std::vector<char *> user_envp;
char **env_for(Kind k) {
    if (k != Kind::user)
        return environ;
    if (user_envp.empty()) {
        for (char **e = environ; *e; ++e)
            if (std::strncmp(*e, "XDG_RUNTIME_DIR=", 16) && std::strncmp(*e, "DBUS_SESSION_BUS_ADDRESS=", 25))
                user_env_store.emplace_back(*e);
        user_env_store.push_back("XDG_RUNTIME_DIR=" + user_runtime());
        for (auto &s : user_env_store)
            user_envp.push_back(s.data());
        user_envp.push_back(nullptr);
    }
    return user_envp.data();
}

Result systemctl(Kind k, std::vector<std::string> rest, bool capture = false) {
    std::vector<std::string> args{"systemctl", k == Kind::user ? "--user" : "--system", "--no-ask-password"};
    args.insert(args.end(), rest.begin(), rest.end());
    return spawn_wait(args, env_for(k), capture, 10000);
}

struct UnitInfo {
    bool active = false;
    bool running = false; // FreezerState=running
    std::string cgroup;
};
std::vector<std::pair<std::string, UnitInfo>> show(Kind k, const std::vector<std::string> &units) {
    std::vector<std::pair<std::string, UnitInfo>> out;
    if (units.empty())
        return out;
    std::vector<std::string> args{"show"};
    args.insert(args.end(), units.begin(), units.end());
    for (auto p : {"Id", "LoadState", "ActiveState", "FreezerState", "ControlGroup"})
        args.insert(args.end(), {"-p", p});
    auto r = systemctl(k, args, true);
    if (!r.ok)
        return out;
    std::string id;
    UnitInfo info;
    bool loaded = false;
    auto flush = [&] {
        if (!id.empty())
            out.push_back({id, loaded ? info : UnitInfo{}});
        id.clear();
        info = {};
        loaded = false;
    };
    for (auto &l : lines(r.out)) {
        if (l.empty()) {
            flush();
            continue;
        }
        auto eq = l.find('=');
        if (eq == std::string::npos)
            continue;
        auto key = l.substr(0, eq), val = l.substr(eq + 1);
        if (key == "Id")
            id = val;
        else if (key == "LoadState")
            loaded = val == "loaded";
        else if (key == "ActiveState")
            info.active = val == "active" || val == "reloading";
        else if (key == "FreezerState")
            info.running = val == "running";
        else if (key == "ControlGroup")
            info.cgroup = val;
    }
    flush();
    return out;
}

bool inside(const std::string &cg, const std::string &unit_cg) {
    return !cg.empty() && !unit_cg.empty() &&
           (cg == unit_cg || cg.rfind(unit_cg + "/", 0) == 0);
}

// ---- state file --------------------------------------------------------------
struct Item {
    Kind kind;
    std::string name; // unit, or comm for proc
    pid_t pid = 0;
    unsigned long long start = 0;
    bool failed = false;
    std::string key() const {
        return std::string(kind_name(kind)) + " " + (kind == Kind::proc ? std::to_string(pid) : name);
    }
};
struct Holder {
    pid_t pid;
    unsigned long long start;
};
struct State {
    bool exists = false;
    std::vector<Item> items;
    std::vector<Holder> holders;
    std::vector<std::string> raw;
};

std::string state_path() { return state_dir() + "/state"; }

State load() {
    State s;
    auto text = slurp(state_path());
    if (!text)
        return s;
    s.exists = true;
    for (auto &l : lines(*text)) {
        auto w = words(l);
        if (w.empty())
            continue;
        s.raw.push_back(l);
        if (w[0] == "holder" && w.size() >= 3)
            s.holders.push_back({pid_t(std::atol(w[1].c_str())), std::strtoull(w[2].c_str(), nullptr, 10)});
        else if ((w[0] == "user" || w[0] == "system") && w.size() >= 2)
            s.items.push_back({w[0] == "user" ? Kind::user : Kind::system, w[1]});
        else if (w[0] == "proc" && w.size() >= 4)
            s.items.push_back({Kind::proc, w[3], pid_t(std::atol(w[1].c_str())),
                               std::strtoull(w[2].c_str(), nullptr, 10)});
        else if (w[0] == "failed" && w.size() >= 3)
            for (auto &it : s.items)
                if (it.key() == w[1] + " " + w[2])
                    it.failed = true;
    }
    return s;
}

// Append one line and fsync before acting on it.
bool record(const std::string &line) {
    int fd = open(state_path().c_str(), O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0)
        return false;
    std::string l = line + "\n";
    bool ok = write(fd, l.data(), l.size()) == ssize_t(l.size()) && fsync(fd) == 0;
    close(fd);
    return ok;
}

bool ensure_header(State &s) {
    if (s.exists)
        return true;
    if (!record("command-game-quiet 1"))
        return false;
    int dir = open(state_dir().c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dir >= 0) {
        fsync(dir);
        close(dir);
    }
    s.exists = true;
    return true;
}

int lock_fd = -1;
bool lock_state() {
    auto dir = state_dir();
    mkdir(dir.c_str(), 0700);
    struct stat st{};
    if (lstat(dir.c_str(), &st) || !S_ISDIR(st.st_mode) || st.st_uid != getuid() || (st.st_mode & 077)) {
        say("refusing state directory " + dir + " (must be a private directory owned by you)");
        return false;
    }
    lock_fd = open((dir + "/lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    while (lock_fd >= 0 && flock(lock_fd, LOCK_EX) != 0)
        if (errno != EINTR)
            return false;
    return lock_fd >= 0;
}
void unlock_state() {
    if (lock_fd >= 0)
        close(lock_fd);
    lock_fd = -1;
}

// ---- candidates --------------------------------------------------------------
std::vector<Entry> catalog() {
    auto list = builtin();
    if (auto text = slurp(extra_file()))
        for (auto &l : lines(*text)) {
            auto w = words(l);
            if (w.size() < 2 || w[0][0] == '#')
                continue;
            Kind k = w[0] == "user" ? Kind::user : w[0] == "system" ? Kind::system : Kind::proc;
            if (w[0] != "user" && w[0] != "system" && w[0] != "proc")
                continue;
            list.push_back({k, w[1], k == Kind::system});
        }
    return list;
}

struct Plan {
    std::vector<Item> items;
};

Plan plan(const State &s, pid_t game, bool quiet_refusals) {
    Plan p;
    auto list = catalog();
    std::vector<std::string> protect; // cgroups that must keep running
    for (pid_t pid : {game, getpid(), getppid()})
        if (pid > 1)
            if (auto cg = proc_cgroup(pid); !cg.empty())
                protect.push_back(cg);
    auto recorded = [&](const std::string &key) {
        return std::any_of(s.items.begin(), s.items.end(), [&](auto &i) { return i.key() == key; });
    };
    std::vector<std::string> names[2];
    for (auto &e : list)
        if (e.kind != Kind::proc && !refused(e.name))
            names[e.kind == Kind::system].push_back(e.name);
    std::vector<std::pair<std::string, UnitInfo>> info[2] = {show(Kind::user, names[0]),
                                                             show(Kind::system, names[1])};
    // Processes in a login scope (not in a unit the user manager can freeze).
    struct P {
        pid_t pid;
        std::string comm;
        Proc stat;
    };
    std::vector<P> procs;
    if (DIR *d = opendir(proc_root().c_str())) {
        while (auto *ent = readdir(d)) {
            char *end = nullptr;
            long pid = std::strtol(ent->d_name, &end, 10);
            if (!end || *end || pid <= 1 || pid == getpid() || pid == getppid() || pid == game)
                continue;
            auto st = proc_stat(pid_t(pid));
            if (!st || st->state == 'T' || st->state == 't' || st->state == 'Z' || st->state == 'X')
                continue;
            if (proc_uid(pid_t(pid)) != long(getuid()))
                continue;
            auto cg = proc_cgroup(pid_t(pid));
            if (cg.find("/user@") != std::string::npos || cg.find("/session-") == std::string::npos ||
                cg.size() < 6 || cg.substr(cg.size() - 6) != ".scope")
                continue;
            procs.push_back({pid_t(pid), proc_field(pid_t(pid), "comm"), *st});
        }
        closedir(d);
    }
    std::sort(procs.begin(), procs.end(), [](auto &a, auto &b) { return a.pid < b.pid; });
    std::vector<std::string> seen;
    for (auto &e : list) {
        std::string tag = std::string(kind_name(e.kind)) + " " + e.name;
        if (std::find(seen.begin(), seen.end(), tag) != seen.end())
            continue;
        seen.push_back(tag);
        if (refused(e.name)) {
            if (!quiet_refusals)
                say("never pauses " + tag);
            continue;
        }
        if (e.kind == Kind::proc) {
            for (auto &pr : procs)
                if (pr.comm == e.name) {
                    Item it{Kind::proc, e.name, pr.pid, pr.stat.start};
                    if (!recorded(it.key()))
                        p.items.push_back(it);
                }
            continue;
        }
        for (auto &[id, u] : info[e.kind == Kind::system]) {
            if (id != e.name || !u.active || !u.running || recorded(tag))
                continue;
            if (e.needs_game && game <= 1)
                continue;
            if (std::any_of(protect.begin(), protect.end(), [&](auto &cg) { return inside(cg, u.cgroup); })) {
                if (!quiet_refusals)
                    say("keeps " + tag + " running: it contains the game or this caller");
                continue;
            }
            p.items.push_back({e.kind, e.name});
        }
    }
    return p;
}

// ---- actions ------------------------------------------------------------------
volatile sig_atomic_t got_signal = 0;
void on_signal(int sig) { got_signal = sig; }
void catch_signals() {
    struct sigaction sa{};
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    for (int s : {SIGTERM, SIGHUP, SIGINT})
        sigaction(s, &sa, nullptr);
}

int do_stop(pid_t holder);

// Block until pid exits (or a signal arrives). No polling where the OS can tell us.
void wait_exit(pid_t pid, unsigned long long start) {
#if defined(__linux__) && defined(SYS_pidfd_open)
    int fd = int(syscall(SYS_pidfd_open, pid, 0));
    if (fd < 0 && errno == ESRCH)
        return;
    if (fd >= 0) {
        if (alive(pid, start)) {
            pollfd p{fd, POLLIN, 0};
            while (!got_signal && poll(&p, 1, -1) < 0 && errno == EINTR) {
            }
        }
        close(fd);
        return;
    }
#elif defined(__APPLE__)
    int kq = kqueue();
    if (kq >= 0) {
        struct kevent ev;
        EV_SET(&ev, uintptr_t(pid), EVFILT_PROC, EV_ADD | EV_ONESHOT, NOTE_EXIT, 0, nullptr);
        if (kevent(kq, &ev, 1, nullptr, 0, nullptr) < 0) {
            close(kq);
            if (errno == ESRCH)
                return;
        } else {
            struct kevent out;
            while (!got_signal && alive(pid, start) && kevent(kq, nullptr, 0, &out, 1, nullptr) < 0 &&
                   errno == EINTR) {
            }
            close(kq);
            return;
        }
    }
#endif
    while (!got_signal && alive(pid, start))
        sleep(1);
}

void spawn_watcher(pid_t game, unsigned long long start) {
    pid_t mid = fork();
    if (mid < 0)
        return;
    if (mid == 0) {
        setsid();
        pid_t w = fork();
        if (w != 0)
            _exit(0);
        int null = open("/dev/null", O_RDWR);
        for (int fd = 0; fd < 3; ++fd)
            dup2(null, fd);
        for (int fd = 3; fd < 1024; ++fd)
            close(fd);
        got_signal = 0;
        catch_signals();
        if (lock_state()) { // so status shows who will thaw, and tests can find it
            if (load().exists)
                record("watcher " + std::to_string(getpid()));
            unlock_state();
        }
        wait_exit(game, start);
        _exit(do_stop(game));
    }
    int st;
    while (waitpid(mid, &st, 0) < 0 && errno == EINTR) {
    }
}

int do_start(pid_t game, bool dry) {
    if (game > 1 && !alive(game, 0)) {
        say("game " + std::to_string(game) + " is not running; nothing paused");
        return 0;
    }
    if (dry) {
        State none;
        auto p = plan(none, game, false);
        for (auto &it : p.items)
            std::printf("would pause %s %s%s\n", kind_name(it.kind), it.name.c_str(),
                        it.kind == Kind::proc ? (" pid " + std::to_string(it.pid)).c_str() : "");
        if (p.items.empty())
            std::printf("nothing to pause\n");
        return 0;
    }
    if (!lock_state())
        return 1;
    State s = load();
    unsigned long long gstart = game > 1 ? start_of(game) : 0;
    if (!ensure_header(s)) {
        unlock_state();
        return 1;
    }
    if (game > 1 && !std::any_of(s.holders.begin(), s.holders.end(), [&](auto &h) { return h.pid == game; }))
        record("holder " + std::to_string(game) + " " + std::to_string(gstart));
    auto p = plan(s, game, false);
    int paused = 0;
    for (auto &it : p.items) {
        if (it.kind == Kind::proc) {
            auto now = proc_stat(it.pid);
            if (!now || now->start != it.start || now->state == 'T')
                continue;
            if (!record("proc " + std::to_string(it.pid) + " " + std::to_string(it.start) + " " + it.name))
                break;
            if (kill(it.pid, SIGSTOP) == 0) {
                ++paused;
                say("stopped " + it.name + " (pid " + std::to_string(it.pid) + ")");
            } else {
                record("failed " + it.key());
            }
            continue;
        }
        if (!record(it.key()))
            break; // never pause something we could not record
        if (systemctl(it.kind, {"freeze", it.name}).ok) {
            ++paused;
            say("froze " + it.key());
        } else {
            record("failed " + it.key());
            say("could not freeze " + it.key());
        }
    }
    record("done");
    unlock_state();
    say("paused " + std::to_string(paused) + " item(s)");
    if (game > 1)
        spawn_watcher(game, gstart);
    return 0;
}

void thaw(const Item &it) {
    if (it.failed)
        return;
    if (it.kind == Kind::proc) {
        auto now = proc_stat(it.pid);
        if (now && now->start == it.start && kill(it.pid, SIGCONT) == 0)
            say("continued " + it.name + " (pid " + std::to_string(it.pid) + ")");
        return;
    }
    if (systemctl(it.kind, {"thaw", it.name}).ok)
        say("thawed " + it.key());
    else
        say("could not thaw " + it.key() + " (already gone or thawed)");
}

int do_stop(pid_t holder) {
    if (!lock_state())
        return 1;
    State s = load();
    if (!s.exists) {
        unlock_state();
        return 0;
    }
    if (holder > 1) {
        bool others = std::any_of(s.holders.begin(), s.holders.end(),
                                  [&](auto &h) { return h.pid != holder && alive(h.pid, h.start); });
        if (others) {
            // Another game still holds quiet mode: drop only this holder.
            std::string tmp = state_path() + ".new", text;
            for (auto &l : s.raw) {
                auto w = words(l);
                if (!(w.size() >= 2 && w[0] == "holder" && std::atol(w[1].c_str()) == holder))
                    text += l + "\n";
            }
            int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
            bool ok = fd >= 0 && write(fd, text.data(), text.size()) == ssize_t(text.size()) && fsync(fd) == 0;
            if (fd >= 0)
                close(fd);
            if (ok)
                rename(tmp.c_str(), state_path().c_str());
            unlock_state();
            return ok ? 0 : 1;
        }
    }
    for (auto it = s.items.rbegin(); it != s.items.rend(); ++it)
        thaw(*it);
    // Only forget the record once every thaw has been attempted.
    unlink(state_path().c_str());
    unlock_state();
    return 0;
}

int do_reconcile() {
    State s = load();
    if (!s.exists || s.holders.empty())
        return 0;
    for (auto &h : s.holders)
        if (alive(h.pid, h.start))
            return 0;
    say("every game holding quiet mode has exited; resuming");
    return do_stop(0);
}

int do_status() {
    State s = load();
    if (!s.exists) {
        std::printf("not paused\n");
        return 0;
    }
    for (auto &l : s.raw)
        std::printf("%s\n", l.c_str());
    return 0;
}

// The game is held at a pipe until quiet mode is on, so it loads on a quiet desktop.
int do_run(char **argv) {
    int gate[2];
    if (pipe(gate) != 0)
        return 127;
    pid_t child = fork();
    if (child < 0)
        return 127;
    if (child == 0) {
        close(gate[1]);
        char c;
        while (read(gate[0], &c, 1) < 0 && errno == EINTR) {
        }
        close(gate[0]);
        execvp(argv[0], argv);
        say(std::string("cannot run ") + argv[0]);
        _exit(127);
    }
    close(gate[0]);
    catch_signals();
    do_start(child, false);
    close(gate[1]); // EOF releases the game, also if this process dies first
    int status = 0;
    for (;;) {
        auto w = waitpid(child, &status, 0);
        if (w == child)
            break;
        if (w < 0 && errno == EINTR && got_signal) {
            kill(child, got_signal); // let the game handle it, then thaw
            got_signal = 0;
            continue;
        }
        if (w < 0 && errno != EINTR)
            break;
    }
    do_stop(child);
    if (WIFEXITED(status))
        return WEXITSTATUS(status);
    return WIFSIGNALED(status) ? 128 + WTERMSIG(status) : 1;
}

pid_t parse_pid(const char *s) {
    char *end = nullptr;
    long v = s ? std::strtol(s, &end, 10) : 0;
    return end && *end == 0 && v > 1 ? pid_t(v) : 0;
}

int usage() {
    std::fprintf(stderr, "usage: command-game-quiet start [--watch PID] [--dry-run]\n"
                         "       command-game-quiet stop [--holder PID]\n"
                         "       command-game-quiet run -- COMMAND [ARGS...]\n"
                         "       command-game-quiet reconcile | status\n");
    return 2;
}
} // namespace

int main(int argc, char **argv) {
    if (argc < 2)
        return usage();
    std::string_view cmd = argv[1];
    if (cmd == "run") {
        int i = 2;
        if (i < argc && std::string_view(argv[i]) == "--")
            ++i;
        return i < argc ? do_run(argv + i) : usage();
    }
    pid_t pid = 0;
    bool dry = false;
    for (int i = 2; i < argc; ++i) {
        std::string_view a = argv[i];
        if ((a == "--watch" || a == "--holder") && i + 1 < argc) {
            if (!(pid = parse_pid(argv[++i])))
                return usage();
        } else if (a == "--dry-run") {
            dry = true;
        } else {
            return usage();
        }
    }
    if (cmd == "start")
        return do_start(pid, dry);
    if (cmd == "stop")
        return do_stop(pid);
    if (cmd == "reconcile")
        return do_reconcile();
    if (cmd == "status")
        return do_status();
    return usage();
}
