// SPDX-License-Identifier: MIT
// Linux ARM64 process-local first-touch diagnostic. No files or device nodes.
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <sched.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <unistd.h>

namespace {
constexpr size_t bytes = 16u << 20;
constexpr size_t count = bytes / sizeof(uint64_t);
constexpr uint64_t expected = uint64_t(count) * (count - 1) / 2;
void require(bool condition) {
    if (!condition) std::_Exit(70);
}
uint64_t now() {
    timespec t{};
    require(clock_gettime(CLOCK_MONOTONIC_RAW, &t) == 0);
    return uint64_t(t.tv_sec) * 1000000000 + t.tv_nsec;
}
struct Sample {
    rusage usage{};
    int cpu = sched_getcpu();
    uint64_t time;
    Sample() {
        require(cpu >= 0 && getrusage(RUSAGE_THREAD, &usage) == 0);
        time = now();
    }
};
struct Interval {
    uint64_t ns;
    long faults, switches;
    bool migrated;
    Interval(const Sample& a, const Sample& b)
        : ns(b.time - a.time), faults(b.usage.ru_minflt - a.usage.ru_minflt),
          switches(b.usage.ru_nivcsw - a.usage.ru_nivcsw),
          migrated(a.cpu != b.cpu) {
        require(b.time >= a.time && faults >= 0 && switches >= 0 &&
                a.usage.ru_majflt == b.usage.ru_majflt);
    }
    void print(const char *name) const {
        std::printf(" %s=%llu,%ld,%ld,%d", name,
                    (unsigned long long)ns, faults, switches, int(migrated));
    }
};
__attribute__((noinline)) void fill(uint64_t *p, uint64_t salt) {
    for (size_t i=0; i<count; ++i) p[i] = i + salt;
}
__attribute__((noinline)) uint64_t checksum(const uint64_t *p) {
    uint64_t sum = 0;
    for (size_t i=0; i<count; ++i) sum += p[i];
    return sum;
}
void round_trip(unsigned round, bool populate, uint64_t deadline) {
    const Sample start;
    auto p = static_cast<uint64_t *>(mmap(nullptr, bytes, PROT_READ|PROT_WRITE,
                                          MAP_PRIVATE|MAP_ANONYMOUS, -1, 0));
    require(p != MAP_FAILED);
    if (populate) require(madvise(p, bytes, MADV_POPULATE_WRITE) == 0);
    const Sample mapped;
    fill(p, round);
    const Sample filled;
    require(checksum(p) == expected + count * round);
    const Sample checked;
    fill(p, round+1);
    const Sample reused;
    require(checksum(p) == expected + count * (round+1));
    require(munmap(p,bytes)==0 && now()<deadline);
    std::printf("ROUND %u populate=%d", round, int(populate));
    Interval(start,mapped).print("map");
    Interval(mapped,filled).print("fill");
    Interval(start,filled).print("total");
    Interval(checked,reused).print("reuse");
    std::printf("\n");
}
}
int main(int argc, char **argv) {
    if (argc != 2 || std::strcmp(argv[1],"--bounded") != 0) return 64;
    const long page = sysconf(_SC_PAGESIZE);
    require(page > 0 && bytes % page == 0);
    const uint64_t deadline = now() + 8000000000ULL;
    std::printf("ARM64 pagesize=%ld bytes=%zu\n", page, bytes);
    for (unsigned r=0; r<8; ++r)
        round_trip(r, (r%4==1 || r%4==2), deadline);
    std::puts("PAGES_PASS fills=16 reads=16");
    return std::fflush(stdout) ? 74 : 0;
}
