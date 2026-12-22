// Run from the Command OS Intel artifact directory in the M5 Linux builder.
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <sys/wait.h>
#include <unistd.h>
namespace fs = std::filesystem;
int main() try {
    const auto image = fs::canonical("Command-OS-Intel-7.4-rc7-Mesa-26.3.2-vm.qcow2");
    if (!fs::is_regular_file(image) || getuid() == 0)
        throw std::runtime_error("Run as an unprivileged user on a regular image");
    char temp[] = "/var/tmp/command74.XXXXXXXX";
    if (!mkdtemp(temp)) throw std::runtime_error("Cannot create temporary directory");
    fs::current_path(temp);
    std::cout << temp << std::endl;
    fs::copy_file("/usr/share/OVMF/OVMF_VARS_4M.fd", "vars.fd");
    const pid_t child = fork();
    if (child == 0) {
        execlp("qemu-img", "qemu-img", "create", "-q", "-f", "qcow2", "-F",
               "qcow2", "-b", image.c_str(), "test.qcow2", nullptr);
        _exit(127);
    }
    int status = 0;
    if (child < 0 || waitpid(child, &status, 0) != child ||
        !WIFEXITED(status) || WEXITSTATUS(status))
        throw std::runtime_error("Cannot create overlay");
    execlp("qemu-system-x86_64", "qemu-system-x86_64", "-machine", "q35,accel=tcg",
           "-cpu", "Haswell-noTSX,-pcid,-tsc-deadline,-invpcid", "-smp", "4",
           "-m", "4096", "-vga", "none", "-device", "virtio-vga,xres=1280,yres=800",
           "-display", "none", "-serial", "file:console.log",
           "-monitor", "unix:monitor,server=on,wait=off", "-nic", "none", "-no-reboot",
           "-drive", "if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd",
           "-drive", "if=pflash,format=raw,file=vars.fd",
           "-drive", "if=virtio,format=qcow2,file=test.qcow2",
           "-device", "qemu-xhci", "-device", "usb-kbd", "-device", "usb-tablet", nullptr);
    throw std::runtime_error("QEMU failed to start");
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}

