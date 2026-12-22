// Link with early.cpp compiled with -Dmain=early_main. Run under unshare -rmf.
// The caller supplies a disposable chroot with the staged tree at /command-run.
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <sys/mount.h>
#include <unistd.h>

bool moveRun();
bool runtimeCooling();
void publishRun();
namespace fs = std::filesystem;

int main(int argc, char **argv) try {
    if (argc != 3 || getuid() != 0 || chroot(argv[1]) || chdir("/") ||
        !fs::is_regular_file("/command-run/MANIFEST") || fs::exists("/proc") ||
        fs::exists("/run") || fs::exists("/newroot"))
        return 64;
    std::string layout = argv[2];
    if (layout != "early" && layout != "late" && layout != "both" && layout != "plain")
        return 64;
    fs::create_directory("/run");
    fs::create_directories("/newroot/run");
    auto prepare = [](const char *path) {
        if (mount("tmpfs", path, "tmpfs", MS_NODEV | MS_NOSUID, "mode=0755"))
            throw std::runtime_error("mount");
        std::ofstream(fs::path(path) / "command-cooling.request") << path;
    };
    if (layout == "early" || layout == "both") prepare("/run");
    if (layout == "late" || layout == "both") prepare("/newroot/run");
    auto marker = [](const char *path) {
        std::string value;
        std::ifstream(fs::path(path) / "command-cooling.request") >> value;
        return value;
    };
    if (layout == "both") {
        if (moveRun() || errno != EBUSY || marker("/run") != "/run" ||
            marker("/newroot/run") != "/newroot/run")
            throw std::runtime_error("conflicting mounts hidden");
    } else {
        if (!moveRun()) throw std::runtime_error("move");
        std::ofstream("/command-cooling") << "inert test fixture";
        std::ofstream("/command-cooling.service") << "service fixture";
        if (!runtimeCooling()) throw std::runtime_error("cooling runtime");
        publishRun();
        std::string payload;
        std::getline(std::ifstream("/newroot/run/command-cooling"), payload);
        if (payload != "inert test fixture" || access("/newroot/run/command-cooling", X_OK) ||
            !fs::equivalent("/newroot/run/systemd/system/command-cooling.service",
                            "/newroot/run/systemd/system/multi-user.target.wants/command-cooling.service"))
            throw std::runtime_error("cooling payload lost");
        if (!fs::is_empty("/run") || marker("/newroot/run") !=
            (layout == "early" ? "/run" : layout == "late" ? "/newroot/run" : ""))
            throw std::runtime_error("cooling state lost");
        for (auto &entry : fs::recursive_directory_iterator("/command-run")) {
            auto dest = "/newroot/run" / entry.path().lexically_relative("/command-run");
            if (entry.is_symlink()) {
                if (fs::read_symlink(dest) != fs::read_symlink(entry.path()))
                    throw std::runtime_error("unit link changed");
            } else if (entry.is_regular_file() &&
                       (fs::file_size(dest) != entry.file_size() ||
                        fs::status(dest).permissions() != entry.status().permissions()))
                throw std::runtime_error("file or mode mismatch");
        }
    }
    std::cout << "PASS /run " << layout << '\n';
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
