// SPDX-License-Identifier: GPL-2.0
// Test init only for the disposable virtio root in the boardup2 rehearsal.
#include <sys/reboot.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>
#include <cstdio>
#include <fstream>
#include <initializer_list>
#include <string>
#include <vector>

static bool run(std::initializer_list<const char *> args) {
    std::vector<char *> argv;
    for (auto arg : args) argv.push_back(const_cast<char *>(arg));
    argv.push_back(nullptr);
    auto pid = fork();
    if (!pid) {
        execv(argv[0], argv.data());
        _exit(126);
    }
    int state = 0;
    return pid > 0 && waitpid(pid, &state, 0) == pid &&
           WIFEXITED(state) && !WEXITSTATUS(state);
}

static bool expected(const std::string &release) {
    std::ifstream cmd("/proc/cmdline");
    unsigned marker = 0, match = 0, expected = 0;
    for (std::string word; cmd >> word;) {
        marker += word == "command.synthetic=internal2";
        match += word == "command.expect=" + release;
        expected += word.find("command.expect=") == 0;
    }
    return cmd.eof() && marker == 1 && match == 1 && expected == 1;
}

int main(int argc, char **argv) {
    const std::string base = "7.4.0-rc6-command-pi5-r28";
    utsname info{};
    if (uname(&info) || !expected(info.release)) return 64;
    const std::string release = info.release;
    const bool trial = release == base + "-boardup2";
    if (!trial && release != base) return 65;
    if (argc == 2 && std::string(argv[1]) == "early") {
        if (access("/root/synthetic-root", F_OK) || chdir("/")) return 66;
        const auto indexes = "/usr/lib/modules/" + base + "-boardup2";
        if ((access(indexes.c_str(), F_OK) == 0) != trial) return 67;
        if (!run({"/usr/bin/sha256sum", "-c", "/root/stock.sha"})) return 68;
        if (trial && !run({"/usr/bin/sha256sum", "-c", "/root/added.sha"})) return 69;
        for (const auto driver : {"loop","ext4","usb_storage","xhci_hcd","bcm2835_wdt"})
            if (!run({"/sbin/modprobe", driver})) return 70;
        std::printf("EARLY_INDEX_PASS %s %u\n", info.release, trial ? 34u : 20u);
        return 0;
    }

    if (getpid()!=1 || access("/synthetic-root", F_OK) || chdir("/lib/modules")) return 71;
    bool ok = !access("/run/command-carrier/var/lib/command-os/dual-boot/Command.img", R_OK) &&
              run({"/usr/bin/sha256sum", "--quiet", "-c", "/modules.sha"});
    if (ok) std::printf("ROOT_FILES_PASS %s 274\n", info.release);
    for (auto module : {"mq_deadline","kyber_iosched","bfq","btusb","btintel",
                        "btrtl","btmtk","raspberrypi_hwmon","hid_logitech_dj",
                        "hid_wiimote","uas"}) {
        if (!ok || !run({"/sbin/modprobe",module}) ||
            access((std::string("/sys/module/")+module).c_str(),F_OK)) {
            std::printf("LOAD_FAIL %s\n",module);
            ok = false;
            break;
        }
        std::printf("ROOT_LOAD %s\n",module);
    }
    std::puts(ok ? "SYNTHETIC_ROOT_PASS" : "SYNTHETIC_ROOT_FAIL");
    std::fflush(stdout);
    sync();
    reboot(RB_POWER_OFF);
    return 1;
}
