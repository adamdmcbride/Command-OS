// SPDX-License-Identifier: GPL-2.0
// Single-device, read-only ARM64 throughput and tail-latency probe.
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <stdexcept>
#include <string_view>
#include <sys/stat.h>
#include <sys/resource.h>
#include <unistd.h>

namespace {
using u64 = std::uint64_t;
using namespace std::chrono;
using Clock = steady_clock;
constexpr size_t mib = 1u << 20, length = 16*mib;
alignas(4096) std::array<u64, mib/sizeof(u64)> buf;
std::array<u64, length/4096> elapsed;
void require(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}
u64 pattern(u64 index) {
    // Adjacent sectors differ, including for an offset error of 1 MiB.
    return (index * 0x9e3779b97f4a7c15ULL) ^ (index>>9) ^ 0x525032314155544fULL;
}
u64 number(std::string_view s) {
    u64 v{};
    auto r = std::from_chars(s.begin(),s.end(),v);
    require(r.ec==std::errc{} && r.ptr==s.end() && v!=0,"invalid identity");
    return v;
}
u64 ns(Clock::duration d) {
    const auto t=duration_cast<nanoseconds>(d).count();
    require(t>0,"timer"); return t;
}
void inspect(int fd,u64 dev,u64 ino,struct stat& st) {
    require(fstat(fd,&st)==0 && S_ISREG(st.st_mode) && st.st_nlink==1 &&
            st.st_size==off_t(length) && st.st_uid==getuid() &&
            (st.st_mode&07777)==0400 && st.st_dev==dev && st.st_ino==ino &&
            st.st_blocks>=off_t(length/512),"fixture");
}
void run(int fd,size_t block,Clock::time_point limit,const char* mode) {
    const auto count=length/block;
    u64 sum=0,total=0;
    const auto start=Clock::now();
    const auto cpu=std::clock();
    for(size_t i=0;i<count;++i) {
        const size_t off=i*block;
        const auto t=Clock::now();
        require(t<limit,"deadline");
        const ssize_t got=pread(fd,buf.data(),block,off);
        elapsed[i]=ns(Clock::now()-t);
        require(got==ssize_t(block),"short read or unsupported alignment");
        total+=elapsed[i];
        for (size_t j=0;j<block/sizeof(u64);++j) {
            const auto v=buf[j];
            require(v==pattern(off/sizeof(u64)+j),"data");
            sum+=v;
        }
    }
    const auto endcpu=std::clock();
    const u64 wall=ns(Clock::now()-start);
    require(cpu>=0 && endcpu>cpu && Clock::now()<limit && wall>=total,"timing");
    std::sort(elapsed.begin(),elapsed.begin()+count);
    std::printf("READ mode=%s block=%zu count=%zu bytes=%zu sum=%lu read_ns=%lu wall_ns=%lu cpu_us=%lu p50_ns=%lu p99_ns=%lu max_ns=%lu\n",
        mode,block,count,length,sum,total,wall,u64(endcpu-cpu)*1000000/CLOCKS_PER_SEC,
        elapsed[(count-1)/2],elapsed[(99*count+99)/100-1],elapsed[count-1]);
}
} // namespace

int main(int argc,char** argv) try {
    static_assert(sizeof(u64)==8 && sizeof(long)==8);
    require(argc==5 && getuid()!=0 && getuid()==geteuid(),"arguments or uid");
    const std::string_view mode=argv[1];
    require(mode=="buffered" || mode=="direct","mode");
    const u64 dev=number(argv[3]),ino=number(argv[4]);
    struct stat before{},after{},path{};
    require(lstat(argv[2],&path)==0 && S_ISREG(path.st_mode) &&
            path.st_dev==dev && path.st_ino==ino,"path");
    int fd=open(argv[2],O_RDONLY|O_NOFOLLOW|O_NOATIME|O_CLOEXEC|O_NONBLOCK|
                (mode=="direct"?O_DIRECT:0));
    require(fd>=0,"open");
    inspect(fd,dev,ino,before);
    if (mode=="direct") {
        struct statx sx{};
        require(statx(fd, "", AT_EMPTY_PATH, STATX_DIOALIGN, &sx)==0 &&
                (sx.stx_mask & STATX_DIOALIGN) != 0 && sx.stx_dio_mem_align &&
                sx.stx_dio_offset_align && 4096 % sx.stx_dio_offset_align==0 &&
                uintptr_t(buf.data()) % sx.stx_dio_mem_align==0, "direct alignment unavailable");
    }
    auto limit=Clock::now()+seconds(15);
    buf.fill(0);
    for (size_t block:{size_t(4096),size_t(65536),mib}) run(fd,block,limit,argv[1]);
    inspect(fd,dev,ino,after);
    require(before.st_ctim.tv_sec==after.st_ctim.tv_sec &&
            before.st_ctim.tv_nsec==after.st_ctim.tv_nsec && close(fd)==0,"changed");
    std::puts("READ_PASS bytes=50331648");
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr,"HOLD %s\n",e.what());return 1;
}
