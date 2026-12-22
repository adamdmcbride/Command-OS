// SPDX-License-Identifier: MIT
// Linux backing test against the exported HasVK pager. The idle callback
// is simulated, page faults, file IO and memory mappings are real.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>
#include <csignal>
#include <string>
static bool fail_sync;
static int injected_msync(void *ptr, size_t bytes, int flags) {
    if (!fail_sync) return ::msync(ptr, bytes, flags);
    errno = EIO;
    return -1;
}
#define msync injected_msync
#include "anv_hsw_pager.hpp"
#undef msync

static void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "pager test failed line=%d errno=%d\n", line, errno);
        std::exit(1);
    }
}
#define CHECK(x) check((x), __LINE__)

static unsigned resident(void *p, size_t bytes) {
    std::vector<unsigned char> pages(bytes / sysconf(_SC_PAGESIZE));
    if (mincore(p, bytes, pages.data()) != 0) return ~0u;
    unsigned n = 0;
    for (auto b : pages) n += b & 1;
    return n;
}
int main(int argc,char **argv) {
    CHECK(argc == 2);
    constexpr size_t bytes = 64u << 20;
    const char *dir = argv[1];
    hsw::Pager unsafe;
    CHECK(unsafe.init(bytes, "relative")==EINVAL);
    CHECK(unsafe.init(1,dir)==EINVAL);
    CHECK(unsafe.init(0,dir)==EINVAL);
    CHECK(unsafe.init(UINT64_MAX,dir)==EINVAL);
    CHECK(!chmod(dir,0755));
    CHECK(unsafe.init(bytes,dir)==EACCES);
    CHECK(!chmod(dir,0700));
    std::string link = std::string(dir) + "/loop";
    CHECK(!symlink(dir,link.c_str()));
    CHECK(unsafe.init(bytes,link.c_str())!=0);
    CHECK(!unlink(link.c_str()));
    struct rlimit orig{};
    CHECK(!getrlimit(RLIMIT_FSIZE,&orig));
    auto limit = orig;
    limit.rlim_cur = bytes / 2;
    CHECK(!setrlimit(RLIMIT_FSIZE,&limit));
    CHECK(unsafe.init(bytes,dir)==EFBIG);
    CHECK(!setrlimit(RLIMIT_FSIZE,&orig));
    hsw::Pager ram;
    CHECK(!ram.init(4096,nullptr) && !ram.enabled());
    ram.gpu_use();
    CHECK(ram.retire([](){return true;})==EBUSY);
    hsw::Pager backing;
    CHECK(!backing.init(bytes,dir) && backing.enabled());
    CHECK(backing.init(bytes,dir)==EBUSY);
    auto *const p = static_cast<uint32_t *>(backing.address());
    CHECK(p && backing.size()==bytes);
    unsigned polls=0;
    bool idle=true;
    auto ready = [&](){++polls; return idle;};
    CHECK(backing.retire(ready)==EBUSY && !polls);
    unsigned before=0,after=0;
    for (unsigned round=0;round<3;++round) {
        backing.host(true);
        CHECK(!backing.candidate() && backing.retire(ready)==EBUSY);
        const auto pattern = [round](size_t i) {
            return uint32_t(i*2654435761u) ^ (0x7465ab1du + round);
        };
        for (size_t i=0;i<bytes/4;++i) p[i]=pattern(i);
        backing.gpu_use();
        CHECK(backing.retire(ready)==EBUSY);
        backing.host(false);
        idle=false;
        CHECK(backing.candidate() && backing.retire(ready)==EBUSY);
        CHECK(backing.candidate() && backing.address()==p);
        idle=true;
        fail_sync=true;
        CHECK(backing.retire(ready)==EIO && backing.candidate());
        fail_sync=false;
        before=resident(p,bytes);
        CHECK(!backing.retire(ready));
        after=resident(p,bytes);
        CHECK(backing.address()==p && !backing.candidate());
        CHECK(backing.retire(ready)==EBUSY && polls==3*(round+1));
        backing.host(true);
        for (size_t i=bytes/4; i--;) CHECK(p[i]==pattern(i));
        backing.host(false);
    }
    CHECK(!backing.retire(ready));
    backing.gpu_use();
    CHECK(backing.candidate() && !backing.retire(ready));
    std::printf("PASS pager abi=%zu stable=1 words=%zu busy=3 io_retry=3 idle_checks=%u\n",
                sizeof(void*)*8,3*bytes/4,polls);
    if (before != ~0u && after != ~0u)
        std::printf("mincore_before=%u mincore_after=%u\n",before,after);
    else
        std::puts("mincore_unavailable");
}
