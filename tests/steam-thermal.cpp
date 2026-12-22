// Read-only sampler for one private Big Picture cgroup. The owner of the
// trial controls freeze, thaw and cleanup. No service or sysfs writes here.
#include <array>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <unistd.h>
#include <sys/syscall.h>
#include <sched.h>
#include <cstdint>
struct ClampAttr {
    uint32_t size, policy;
    uint64_t flags;
    int32_t nice;
    uint32_t priority;
    uint64_t runtime, deadline, period;
    uint32_t sched_util_min, sched_util_max;
};

using namespace std;
namespace fs = std::filesystem;
using Timer = chrono::steady_clock;
using Counter = long long;

static Counter read_number(const fs::path &path) {
    Counter n;
    if (!(ifstream(path) >> n) || n < 0) throw runtime_error(path.filename().string());
    return n;
}

struct Budget {
    Counter peak = 0;
    int sample(Counter temp, Counter alarm, Counter ac, Counter rpm, Counter minimum, Counter mode) {
        peak = max(peak, temp);
        if (temp <= 0 || temp >= 75000 || alarm || ac != 1 ||
            rpm < 5800 || rpm > 6600 || minimum != 6199 || mode != 2) return 2;
        return temp >= 65000 ? 1 : 0;
    }
};

struct Cpu {
    Counter use = -1, periods = -1, throttled = -1, blocked = -1;
    bool parse(istream &in) {
        string name;
        Counter value;
        while (in >> name >> value) {
            if (name == "usage_usec") use = value;
            if (name == "nr_periods") periods = value;
            if (name == "nr_throttled") throttled = value;
            if (name == "throttled_usec") blocked = value;
        }
        // Some schedulers expose aggregate time but no CFS period counters.
        // Keep unavailable counters distinct from measured zeroes.
        return use >= 0 && ((periods == -1 && throttled == -1 && blocked == -1) ||
               (periods >= throttled && throttled >= 0 && blocked >= 0));
    }
};

struct Task {
    Counter start{}, ticks{};
    int group{};
    bool parse(const string &line) {
        auto left = line.find('('), right = line.rfind(')');
        if (left == string::npos || right == string::npos || left >= right) return false;
        auto name = line.substr(left + 1, right - left - 1);
        group = name == "steamwebhelper" ? 0 : name == "steam" ? 1 :
                name.starts_with("gamescope") ? 2 : 3;
        istringstream fields(line.substr(right+1));
        string skip;
        for (int i=3; i<14; ++i) if (!(fields >> skip)) return false;
        Counter user, system;
        if (!(fields >> user >> system)) return false;
        for (int i=16; i<22; ++i) if (!(fields >> skip)) return false;
        ticks = user + system;
        return bool(fields >> start);
    }
};

static bool constrained(const cpu_set_t &mask, unsigned limit) {
    return CPU_COUNT(&mask)==1 && CPU_ISSET(0,&mask) && limit==260;
}

#ifndef THERMAL_TEST
// Check every live thread, including helpers in nested cgroups. A process can
// change either attribute after exec. Recheck on every observation.
static unsigned check_group(const fs::path &cg) {
    unsigned count = 0;
    ifstream tids(cg/"cgroup.threads");
    if (!tids) throw runtime_error("cgroup.threads");
    int tid;
    while (tids >> tid) {
        if (tid <= 1) throw runtime_error("invalid tid");
        cpu_set_t mask{};
        if (sched_getaffinity(tid,sizeof(mask),&mask)<0) {
            if (errno == ESRCH) continue;
            throw runtime_error("sched_getaffinity");
        }
        ClampAttr attr{};
        if (syscall(SYS_sched_getattr,tid,&attr,sizeof(attr),0) < 0) {
            if (errno == ESRCH) continue;
            throw runtime_error("sched_getattr");
        }
        if (!constrained(mask,attr.sched_util_max)) {
            cpu_set_t again{};
            if (sched_getaffinity(tid,sizeof(again),&again)<0 && errno==ESRCH) continue;
            string cpus;
            for (int cpu=0;cpu<CPU_SETSIZE;++cpu)
                if (CPU_ISSET(cpu,&mask)) cpus+=to_string(cpu)+",";
            throw runtime_error("affinity or clamp mismatch tid="+to_string(tid)+
                " cpus="+cpus+" max="+to_string(attr.sched_util_max));
        }
        ++count;
    }
    if (!tids.eof()) throw runtime_error("thread list");
    for (auto &entry : fs::directory_iterator(cg))
        if (entry.is_directory()) count += check_group(entry.path());
    return count;
}

static Counter monotonic_us() {
    timespec t{};
    if (clock_gettime(CLOCK_MONOTONIC,&t)) throw runtime_error("clock_gettime");
    return t.tv_sec*1000000LL+t.tv_nsec/1000;
}

static map<int,Task> tasks(const fs::path &cg) {
    map<int,Task> result;
    ifstream in(cg/"cgroup.procs");
    if (!in) throw runtime_error("cgroup.procs");
    int pid;
    while (in >> pid) {
        Task task;
        string line;
        if (pid > 1 && getline(ifstream("/proc/"+to_string(pid)+"/stat"), line) &&
            task.parse(line)) result.emplace(pid, task);
    }
    return result;
}

int main(int argc, char **argv) try {
    if (argc != 4 || !getuid()) return 64;
    const fs::path cpu(argv[1]), fan(argv[2]), cg(argv[3]);
    const fs::path actual = "/sys/class/drm/card0/gt/gt0/rps_act_freq_mhz";
    const fs::path legacy = "/sys/class/drm/card0/gt_act_freq_mhz";
    const auto &freq = fs::exists(actual) ? actual : legacy;
    const auto start = Timer::now();
    auto n = check_group(cg);
    if (!n) throw runtime_error("empty group");
    Cpu before;
    ifstream begin_stat(cg/"cpu.stat");
    if (!before.parse(begin_stat)) throw runtime_error("initial cpu.stat");
    auto stamp = monotonic_us();
    auto first = tasks(cg);
    Budget budget;
    Counter mhz = 0, gpuMax = 0, samples = 0;
    array<Counter,4> coreMax{};
    for (int i=0; i<7; ++i) {
        this_thread::sleep_until(start + i*100ms);
        auto temp = read_number(cpu/"temp1_input");
        int status = budget.sample(temp, read_number(cpu/"temp1_crit_alarm"),
            read_number("/sys/class/power_supply/ADP1/online"), read_number(fan/"fan1_input"),
            read_number(fan/"fan1_min"), read_number(fan/"pwm1_enable"));
        if (status) {
            cout << (status == 1 ? "PAUSE " : "GUARD_STOP ") << temp << '\n';
            return status;
        }
        auto speed = read_number(freq);
        for (size_t j=0; j<coreMax.size(); ++j) {
            auto path = "/sys/devices/system/cpu/cpu" + to_string(j) + "/cpufreq/scaling_cur_freq";
            coreMax[j] = max(coreMax[j], read_number(path));
        }
        mhz += speed;
        gpuMax = max(speed, gpuMax);
        ++samples;
    }
    ifstream in(cg/"cpu.stat");
    Cpu totals;
    if (!totals.parse(in)) throw runtime_error("cpu.stat");
    array<Counter,4> spent{};
    for (auto &[pid, now] : tasks(cg)) {
        auto it = first.find(pid);
        if (it != first.end() && now.start == it->second.start && now.ticks >= it->second.ticks)
            spent[now.group] += now.ticks - it->second.ticks;
    }
    auto end = monotonic_us();
    auto live = check_group(cg);
    if (!live || totals.use < before.use || end <= stamp) throw runtime_error("invalid interval");
    cout << "LOAD ms=" << end/1000 << " interval_us=" << end-stamp
         << " delta_usage_us=" << totals.use-before.use
         << " threads=" << n << "," << live << " cpu=0 clamp=260"
         << " peak_mc=" << budget.peak << " act_mhz=" << mhz/samples << " max_mhz=" << gpuMax
         << " usage_us=" << totals.use << " periods=" << totals.periods
         << " throttled=" << totals.throttled << " throttled_us=" << totals.blocked
         << " hz=" << sysconf(_SC_CLK_TCK) << " web_ticks=" << spent[0]
         << " steam_ticks=" << spent[1] << " gamescope_ticks=" << spent[2]
         << " other_ticks=" << spent[3] << " core_peak_khz=" << coreMax[0] << ','
         << coreMax[1] << ',' << coreMax[2] << ',' << coreMax[3] << '\n';
    this_thread::sleep_until(start+700ms);
    return 0;
} catch (const exception &e) {
    cerr << "TELEMETRY_STOP " << e.what() << '\n';
    return 2;
}
#else
int main() {
    Budget budget;
    auto sample = [&](Counter t) {return budget.sample(t,0,1,6200,6199,2);};
    if (sample(64999) || sample(65000)!=1 || sample(74999)!=1 || sample(75000)!=2 ||
        budget.peak!=75000 || sample(0)!=2 || budget.sample(56000,1,1,6200,6199,2)!=2 ||
        budget.sample(56000,0,0,6200,6199,2)!=2 || budget.sample(56000,0,1,5799,6199,2)!=2 ||
        budget.sample(56000,0,1,6200,6198,2)!=2 || budget.sample(56000,0,1,6200,6199,0)!=2) return 1;
    Cpu totals;
    istringstream bad("user_usec 4\n"), good("usage_usec 28\nuser_usec 10\nnr_periods 9\nnr_throttled 2\nthrottled_usec 30\n");
    istringstream hsw("usage_usec 1070876\nuser_usec 900077\nsystem_usec 170798\nnice_usec 891855\n");
    Cpu limited;
    if (totals.parse(bad) || !totals.parse(good) || totals.use!=28 || totals.throttled!=2 ||
        !limited.parse(hsw) || limited.use!=1070876 || limited.throttled!=-1) return 2;
    Task task;
    if (!task.parse("1 (steamwebhelper) R 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22") ||
        task.group!=0 || task.start!=22 || task.ticks!=29 || task.parse("2 (bad) R")) return 3;
    if (read_number("/proc/sys/kernel/pid_max")<=1) return 4;
    cpu_set_t mask{};
    if (constrained(mask,260)) return 5;
    CPU_SET(0,&mask);
    if (!constrained(mask,260) || constrained(mask,1024)) return 6;
    CPU_SET(1,&mask);
    if (constrained(mask,260)) return 7;
    CPU_CLR(0,&mask);
    if (constrained(mask,260)) return 8;
    cout << "PASS thermal thresholds, fan, AC, alarm, cgroup and task accounting\n";
}
#endif
