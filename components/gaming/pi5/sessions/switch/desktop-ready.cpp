// A service can be active while the compositor is exiting or has no display.
// Only inspect the local peer. Never send protocol traffic or read window data.
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using namespace std::chrono_literals;
constexpr uid_t owner = 1000;

static bool process(pid_t pid, const char *name, uid_t uid = owner) {
    if (pid <= 1) return false;
    auto proc = "/proc/" + std::to_string(pid);
    struct stat st{};
    std::string comm;
    return !stat(proc.c_str(), &st) && st.st_uid == uid &&
           std::getline(std::ifstream(proc + "/comm"), comm) && comm == name;
}

static bool display(const fs::path &path, const char *compositor, uid_t uid = owner) {
    sockaddr_un addr{};
    struct stat st{};
    if (path.native().size() >= sizeof addr.sun_path || lstat(path.c_str(), &st) ||
        !S_ISSOCK(st.st_mode) || st.st_uid != uid) return false;
    addr.sun_family = AF_UNIX;
    std::strcpy(addr.sun_path, path.c_str());
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    ucred peer{};
    socklen_t len = sizeof peer;
    bool ok = !connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) &&
              !getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &len) &&
              len == sizeof peer && peer.uid == uid && process(peer.pid, compositor, uid);
    close(fd);
    return ok;
}

// Both supported Gamescope versions open the -R argument as a path and
// publish the Xwayland and Wayland names together after initialization.
// Read this as the session user, never from the privileged switch script.
static bool gaming(const fs::path &report) {
    struct stat st{};
    int fd = open(report.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return false;
    char buf[80];
    bool valid = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == getuid() &&
                 st.st_nlink == 1 && st.st_size > 0 && st.st_size < off_t(sizeof buf);
    auto n = valid ? read(fd, buf, sizeof buf) : -1;
    close(fd);
    if (n <= 0 || n != st.st_size || buf[n-1] != '\n') return false;
    std::string line(buf, n-1);
    auto split = line.find(' ');
    if (split == std::string::npos || split < 2 || line[0] != ':' ||
        line.find_first_not_of("0123456789", 1) != split) return false;
    auto name = line.substr(split + 1);
    if (!name.starts_with("gamescope-") || name.size() <= 10 ||
        name.find_first_not_of("0123456789", 10) != std::string::npos) return false;
    auto socket = report.parent_path() / name;
    return display(socket, "gamescope-wl", getuid()) || display(socket, "gamescope", getuid());
}

// Nested Gamescope can stay busy indefinitely after Xwayland dies. Bound
// only startup. Once the socket and both display names are confirmed, the
// foreground client owns the session for as long as it needs.
static int supervise(char **command) {
    const char *runtime = std::getenv("XDG_RUNTIME_DIR");
    struct stat st{};
    if (!runtime || runtime[0] != '/' || lstat(runtime, &st) ||
        !S_ISDIR(st.st_mode) || st.st_uid != getuid() || (st.st_mode & 077)) return 64;
    std::string file = std::string(runtime) + "/display.XXXXXX";
    int fd = mkstemp(file.data());
    if (fd < 0) return 73;
    close(fd);
    std::vector<char *> args{command[0], const_cast<char *>("-R"), file.data()};
    for (auto p = command + 1; *p; ++p) args.push_back(*p);
    args.push_back(nullptr);
    auto child = fork();
    if (!child) {
        execv(args.front(), args.data());
        _exit(127);
    }
    if (child < 0) { unlink(file.c_str()); return 71; }
    auto deadline = std::chrono::steady_clock::now() + 30s;
    bool confirmed = false, expired = false;
    int status = 0;
    for (;;) {
        auto got = waitpid(child, &status, confirmed ? 0 : WNOHANG);
        if (got == child) break;
        if (got < 0) {
            if (errno == EINTR) continue;
            unlink(file.c_str());
            return 71;
        }
        if (!expired && gaming(file)) {
            confirmed = true;
            continue;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            if (!expired) {
                std::cerr << "Gamescope did not initialize Xwayland and Wayland within 30 seconds\n";
                expired = true;
                kill(child, SIGTERM);
                deadline = std::chrono::steady_clock::now() + 2s;
            } else {
                kill(child, SIGKILL);
            }
        }
        std::this_thread::sleep_for(100ms);
    }
    unlink(file.c_str());
    if (expired) return 124;
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return !confirmed && !WEXITSTATUS(status) ? 70 : WEXITSTATUS(status);
}

static bool ready(bool kde) {
    if (kde) {
        if (!display("/run/command-kde/kde02", "kwin_wayland")) return false;
        for (const auto &entry : fs::directory_iterator("/proc")) {
            auto name = entry.path().filename().string();
            if (name.size() <= 8 && name.find_first_not_of("0123456789") == std::string::npos &&
                process(std::stoi(name), "plasmashell")) return true;
        }
    } else {
        for (const auto &entry : fs::directory_iterator("/run/user/1000")) {
            auto name = entry.path().filename().string();
            if (name.starts_with("wayland-") && name.size() > 8 &&
                name.find_first_not_of("0123456789", 8) == std::string::npos &&
                display(entry.path(), "Hyprland")) return true;
        }
    }
    return false;
}

int main(int argc, char **argv) {
    if (argc >= 3 && !std::strcmp(argv[1], "supervise")) return supervise(argv+2);
    if (argc == 3 && !std::strcmp(argv[1], "gaming"))
        return gaming(argv[2]) ? 0 : 1;
    if (argc != 2 || (std::strcmp(argv[1], "kde") && std::strcmp(argv[1], "omarchy")))
        return 64;
    unsigned passes = 0;
    auto deadline = std::chrono::steady_clock::now() + 60s;
    do {
        try {
            if (ready(!std::strcmp(argv[1], "kde"))) {
                if (++passes == 3) {
                    std::cout << "Verified " << argv[1] << " Wayland compositor\n";
                    return 0;
                }
            } else passes = 0;
        } catch (const fs::filesystem_error &) { passes = 0; }
        std::this_thread::sleep_for(500ms);
    } while (std::chrono::steady_clock::now() < deadline);
    std::cerr << argv[1] << " display did not become ready\n";
    return 1;
}
