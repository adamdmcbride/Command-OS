// Validate one serial capture, including delayed checks of the system manager.
#include <array>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>
#include <set>
int main(int argc, char** argv) {
    if (argc != 2) return 64;
    std::ifstream log(argv[1]);
    if (!log) return 66;
    std::set<std::string> missing{
        "x86_64", "UEFI", "systemd", "Command OS", "SteamOS", "desktop payload",
        "Omarchy shell", "Hyprland executes", "desktop launcher", "x86 loader", "root write"
    };
    constexpr std::array<std::string_view, 5> markers{
        "COMMAND early x86_64", "COMMAND matched VM root ", "COMMAND VM PASS",
        "Welcome to Hyprland!", "COMMAND LATE PASS"
    };
    std::set<std::string> intel{
        "COMMAND Linux 7.4.0-rc7-command-intel", "COMMAND BOARD INVENTORY COMPLETE",
        "PASS 64-bit Vulkan loader 1.4.371, HasVK instance 1.3.363",
        "PASS 32-bit Vulkan loader 1.4.371, HasVK instance 1.3.363",
        "OpenGL 4.6 (Core Profile) Mesa 26.3.2", "PASS 256 GL pixels",
        "Vulkan device llvmpipe", "PASS 4096 Vulkan transfer bytes", "COMMAND GRAPHICS PASS",
        "pass=1 filter=linear n=72 clamped=0 blended=72 gl_error=0",
        "measurement=complete toggle_test=run", "COMMAND CUBE PASS result=0",
        "/dev/zram0 zstd", "Result=success"
    };
    unsigned samples=0;
    size_t next = 0;
    bool failed = false;
    std::string line;
    while (std::getline(log, line)) {
        while (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.contains("filter=") && line.contains("n=72") && line.ends_with("gl_error=0")) ++samples;
        for(auto it=intel.begin();it!=intel.end();){
            if (line.contains(*it)) it=intel.erase(it); else ++it;
        }
        if (line.contains("COMMAND FAIL") || line.contains("COMMAND VM FAIL") ||
            line.contains("FAILED") || line.contains("Kernel panic")) {
            std::cerr << "Failure in serial capture\n";
            failed = true;
        }
        for (size_t i = 0; i < markers.size(); ++i) {
            if (!line.contains(markers[i])) continue;
            if (next != i || (i == 2 && !missing.empty())) failed = true;
            ++next;
        }
        constexpr std::string_view key = "COMMAND PASS ";
        auto pos = line.find(key);
        if (pos != std::string::npos && (next != 2 || !missing.erase(line.substr(pos + key.size())))) {
            std::cerr << "Unexpected or repeated guest check\n";
            failed = true;
        }
    }
    for (const auto& name : missing) std::cerr << "Missing check: " << name << '\n';
    if (next < markers.size()) std::cerr << "Missing marker: " << markers[next] << '\n';
    for (const auto& name : intel) std::cerr << "Missing Intel check: " << name << '\n';
    if (!intel.empty() || samples!=6) return 1;
    if (!log.eof() || failed || next != markers.size() || !missing.empty()) return 1;
    std::cout << "PASS one x86_64 boot, 11 boot checks, Mesa GL/Vulkan readbacks, 32/64-bit HasVK load, 432 GLX samples and late service check\n";
}

