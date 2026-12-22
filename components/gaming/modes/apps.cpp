#include "apps.hpp"
#include "session.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace modes {
namespace {
using detail::AppHost;
using Text = std::string_view;
constexpr char game[] = "/usr/local/lib/command-os/command-battle";

Invocation missing(const char *why) { return {{}, why}; }

struct File {
    int fd;
    explicit File(int f = -1) : fd(f) {}
    File(const File &) = delete;
    File &operator=(const File &) = delete;
    ~File() {
        if (fd >= 0)
            close(fd);
    }
};

bool trusted(int fd, unsigned owner, bool directory) {
    struct stat s{};
    if (fd < 0 || fstat(fd, &s) || s.st_uid != owner || (s.st_mode & 0022))
        return false;
    if (directory)
        return S_ISDIR(s.st_mode);
    return S_ISREG(s.st_mode) && s.st_size > 0 && s.st_nlink == 1 &&
           !(s.st_mode & (S_ISUID | S_ISGID));
}

constexpr int flags = O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW;

// Only fixed paths enter this walk. No link can redirect a system command
// through the desktop user's home, or a project creation outside that home.
int open_path(const AppHost &host, Text path, bool executable = false) {
    const auto home = host.seat.home;
    if (!path.starts_with('/') || !trusted(host.root, host.system, true))
        return -1;
    int parent = host.root;
    size_t begin = 1;
    for (;;) {
        size_t end = path.find('/', begin);
        bool directory = end != Text::npos || path == home;
        const auto prefix = path.substr(0, end);
        const auto owner = prefix == home || (prefix.starts_with(home) && prefix[home.size()] == '/')
                               ? host.user : host.system;
        std::string name(path.substr(begin, end - begin));
        int fd = openat(parent, name.c_str(), flags | (directory ? O_DIRECTORY : 0));
        bool ok = trusted(fd, owner, directory) &&
                  (!executable || directory || !faccessat(parent, name.c_str(), X_OK, 0));
        if (parent != host.root)
            close(parent);
        if (!ok) {
            if (fd >= 0)
                close(fd);
            return -1;
        }
        if (end == Text::npos)
            return fd;
        begin = end + 1;
        parent = fd;
    }
}

bool program(const AppHost &host, Text path) { return File(open_path(host, path, true)).fd >= 0; }

bool native_entry(const AppHost &host, Text path) {
    File file(open_path(host, path, true));
    std::array<unsigned char, 20> h{};
    // The old shell entry at the same path opens Deck. Require a 64-bit
    // little-endian ARM executable or PIE before offering the Game route.
    return file.fd >= 0 && read(file.fd, h.data(), h.size()) == 20 &&
           h[0] == 0x7f && h[1] == 'E' && h[2] == 'L' && h[3] == 'F' && h[4] == 2 &&
           h[5] == 1 && h[6] == 1 && (h[16] == 2 || h[16] == 3) && !h[17] &&
           h[18] == 183 && !h[19];
}

Invocation project_folder(const AppHost &host, bool create) {
    if (!program(host, "/usr/bin/dolphin"))
        return missing("Dolphin unavailable");
    File dir(open_path(host, host.seat.home));
    const auto projects = std::string(host.seat.home) + "/Projects";
    if (dir.fd < 0)
        return missing("Check home folder access");
    struct stat s{};
    if (fstatat(dir.fd, "Projects", &s, AT_SYMLINK_NOFOLLOW)) {
        if (errno != ENOENT || faccessat(dir.fd, ".", W_OK | X_OK, 0))
            return missing("Check Projects permissions");
        if (!create)
            return {{"/usr/bin/dolphin", projects}, {}};
        if (mkdirat(dir.fd, "Projects", 0700) && errno != EEXIST)
            return missing("Could not create Projects");
    }
    File folder(openat(dir.fd, "Projects", flags | O_DIRECTORY));
    if (!trusted(folder.fd, host.user, true) || faccessat(folder.fd, ".", R_OK | X_OK, 0))
        return missing("Check Projects folder");
    return {{"/usr/bin/dolphin", projects}, {}};
}

bool local_model(const AppHost &host, Text model) {
    File file(open_path(host, model));
    // Read just the GGUF header. llama-cli validates the actual tensor data.
    std::array<unsigned char, 24> h{};
    struct stat s{};
    return file.fd >= 0 && !fstat(file.fd, &s) && s.st_size > 24 &&
           read(file.fd, h.data(), h.size()) == 24 &&
           h[0] == 'G' && h[1] == 'G' && h[2] == 'U' && h[3] == 'F' &&
           (h[4] == 2 || h[4] == 3) && !h[5] && !h[6] && !h[7] &&
           std::any_of(h.begin() + 8, h.begin() + 16, [](auto x) { return x != 0; }) &&
           std::any_of(h.begin() + 16, h.end(), [](auto x) { return x != 0; });
}

Invocation assistant(const AppHost &host) {
    if (!program(host, "/usr/bin/konsole"))
        return missing("Konsole unavailable");
    if (!program(host, "/usr/bin/env") || !program(host, "/usr/bin/nice") ||
        !program(host, "/usr/bin/llama-cli"))
        return missing("Local llama-cli unavailable");
    const auto home = std::string(host.seat.home);
    const auto model = home + "/Models/assistant.gguf";
    if (!local_model(host, model))
        return missing("Check ~/Models/assistant.gguf");
    // Keep the session environment for Konsole. Clear all model, URL, RPC
    // and backend overrides before starting the interactive CLI.
    return {{"/usr/bin/konsole", "--separate", "--hold", "-e",
             "/usr/bin/env", "-i", "HOME=" + home, "PATH=/usr/bin:/bin",
             "LANG=C.UTF-8", "TERM=xterm-256color",
             "/usr/bin/nice", "-n", "10", "/usr/bin/llama-cli",
             "--offline", "--model", model, "--no-mmproj", "--device", "none",
             "--gpu-layers", "0", "--threads", "2", "--threads-batch", "2",
             "--ctx-size", "2048", "--poll", "0"}, {}};
}

bool local_display(const AppHost &host) {
    auto digits = [](Text s) { return !s.empty() && s.find_first_not_of("0123456789") == Text::npos; };
    Text name = host.display;
    if (!name.starts_with(':'))
        return false;
    name.remove_prefix(1);
    const auto dot = name.find('.');
    const Text auth = host.authority;
    return digits(name.substr(0, dot)) && (dot == Text::npos || digits(name.substr(dot + 1))) &&
           (auth.empty() || (auth.starts_with("/run/user/1000/") && !auth.ends_with('/') &&
                             auth.find("..") == Text::npos));
}

// A negative availability screen for the existing Pi policy, never an
// authorization. Only offer a request for the canonical Command profile.
// The native entry and Studio selector still verify the entire package.
bool game_profile(const AppHost &host) {
    File file(open_path(host, "/etc/command-os/studio48-pi.json"));
    std::array<char, 16384> buf{};
    ssize_t n = file.fd < 0 ? -1 : read(file.fd, buf.data(), buf.size());
    if (n <= 0 || size_t(n) == buf.size())
        return false;
    std::string s(buf.data(), n);
    if (s.find('\\') != Text::npos)
        return false;
    std::erase_if(s, [](char c) { return c == ' ' || c == '\r' || c == '\n' || c == '\t'; });
    auto field = [&](Text key, Text value) {
        size_t at = s.find(key);
        if (at == Text::npos || at == 0 || (s[at - 1] != ',' && s[at - 1] != '{') ||
            s.find(key, at + key.size()) != Text::npos)
            return false;
        Text tail = Text(s).substr(at + key.size());
        return tail.starts_with(value) && tail.size() > value.size() &&
               (tail[value.size()] == ',' || tail[value.size()] == '}');
    };
    return s.starts_with('{') && s.ends_with('}') && field("\"app\":", "\"Command\"") &&
           field("\"target\":", "\"linux-arm64-pi5\"") && field("\"mesa_vulkan\":", "true");
}

Invocation command_game(const AppHost &host) {
    if (!native_entry(host, game))
        return missing("Native Game launcher unavailable");
    if (!game_profile(host))
        return missing("Pi game approval unavailable");
    for (auto name : {"/etc/command-os/studio48-source.json", "/etc/command-os/studio48-files.sha256",
                      "/etc/command-os/studio48-native.sha256", "/etc/command-os/studio48-sim.sha256",
                      "/etc/command-os/studio48-display.sha256", "/usr/local/lib/command-os/studio48.py",
                      "/opt/command-os/studio48-pi/launch.py", "/opt/command-os/studio48-pi/command-game.json",
                      "/opt/command-os/studio48-pi/Command.pck"})
        if (File(open_path(host, name)).fd < 0)
            return missing("Game package incomplete");
    if (!program(host, "/usr/local/bin/command-os-graphics") ||
        !native_entry(host, "/opt/command-os/studio48-pi/Command"))
        return missing("Check Game and graphics tools");
    if (!local_display(host))
        return missing("Game needs a local X display");
    return {{game, "play"}, {}};
}

Invocation resolve(App app, bool create) {
    if (!supports_live_session(seat()))
        return missing("Requires a Command desktop");
    auto env = [](const char *key) -> Text {
        auto value = std::getenv(key);
        return value ? value : "";
    };
    if (getuid() != 1000 || geteuid() != 1000 || getgid() != getegid() || env("HOME") != seat().home)
        return missing("Use the Command desktop account");
    File root(open("/", flags | O_DIRECTORY));
    return detail::plan_app({root.fd, 0, 1000, env("DISPLAY"), env("XAUTHORITY"), seat()}, app, create);
}
} // namespace

Invocation detail::plan_app(const AppHost &host, App app, bool create_projects) {
    switch (app) {
    case App::Studio:
        return missing("Linux Studio editor unavailable");
    case App::Game:
        if (host.seat.intel())
            return missing("Pi game package only");
        return command_game(host);
    case App::Projects:
        return project_folder(host, create_projects);
    case App::Assistant:
        return assistant(host);
    }
    return missing("Unknown app");
}

Invocation resolve_app(App app) { return resolve(app, false); }
Invocation resolve_projects_on_launch() { return resolve(App::Projects, true); }
} // namespace modes
