// Linux read-only observer for command-fan-max. The wrapper alone owns
// cooling policy, corrections, the lock and the child's wait status.
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <poll.h>
#include <string>
#include <string_view>
#include <sys/syscall.h>
#include <unistd.h>

namespace {
enum Result { finished, drift, fallback };

bool still_child(int pid) {
    std::ifstream status("/proc/" + std::to_string(pid) + "/status");
    std::string key;
    while (status >> key) {
        if (key == "PPid:") {
            int parent;
            return (status >> parent) && parent == getppid() && parent > 1;
        }
        std::getline(status, key);
    }
    return false;
}

std::string read_field(const std::string &path) {
    std::ifstream file(path);
    std::string value;
    if (!std::getline(file, value) || file.peek() != EOF) return {};
    return value;
}

bool held(const std::string &zone, const std::string &fan) {
    if (read_field(zone + "/policy") != "user_space" ||
        read_field(fan + "/type") != "pwm-fan") return false;
    const auto max = read_field(fan + "/max_state");
    return !max.empty() && max.front() >= '1' && max.front() <= '9' &&
           max.find_first_not_of("0123456789") == std::string::npos &&
           read_field(fan + "/cur_state") == max;
}
}

int main(int argc, char **argv) {
    if (argc != 5) return fallback;
    std::string_view id(argv[1]);
    int pid = 0;
    const auto parsed = std::from_chars(id.data(), id.data() + id.size(), pid);
    if (parsed.ec != std::errc{} || parsed.ptr != id.data() + id.size() || pid <= 1)
        return fallback;
    char *end;
    const double seconds = std::strtod(argv[2], &end);
    if (*end || !std::isfinite(seconds) || seconds < 0.001 || seconds > 60)
        return fallback;

    pollfd child{static_cast<int>(syscall(SYS_pidfd_open, pid, 0)), POLLIN, 0};
    // Pin before checking parentage. A short command may already have exited.
    if (child.fd < 0 || !still_child(pid)) return fallback;
    const int ms = static_cast<int>(seconds * 1000);
    for (;;) {
        const int n = poll(&child, 1, ms);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 || (child.revents & (POLLERR | POLLNVAL))) return fallback;
        if (n > 0) return child.revents & (POLLIN | POLLHUP) ? finished : fallback;
        if (!held(argv[3], argv[4])) return drift;
    }
}
