// Prepare a verified Intel /run tree from the checkout root.
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;
using fs::path;
using std::string;
using std::vector;
using std::runtime_error;
static const path base = "components/intel/macbookpro11/run";
static const path omarchy = "components/omarchy/files";

static void run(vector<string> args, const path& cwd = {}, const path& output = {}) {
    vector<char*> argv;
    for (auto& arg : args) argv.push_back(arg.data());
    argv.push_back(nullptr);
    pid_t pid = fork();
    if (pid < 0) throw runtime_error("fork failed");
    if (pid == 0) {
        if (!cwd.empty() && chdir(cwd.c_str())) _exit(126);
        if (!output.empty()) {
            int fd = open(output.c_str(), O_CREAT | O_WRONLY | O_EXCL, 0600);
            if (fd < 0 || dup2(fd, STDOUT_FILENO) < 0) _exit(126);
            if (fd != STDOUT_FILENO) close(fd);
        }
        execvp(argv[0], argv.data());
        _exit(127);
    }
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR) throw runtime_error("waitpid failed");
    if (!WIFEXITED(status) || WEXITSTATUS(status)) throw runtime_error(args.front() + " failed");
}

static string read_file(const path& file) {
    std::ifstream input(file, std::ios::binary);
    if (!input) throw runtime_error("cannot read " + file.string());
    return string(std::istreambuf_iterator<char>(input), {});
}

// Use lexical names (including ./) and GNU escaping for systemd mount names.
// Never include symlink targets or the manifest itself in the inventory.
static size_t inventory(const path& tree, const path& dest) {
    vector<string> args{"sha256sum"};
    for (const auto& entry : fs::recursive_directory_iterator(tree)) {
        if (fs::is_regular_file(entry.symlink_status()) && entry.path() != tree / "MANIFEST")
            args.push_back("./" + entry.path().lexically_relative(tree).string());
    }
    if (args.size() == 1) throw runtime_error("empty base tree");
    std::sort(args.begin() + 1, args.end());
    run(args, tree, dest);
    return args.size() - 1;
}

static void desktop(const path& tree) {
    auto install = [&](const path& source, const path& relative, int mode = 0644) {
        auto dest = tree / relative;
        fs::create_directories(dest.parent_path());
        // The build account can have umask 077. The desktop must traverse these.
        for (auto dir = dest.parent_path(); dir != tree; dir = dir.parent_path())
            fs::permissions(dir, fs::perms(0755));
        if (!fs::copy_file(source, dest)) throw runtime_error("cannot install " + relative.string());
        fs::permissions(dest, fs::perms(mode));
    };
    const auto generator = tree.parent_path() / "emit-intel-session";
    const auto wrapper = tree.parent_path() / "omarchy-wrapper";
    auto compiler = std::getenv("HOSTCXX");
    run({compiler ? compiler : "c++", "-std=c++20", "components/intel/src/desktop.cpp", "-o", generator});
    run({generator, "--emit-session", omarchy}, {}, wrapper);
    fs::remove(generator);
    if (!fs::file_size(wrapper)) throw runtime_error("empty Intel session wrapper");
    install(wrapper, "command-os/bin/command-omarchy-session", 0755);
    fs::remove(wrapper);
    const path mount = R"(usr-bin-command\x2domarchy\x2dsession.mount)";
    const path units = "systemd/system";
    install(base / "omarchy-session.mount", units / mount);
    fs::create_symlink(".." / mount, tree / units / "local-fs.target.wants" / mount);
    const path target = "command-os/omarchy";
    for (auto tool : {"uwsm-app", "systemd-run", "command-omarchy-ready"})
        install(omarchy / tool, target / tool, 0755);
    for (auto asset : {"omarchy-session.lua", "share/applications/command-modes.desktop",
                       "share/applications/command-os-steam.desktop",
                       "share/applications/command-os-return-to-gaming.desktop"})
        install(omarchy / asset, target / asset);
    install(base / "command-steam-800p.desktop", target / "share/applications/command-steam-800p.desktop");
    install("components/gaming/modes/user/macbookpro11/command-modes.desktop",
            "command-os/share/applications/command-modes.desktop");
    for (string unit : {"command-omarchy-console", "command-seat"})
        install(base / (unit + ".conf"), units / (unit + ".service.d") / "60-command-modes.conf");
}

int main(int argc, char** argv) try {
    if (argc != 3) throw runtime_error("usage: stage-desktop NEW-OUTPUT X86_64-CXX");
    auto out = fs::absolute(argv[1]);
    if (!fs::create_directory(out)) throw runtime_error("output already exists");
    auto tree = out / "command-run.partial";
    auto index = out / "inventory";
    run({"bash", base / "stage-run.sh", tree, argv[2]});
    inventory(tree, index);
    if (read_file(index) != read_file(tree / "MANIFEST")) throw runtime_error("base manifest mismatch");
    fs::remove(index);
    for (auto tool : {"bin/command-os-session", "bin/command-game-quiet", "bin/command-steam-check",
                      "lib/command-desktop-ready"}) {
        auto file = tree / "command-os" / tool;
        std::array<char, 20> elf{};
        if (!fs::is_regular_file(fs::symlink_status(file)) ||
            !std::ifstream(file, std::ios::binary).read(elf.data(), elf.size()) ||
            !std::equal(elf.begin(), elf.begin() + 7, "\177ELF\2\1\1") || elf[18] != 62 || elf[19] != 0)
            throw runtime_error("expected x86-64 Linux tool " + file.string());
    }
    desktop(tree);
    auto count = inventory(tree, index);
    fs::permissions(index, fs::perms(0644));
    fs::rename(index, tree / "MANIFEST");
    run({"sha256sum", "--quiet", "-c", "MANIFEST"}, tree);
    fs::rename(tree, out / "command-run");
    std::cout << "Intel command-run with KDE and Omarchy, " << count << " files\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << "stage-desktop: " << error.what() << '\n';
    return 1;
}
