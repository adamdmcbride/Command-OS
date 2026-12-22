// Isolated Gamescope stand-in. A listening socket alone must never confirm tty2.
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

int main(int argc, char **argv) {
    if (argc >= 2 && !strcmp(argv[1], "-R")) { ++argv; --argc; }
    if (argc < 4) return 64;
    namespace fs = std::filesystem;
    const fs::path report(argv[1]);
    const std::string fault(argv[2]);
    if (!report.is_absolute() || report.parent_path() != getenv("XDG_RUNTIME_DIR")) return 65;
    if (fault != "wrong-peer" && prctl(PR_SET_NAME, "gamescope-wl")) return 66;
    const auto path = report.parent_path() / "gamescope-1";
    sockaddr_un address{};
    if (path.native().size() >= sizeof address.sun_path) return 67;
    address.sun_family = AF_UNIX;
    std::strcpy(address.sun_path, path.c_str());
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0 || bind(fd, reinterpret_cast<sockaddr *>(&address), sizeof address) ||
        listen(fd, 32)) return 68;
    // Mirror Gamescope's O_WRONLY open without O_CREAT.
    int out = open(report.c_str(), O_WRONLY | O_CLOEXEC);
    if (out < 0) return 69;
    if (fault == "partial") dprintf(out, ":9 gamescope-1");
    else if (fault == "malformed") dprintf(out, "broken gamescope-1\n");
    else if (fault == "absent") dprintf(out, ":9 gamescope-0\n");
    else if (fault != "noready") dprintf(out, ":9 gamescope-1\n");
    close(out);
    const auto parent = getpid();
    auto pid = fork();
    if (pid < 0) return 70;
    if (!pid) {
        if (prctl(PR_SET_PDEATHSIG, SIGKILL) || getppid() != parent) _exit(71);
        execvp(argv[3], argv + 3);
        _exit(72);
    }
    int status;
    while (waitpid(pid, &status, 0) < 0) if (errno != EINTR) return 73;
    return 0;
}
