// Track only the supplied launcher and children in its process group.
#include <vector>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <thread>
#include <sys/wait.h>
#include <unistd.h>
#include <cstdlib>
#include <cerrno>
#include <csignal>
#include <sys/prctl.h>
#include <string_view>
struct Reading {
  int temp = 0, crit = 0, ac = -1, alarm = -1;
  bool ok() const {
    return temp >= 1000 && temp < 90000 && crit >= 95000 && temp < crit - 5000 && ac == 1 && alarm == 0;
  }
};
static int read_integer(const std::filesystem::path &p) {
  std::ifstream in(p);
  int n = -1;
  return in >> n ? n : -1;
}
static std::filesystem::path core_package() {
  std::error_code ec;
  for (auto &path : std::filesystem::directory_iterator("/sys/class/hwmon", ec)) {
    std::string kind, label;
    std::ifstream(path.path() / "name") >> kind;
    std::ifstream f(path.path() / "temp1_label");
    std::getline(f, label);
    if (kind == "coretemp" && label == "Package id 0")
      return path.path();
  }
  return {};
}
namespace fs = std::filesystem;
using namespace std::chrono;
int main(int argc, char **argv) {
  if (argc == 2 && std::string_view(argv[1]) == "--self-test") {
    if (!Reading{62000, 100000, 1, 0}.ok())
      return 1;
    for (auto bad : {Reading{90000, 100000, 1, 0}, Reading{55000, 100000, 0, 0},
                     Reading{55000, 100000, 1, 1}, Reading{-1, 100000, 1, 0}, Reading{55000, -1, 1, 0},
                     Reading{55000, 100000, -1, 0}, Reading{55000, 100000, 1, -1}})
      if (bad.ok())
        return 1;
    std::puts("PASS normal sample plus seven stop cases");
    return 0;
  }
  // Short smoke tests only. Leave full fractions to the campaign controller.
  if (argc < 4 || getuid() == 0)
    return 2;
  char *end{};
  long limit = strtol(argv[1], &end, 10);
  if (*end || limit < 1 || limit > 210)
    return 2;
  const auto path = core_package();
  if (path.empty())
    return 6;
  fs::path fan;
  for (const auto &dir : fs::directory_iterator("/sys/class/hwmon")) {
    std::string name;
    if ((std::ifstream(dir.path() / "name") >> name) && name == "applesmc")
      fan = dir.path();
  }
  if (fan.empty())
    return 6;
  int slowest = 10000, fastest = 0;
  auto sample = [&]() {
    int rpm = read_integer(fan / "fan1_input");
    slowest = std::min(slowest, rpm);
    fastest = std::max(fastest, rpm);
    if (rpm < 5800 || rpm > 6600 || read_integer(fan / "fan1_min") != 6199 ||
        read_integer(fan / "pwm1_enable") != 2) {
      std::fprintf(stderr, "Lost maximum fan speed, rpm=%d\n", rpm);
      return Reading{};
    }
    return Reading{read_integer(path / "temp1_input"), read_integer(path / "temp1_crit"),
                   read_integer("/sys/class/power_supply/ADP1/online"),
                   read_integer(path / "temp1_crit_alarm")};
  };
  auto first = sample();
  int max_temp = first.temp;
  if (!first.ok() || max_temp >= 66000) {
    std::fprintf(stderr, "Refusing start temp_mC=%d crit_mC=%d ac=%d alarm=%d\n", max_temp, first.crit,
                 first.ac, first.alarm);
    return 6;
  }
  const pid_t owner = getpid();
  bool hot = false, reserve = false;
  auto stop_at = steady_clock::now();
  pid_t child = fork();
  if (child < 0)
    return 3;
  if (!child) {
    if (setpgid(0, 0) != 0)
      _exit(126);
    if (prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || getppid() != owner)
      _exit(126);
    execvp(argv[3], argv + 3);
    perror("exec");
    _exit(127);
  }
  if (setpgid(child, child) < 0 && errno != EACCES && errno != ESRCH) {
    kill(child, SIGTERM);
    waitpid(child, nullptr, 0);
    return 4;
  }
  auto start = steady_clock::now();
  bool match = false, software = false, gl = false, stopped = false, killed = false;
  int status = 0;
  std::map<unsigned long long, unsigned long long> peak;
  unsigned samples = 0, active_samples = 0;
  std::ofstream clocks("clocks.tsv");
  if (!clocks) {
    kill(-child, SIGTERM);
    waitpid(child, nullptr, 0);
    return 4;
  }
  clocks << "ms\tmC\tcpu0_khz\tcpu1_khz\tgt_act_mhz\tgt_req_mhz\n";
  unsigned long long max_active = 0, max_resident = 0;
  pid_t worker = 0;
  for (;;) {
    auto result = waitpid(child, &status, WNOHANG);
    if (result == child)
      break;
    if (result < 0) {
      if (errno == EINTR)
        continue;
      return 4;
    }
    auto elapsed = steady_clock::now() - start;
    const auto r = sample();
    max_temp = std::max(max_temp, r.temp);
    if (samples >= 9) {
      clocks << duration_cast<milliseconds>(elapsed).count() << '\t' << r.temp << '\t'
             << read_integer("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq") << '\t'
             << read_integer("/sys/devices/system/cpu/cpu1/cpufreq/scaling_cur_freq") << '\t'
             << read_integer("/sys/class/drm/card0/gt/gt0/rps_act_freq_mhz") << '\t'
             << read_integer("/sys/class/drm/card0/gt/gt0/rps_cur_freq_mhz") << '\n';
    }
    if (!r.ok() && !hot) {
      std::fprintf(stderr, "Stop temp_mC=%d crit_mC=%d ac=%d alarm=%d\n", r.temp, r.crit, r.ac,
                   r.alarm);
      hot = true;
    }
    if (!stopped && samples % 8 == 0) {
      std::error_code ec;
      // A short run writes a small log and one QPA. Cap both and retain 3 GiB.
      for (const char *file : {"run.log", "results.qpa", "clocks.tsv"}) {
        if (fs::exists(file, ec) && fs::file_size(file, ec) > (64ull << 20))
          reserve = true;
        if (ec)
          reserve = true;
      }
      auto free = fs::space(".", ec).available;
      if (ec || free < (3ull << 30) || fs::exists("../cancel-current")) {
        std::fprintf(stderr, "Stop for disk reserve or cancel request\n");
        reserve = true;
      }
    }
    if (!stopped && (elapsed >= seconds(limit) || hot || reserve)) {
      stop_at = steady_clock::now();
      kill(-child, SIGTERM);
      stopped = true;
    }
    if (stopped && !killed && steady_clock::now() - stop_at >= seconds(hot ? 2 : 6)) {
      kill(-child, SIGKILL);
      killed = true;
    }
    unsigned long long current = 0;
    // Command OS omits task/children. bwrap remains process group
    // leader and waits for its worker to exec the actual compute app.
    if ((!worker && !match) || (worker && getpgid(worker) != child)) {
      worker = 0;
      std::error_code err;
      for (auto &entry : fs::directory_iterator("/proc", err)) {
        const auto name = entry.path().filename().string();
        char *end = nullptr;
        const long candidate = std::strtol(name.c_str(), &end, 10);
        if (*end || candidate < 2 || candidate == child || getpgid(candidate) != child)
          continue;
        std::ifstream stat(entry.path() / "stat");
        std::string line;
        if (!std::getline(stat, line))
          continue;
        const auto close = line.rfind(')');
        if (close == std::string::npos)
          continue;
        int parent = 0;
        if (std::sscanf(line.c_str() + close + 1, " %*c %d", &parent) == 1 && parent == child) {
          worker = static_cast<pid_t>(candidate);
          break;
        }
      }
    }
    // Direct Vulkan and GL programs replace the launcher itself.
    // For bwrap also follow its compute process, which owns the render fd.
    for (const auto pid : {child, worker}) {
      if (!pid || getpgid(pid) != child)
        continue;
      const fs::path proc = "/proc/" + std::to_string(pid);
      std::ifstream maps(proc / "maps");
      for (std::string line; std::getline(maps, line);) {
        if (line.find(argv[2]) != std::string::npos)
          match = true;
        if (line.find("libvulkan_lvp") != std::string::npos)
          software = true;
        if (line.find("/crocus_dri.so") != std::string::npos)
          gl = true;
      }
      std::error_code ec;
      fs::directory_iterator it(proc / "fdinfo", ec);
      for (; !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::ifstream in(it->path());
        bool intel = false;
        unsigned long long id = 0, ns = 0, active = 0, resident = 0;
        for (std::string line; std::getline(in, line);) {
          if (line.starts_with("drm-driver:") && line.find("i915") != std::string::npos)
            intel = true;
          if (std::sscanf(line.c_str(), "drm-client-id: %llu", &id) == 1)
            continue;
          if (std::sscanf(line.c_str(), "drm-active-system0: %llu KiB", &active) == 1)
            continue;
          if (std::sscanf(line.c_str(), "drm-resident-system0: %llu KiB", &resident) == 1)
            continue;
          if (std::sscanf(line.c_str(), "drm-engine-render: %llu ns", &ns) == 1)
            continue;
        }
        if (intel) {
          current = std::max(active, current);
          max_resident = std::max(resident, max_resident);
        }
        if (intel && ns > 0)
          peak[id] = std::max(peak[id], ns);
      }
    }
    if (current)
      ++active_samples;
    max_active = std::max(current, max_active);
    ++samples;
    std::this_thread::sleep_for(milliseconds(match ? 2 : 8));
  }
  unsigned long long total = 0;
  for (auto [id, n] : peak) {
    std::printf("i915_client=%llu render_ns=%llu\n", id, n);
    total += n;
  }
  std::printf("i915_max_active_KiB=%llu i915_max_resident_KiB=%llu active_samples=%u\n", max_active,
              max_resident, active_samples);
  int rc = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
  std::printf(
      "library=%s loaded=%d lvp=%d gl=%d i915_ns=%llu samples=%u exit=%d timed_stop=%d killed=%d\n",
      argv[2], match, software, gl, total, samples, rc, stopped, killed);
  std::printf("fan_min_rpm=%d fan_max_rpm=%d target_rpm=6199\n", slowest, fastest);
  std::printf("max_package_mC=%d thermal_stop=%d\n", max_temp, hot);
  if (hot)
    return 6;
  return rc ? rc : stopped ? 124 : (!match || software || (!total && !active_samples)) ? 5 : 0;
}
