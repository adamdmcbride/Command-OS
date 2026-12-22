// Linux test only. No desktop events, shell, session changes or arbitrary child.
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <poll.h>
#include <pty.h>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Text = std::string_view;
constexpr char modes[] = "/home/steamos/.local/share/command-modes/current/command-modes";
constexpr char nano[] = "/usr/bin/nano";
constexpr char project[] = "project.txt";
constexpr Text initial = "command-project\n";
constexpr Text marker = "draft-unchanged-7462";
constexpr Text saved = "command-project\ndraft-unchanged-7462\n";

void require(bool ok, const char *step) {
    if (!ok)
        throw step;
}

bool same(const struct stat &a, const struct stat &b) {
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

bool owned_dir(const char *name, struct stat &s) {
    return !lstat(name, &s) && S_ISDIR(s.st_mode) && s.st_uid == getuid() &&
           (s.st_mode & 07777) == 0700;
}

struct Project {
    std::string path;
    int dir = -1, file = -1;
    struct stat folder{}, original{};

    void create() {
        const char *base = getenv("XDG_RUNTIME_DIR");
        struct stat s{};
        if (!base || *base != '/' || !owned_dir(base, s))
            base = "/tmp";
        std::string temp = std::string(base) + "/command-continuity-XXXXXX";
        require(mkdtemp(temp.data()), "create scratch");
        path = temp;
        dir = open(path.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        require(dir >= 0 && owned_dir(path.c_str(), folder) && !fstat(dir, &s) &&
                    same(folder, s), "scratch identity");
        file = openat(dir, project, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        require(file >= 0 && write(file, initial.data(), initial.size()) == ssize_t(initial.size()) &&
                    !fstat(file, &original), "create project");
    }

    void verify(Text bytes) const {
        struct stat d{}, f{};
        char buf[128];
        require(owned_dir(path.c_str(), d) && same(folder, d) &&
                    !fstatat(dir, project, &f, AT_SYMLINK_NOFOLLOW) && same(original, f) &&
                    S_ISREG(f.st_mode) && (f.st_mode & 07777) == 0600 && f.st_uid == getuid() &&
                    f.st_nlink == 1 && pread(file, buf, sizeof buf, 0) == ssize_t(bytes.size()) &&
                    Text(buf, bytes.size()) == bytes, "project identity or bytes");
    }

    void remove_saved() {
        verify(saved);
        require(!unlinkat(dir, project, 0) && !rmdir(path.c_str()), "remove owned scratch");
        path.clear();
    }

    ~Project() {
        if (file >= 0) close(file);
        if (dir >= 0) close(dir);
        if (!path.empty()) std::fprintf(stderr, "WORKSPACE_RETAINED %s\n", path.c_str());
    }
};

struct Editor {
    pid_t pid = -1;
    int master = -1;
    struct stat binary{};

    void start(const Project &p) {
        require(!stat(nano, &binary) && S_ISREG(binary.st_mode), "installed GNU nano");
        winsize size{24, 100, 0, 0};
        pid = forkpty(&master, nullptr, nullptr, &size);
        require(pid >= 0, "forkpty");
        if (!pid) {
            if (fchdir(p.dir) || clearenv() || setenv("HOME", p.path.c_str(), 1) ||
                setenv("TERM", "xterm", 1) || setenv("LC_ALL", "C", 1))
                _exit(126);
            execl(nano, nano, "--ignorercfiles", "--restricted", project, (char *)nullptr);
            _exit(127);
        }
        require(!fcntl(master, F_SETFD, FD_CLOEXEC) &&
                    !fcntl(master, F_SETFL, O_NONBLOCK), "configure private terminal");
    }

    void live() const {
        // A direct unreaped child cannot have its PID reused. Also check its
        // executable, terminal ownership and that input echo is disabled.
        struct stat running{};
        termios tty{};
        int status;
        auto exe = "/proc/" + std::to_string(pid) + "/exe";
        require(waitpid(pid, &status, WNOHANG | WUNTRACED) == 0 &&
                    !stat(exe.c_str(), &running) && same(running, binary) &&
                    tcgetpgrp(master) == pid && !tcgetattr(master, &tty) &&
                    !(tty.c_lflag & (ECHO | ICANON)), "nano identity or tty mode");
    }

    void keys(Text keys) const {
        live();
        require(write(master, keys.data(), keys.size()) == ssize_t(keys.size()), "nano input");
    }

    void expect(Text token, const char *step) const {
        std::string output;
        auto end = Clock::now() + 8s;
        while (Clock::now() < end && output.size() < 65536) {
            pollfd fd{master, POLLIN, 0};
            int ready = poll(&fd, 1, 100);
            if (!ready || (ready < 0 && errno == EINTR)) continue;
            char chunk[4096];
            auto n = read(master, chunk, sizeof chunk);
            if (n < 0 && (errno == EAGAIN || errno == EINTR)) continue;
            require(n > 0, step);
            output.append(chunk, size_t(n));
            if (output.find(token) != std::string::npos) return;
        }
        throw step;
    }

    bool closed() {
        auto end = Clock::now() + 5s;
        while (Clock::now() < end) {
            int status;
            auto child = waitpid(pid, &status, WNOHANG);
            if (child == pid) {
                pid = -1;
                return WIFEXITED(status) && !WEXITSTATUS(status);
            }
            if (child < 0 && errno != EINTR) return false;
            usleep(20000);
        }
        return false;
    }

    ~Editor() {
        if (master >= 0) close(master);
        if (pid > 0 && !closed())
            std::fprintf(stderr, "WORKSPACE_EDITOR no confirmed clean exit\n");
    }
};

int foreground(bool self) {
    pid_t child = fork();
    require(child >= 0, "foreground fork");
    if (!child) {
        // All test descriptors are CLOEXEC. Only nano changed cwd or environment.
        if (self) execl("/usr/bin/true", "/usr/bin/true", (char *)nullptr);
        else execl(modes, modes, "--check-planetary-return", (char *)nullptr);
        _exit(127);
    }
    int status;
    pid_t result;
    do { result = waitpid(child, &status, 0); } while (result < 0 && errno == EINTR);
    require(result == child, "foreground wait");
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}
} // namespace

int main(int argc, char **argv) {
    bool self = argc == 2 && Text(argv[1]) == "--self-test";
    if (!self && argc != 1) return 64;
    int result = 0;
    try {
        require(getuid() == geteuid() && getgid() == getegid() && (self || getuid() == 1000),
                "desktop account");
        Project p;
        p.create();
        Editor editor;
        editor.start(p);
        editor.expect("command-project", "nano initial text");
        editor.keys("\005\r"); // Ctrl-E, Enter
        editor.keys(marker);
        editor.expect(marker, "nano draft");
        editor.live();
        p.verify(initial);
        std::fprintf(stderr, "WORKSPACE_BEFORE %s pid=%d draft=visible disk=original\n",
                     self ? "self-test" : "planetary", editor.pid);
        result = foreground(self);
        std::fprintf(stderr, "WORKSPACE_RETURN status=%d\n", result);
        p.verify(initial);
        editor.live();
        std::fprintf(stderr, "WORKSPACE_AFTER pid=%d disk=original\n", editor.pid);
        editor.keys("\023\030"); // Ctrl-S, Ctrl-X. Never retype the marker.
        require(editor.closed(), "save and exit nano");
        p.remove_saved();
        std::fprintf(stderr, "WORKSPACE_SAVED bytes=%zu exact=1 editor_exit=0 removed=1\n",
                     saved.size());
        return result;
    } catch (const char *step) {
        std::fprintf(stderr, "WORKSPACE_FAILED %s\n", step);
        return result ? result : 1;
    }
}
