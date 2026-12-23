// SPDX-License-Identifier: MIT
// Linux process-local diagnostic. No changes to the system page policy.
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <sys/mman.h>
#include <sys/resource.h>
#include <unistd.h>
using Clock = std::chrono::steady_clock;
constexpr size_t bytes = 16 << 20, align = 2 << 20;
using Word = uint64_t;
constexpr size_t n = bytes / sizeof(Word);
static_assert(sizeof(void*) == 8);
static_assert((n & (n - 1)) == 0);
static void require(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr,"FIRST_TOUCH_HOLD %s errno=%d\n",what,errno);
        std::exit(1);
    }
}
struct Sample {
    long long ns;
    long minor, major, switches;
};
template<class F>
static Sample measure(F run) {
    rusage a{},b{};
    require(getrusage(RUSAGE_SELF,&a)==0,"start usage");
    const auto t = Clock::now();
    run();
    // Force completion of the measured memory operations at this boundary.
    asm volatile("" ::: "memory");
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-t).count();
    require(getrusage(RUSAGE_SELF,&b)==0 && ns>0,"end usage");
    require(b.ru_majflt==a.ru_majflt && b.ru_minflt>=a.ru_minflt,"faults");
    return {ns,b.ru_minflt-a.ru_minflt,b.ru_majflt-a.ru_majflt,
            b.ru_nvcsw-a.ru_nvcsw + b.ru_nivcsw-a.ru_nivcsw};
}
static void record(unsigned round, bool small, const char* op, Sample s) {
    std::printf("TOUCH %u %s %s ns=%lld minor=%ld major=%ld switches=%ld\n",
                round, small?"nohuge":"default",op,s.ns,s.minor,s.major,s.switches);
}
[[gnu::noinline]] static void write_series(Word* v, Word bias) {
    for (size_t i=0;i<n;++i) v[i]=i+bias;
}
static bool check(const Word* v,Word bias) {
    for (size_t i=0;i<n;++i) if (v[i]!=i+bias) return false;
    return true;
}
static void trial(unsigned r, bool small,bool inject) {
    auto* raw=mmap(nullptr,bytes+align,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    require(raw!=MAP_FAILED,"map");
    auto address=(reinterpret_cast<uintptr_t>(raw)+align-1)&~uintptr_t(align-1);
    auto* v=reinterpret_cast<Word*>(address);
    if (small) require(madvise(v,bytes,MADV_NOHUGEPAGE)==0,"nohuge");
    auto cold=measure([&]{write_series(v,0);});
    require(cold.minor>0 && check(v,0),"cold fill");
    auto warm=measure([&]{write_series(v,1);});
    if(inject) std::swap(v[1],v[n-1]);
    require(check(v,1),"warm fill");
    Sample reads[2]{};
    for (unsigned j=0;j<2;++j) {
        const unsigned index=((r/2)+j)&1;
        Word sum=0;
        reads[index]=measure([&]{
            if(index) for (size_t i=0;i<n;++i) sum+=v[(i*4051)&(n-1)];
            else for(size_t i=0;i<n;++i) sum+=v[i];
        });
        require(sum==n*(n+1)/2,"read sum");
    }
    require(munmap(raw,bytes+align)==0,"unmap");
    record(r,small,"cold",cold);
    record(r,small,"warm",warm);
    record(r,small,"linear",reads[0]);
    record(r,small,"stride4051",reads[1]);
}
int main(int argc,char** argv) {
    bool inject=argc==2 && std::strcmp(argv[1],"--reject-swap")==0;
    require(argc==2 && (inject || std::strcmp(argv[1],"--bounded")==0),"arguments");
    const auto deadline=Clock::now()+std::chrono::seconds(8);
    auto page=sysconf(_SC_PAGESIZE);
    require(page>0 && align%page==0,"page size");
    std::printf("FIRST_TOUCH bytes=%zu page=%ld rounds=8\n",bytes,page);
    for (unsigned i=0;i<8;++i) {
        trial(i,(i%4==1 || i%4==2),inject);
        require(Clock::now()<deadline,"deadline");
    }
    require(!inject,"negative control");
    std::puts("FIRST_TOUCH_PASS");
}
