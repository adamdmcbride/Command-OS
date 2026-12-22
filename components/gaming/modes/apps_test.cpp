#include "apps.hpp"
#include "session.hpp"

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

namespace {
namespace fs = std::filesystem;
using modes::App;
using modes::Invocation;
using modes::detail::AppHost;
using modes::detail::plan_app;

int checks;
void require(bool ok) {
    if (!ok)
        throw std::runtime_error("failed check " + std::to_string(checks + 1));
    ++checks;
}
void unavailable(const Invocation &call) {
    require(call.argv.empty() && !call.unavailable.empty());
}
void matches(const Invocation &call, std::vector<std::string> expected) {
    require(call.argv == expected && call.unavailable.empty());
}

struct Sandbox {
    fs::path base;
    int root;
    Sandbox() {
        auto name = (fs::temp_directory_path() / "command-apps-XXXXXX").string();
        if (!mkdtemp(name.data()))
            throw std::runtime_error("mkdtemp");
        base = name;
        root = open(name.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        require(root >= 0);
    }
    ~Sandbox() {
        close(root);
        std::error_code ec;
        fs::remove_all(base, ec);
    }
    void put(const char *file, const std::string &bytes = "stub", int mode = 0755) {
        const auto path = base / file;
        fs::create_directories(path.parent_path());
        std::ofstream f(path, std::ios::binary);
        f << bytes;
        f.close();
        if (!f || chmod(path.c_str(), mode))
            throw std::runtime_error("fixture write");
    }
};

void work(Sandbox &s, const AppHost &host) {
    const auto projects = s.base / "home/steamos/Projects";
    fs::create_directories(projects.parent_path());
    unavailable(plan_app(host, App::Studio));
    unavailable(plan_app(host, App::Projects, true));
    require(!fs::exists(projects));
    s.put("usr/bin/dolphin");
    const std::vector<std::string> browse{"/usr/bin/dolphin", "/home/steamos/Projects"};
    matches(plan_app(host, App::Projects), browse);
    require(!fs::exists(projects));
    matches(plan_app(host, App::Projects, true), browse);
    require(fs::is_directory(projects) && (fs::status(projects).permissions() & fs::perms::all) ==
                                               fs::perms::owner_all);
    s.put("home/steamos/Projects/keep", "preserved");
    matches(plan_app(host, App::Projects, true), browse);
    require(fs::file_size(projects / "keep") == 9);
    fs::rename(projects, s.base / "other");
    fs::create_directory_symlink(s.base / "other", projects);
    unavailable(plan_app(host, App::Projects, true));
    require(fs::is_symlink(projects) && fs::file_size(projects / "keep") == 9);
    fs::remove(projects);
    s.put("home/steamos/Projects", "preserved");
    unavailable(plan_app(host, App::Projects, true));
    require(fs::file_size(projects) == 9);
    auto wrong = host;
    ++wrong.user;
    unavailable(plan_app(wrong, App::Projects));
}

void assistant(Sandbox &s, const AppHost &host) {
    for (auto path : {"usr/bin/konsole", "usr/bin/env", "usr/bin/nice", "usr/bin/llama-cli"}) {
        unavailable(plan_app(host, App::Assistant));
        s.put(path);
    }
    unavailable(plan_app(host, App::Assistant));
    const char *name = "home/steamos/Models/assistant.gguf";
    std::string header(64, 0);
    header.replace(0, 4, "GGUF");
    header[4] = 3;
    header[8] = header[16] = 1;
    s.put("home/steamos/Models/other.gguf", header);
    unavailable(plan_app(host, App::Assistant));
    for (int i : {0, 4, 8, 16}) {
        auto bad = header;
        bad[i] = 0;
        s.put(name, bad);
        unavailable(plan_app(host, App::Assistant));
    }
    s.put(name, header.substr(0, 24));
    unavailable(plan_app(host, App::Assistant));
    s.put(name, header, 0600);
    const std::vector<std::string> chat{
        "/usr/bin/konsole", "--separate", "--hold", "-e", "/usr/bin/env", "-i",
        "HOME=/home/steamos", "PATH=/usr/bin:/bin", "LANG=C.UTF-8", "TERM=xterm-256color",
        "/usr/bin/nice", "-n", "10", "/usr/bin/llama-cli", "--offline", "--model",
        "/home/steamos/Models/assistant.gguf", "--no-mmproj", "--device", "none", "--gpu-layers",
        "0", "--threads", "2", "--threads-batch", "2", "--ctx-size", "2048", "--poll", "0"};
    matches(plan_app(host, App::Assistant), chat);
    fs::remove(s.base / name);
    fs::create_symlink("other.gguf", s.base / name);
    unavailable(plan_app(host, App::Assistant));
    fs::remove(s.base / name);
    s.put(name, header);
    s.put("usr/bin/llama-cli", "stub", 0777);
    unavailable(plan_app(host, App::Assistant));
    s.put("usr/bin/llama-cli", "stub", 0644);
    unavailable(plan_app(host, App::Assistant));
    s.put("usr/bin/llama-cli");
    fs::rename(s.base / "usr/bin", s.base / "usr/saved");
    fs::create_directory_symlink("saved", s.base / "usr/bin");
    unavailable(plan_app(host, App::Assistant));
    fs::remove(s.base / "usr/bin");
    fs::rename(s.base / "usr/saved", s.base / "usr/bin");
}

void game(Sandbox &s, const AppHost &host) {
    const char *entry = "usr/local/lib/command-os/command-battle";
    const char *policy = "etc/command-os/studio48-pi.json";
    std::string elf(64, 0);
    elf.replace(0, 4, "\177ELF");
    elf[4] = 2;
    elf[5] = elf[6] = 1;
    elf[16] = 3;
    elf[18] = static_cast<char>(183);
    s.put(entry, elf);
    s.put("usr/local/bin/command-os-graphics");
    s.put("opt/command-os/studio48-pi/Command", elf);
    s.put(policy, R"({"app":"Command","target":"linux-arm64-pi5","mesa_vulkan":true})");
    for (auto name : {"etc/command-os/studio48-source.json", "etc/command-os/studio48-files.sha256",
                      "etc/command-os/studio48-native.sha256", "etc/command-os/studio48-sim.sha256",
                      "etc/command-os/studio48-display.sha256", "usr/local/lib/command-os/studio48.py",
                      "opt/command-os/studio48-pi/launch.py", "opt/command-os/studio48-pi/command-game.json",
                      "opt/command-os/studio48-pi/Command.pck"}) {
        unavailable(plan_app(host, App::Game));
        s.put(name);
    }
    matches(plan_app(host, App::Game), {"/usr/local/lib/command-os/command-battle", "play"});
    auto display = host;
    for (auto value : {"", "remote:0", ":..", ":1.x"}) {
        display.display = value;
        unavailable(plan_app(display, App::Game));
    }
    display.display = host.display;
    display.authority = "/run/command-kde/Xauthority";
    unavailable(plan_app(display, App::Game));
    s.put(entry, "#!/bin/bash\n");
    unavailable(plan_app(host, App::Game));
    elf[18] = 62;
    s.put(entry, elf);
    unavailable(plan_app(host, App::Game));
    elf[18] = static_cast<char>(183);
    s.put(entry, elf);
    for (auto value : {"false", "1", "\"true\"", "true,\"mesa_vulkan\":false"}) {
        s.put(policy, std::string(R"({"app":"Command","target":"linux-arm64-pi5","mesa_vulkan":)") +
                          value + "}");
        unavailable(plan_app(host, App::Game));
    }
    unavailable(plan_app(host, App::Studio));
}
} // namespace

int main() try {
    umask(0077);
    Sandbox sandbox;
    AppHost host{sandbox.root, getuid(), getuid(), ":0.0", "/run/user/1000/Xauthority", modes::pi_seat};
    work(sandbox, host);
    assistant(sandbox, host);
    game(sandbox, host);
    AppHost mac{sandbox.root, getuid(), getuid(), ":0", "", modes::mac_seat};
    unavailable(plan_app(mac, App::Game));
    unavailable(plan_app(mac, App::Assistant));
    unavailable(plan_app(mac, App::Projects, true));
    fs::create_directories(sandbox.base / "home/deck/Models");
    fs::copy_file(sandbox.base / "home/steamos/Models/assistant.gguf",
                  sandbox.base / "home/deck/Models/assistant.gguf");
    const auto chat = plan_app(mac, App::Assistant);
    auto expected = plan_app(host, App::Assistant).argv;
    require(expected.size() > 16 && expected[15] == "--model");
    expected[6] = "HOME=/home/deck";
    expected[16] = "/home/deck/Models/assistant.gguf";
    matches(chat, expected);
    matches(plan_app(mac, App::Projects, true), {"/usr/bin/dolphin", "/home/deck/Projects"});
    require(fs::is_directory(sandbox.base / "home/deck/Projects"));
    fs::remove(sandbox.base / "home/deck/Projects");
    fs::create_directory_symlink(sandbox.base / "other", sandbox.base / "home/deck/Projects");
    unavailable(plan_app(mac, App::Projects, true));
    std::cout << "Application plans passed " << checks << " fixture checks\n";
    return 0;
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
