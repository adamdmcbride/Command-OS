// SPDX-License-Identifier: GPL-2.0
// Test-only init for the disposable virtio filesystem. Never package for Pi.
#include <sys/reboot.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>
#include <cstdio>
#include <fstream>
#include <string>
#include <initializer_list>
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

int main(int argc, char **argv) {
    std::string cmd;
    std::getline(std::ifstream("/proc/cmdline"), cmd);
    utsname info{};
    if (cmd.find("command.synthetic=bootpair1") == std::string::npos ||
        uname(&info) || std::string(info.release) != "7.4.0-rc6-command-pi5-r28-boardup1")
        return 64;
    if (argc == 2 && std::string(argv[1]) == "early") {
        if (chdir("/") || !run({"/usr/bin/sha256sum","-c","/root/early.sha"}) ||
            !run({"/sbin/modprobe","loop"}) || !run({"/sbin/modprobe","ext4"}) ||
            !run({"/sbin/modprobe","usb_storage"}) ||
            !run({"/sbin/modprobe","xhci_hcd"}) ||
            !run({"/sbin/modprobe","bcm2835_wdt"})) return 2;
        puts("EARLY_INDEX_PASS");
        return 0;
    }
    if (getpid()!=1 || access("/synthetic-root",F_OK)) return 65;
    bool ok = !access("/run/command-carrier/var/lib/command-os/dual-boot/Command.img",R_OK)
              && !chdir("/lib/modules/7.4.0-rc6-command-pi5-r28-boardup1")
              && run({"/usr/bin/sha256sum","--quiet","-c","/modules.sha"});
    if (ok) puts("ROOT_FILES_PASS 137");
    for (auto module : {"mq_deadline","kyber_iosched","bfq","btusb","btintel",
                        "btrtl","btmtk","raspberrypi_hwmon","hid_logitech_dj",
                        "hid_wiimote","uas"}) {
        if (!ok || !run({"/sbin/modprobe",module}) ||
            access((std::string("/sys/module/")+module).c_str(),F_OK)) {
            printf("LOAD_FAIL %s\n",module);
            ok=false;
            break;
        }
        printf("ROOT_LOAD %s\n",module);
    }
    puts(ok ? "SYNTHETIC_ROOT_PASS" : "SYNTHETIC_ROOT_FAIL");
    fflush(stdout);
    sync();
    reboot(RB_POWER_OFF);
    return 1;
}
