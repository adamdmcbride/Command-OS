// SPDX-License-Identifier: MIT
// Test the exact Mesa storage class, independent of the Vulkan loader.
#include "anv_hsw_store.hpp"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <sys/resource.h>
#include <csignal>

static unsigned checks = 0;
static void check(bool ok) {
    ++checks;
    if (!ok) {
        std::fprintf(stderr,"failed check %u\n", checks);
        std::exit(1);
    }
}
static void backing(int dir) {
    constexpr uint64_t length = 16ull << 30;
    constexpr size_t page = 4096;
    hsw::Store s;
    check(s.acquire(0,page)==EINVAL);
    check(s.open(0,page,dir)==EINVAL);
    check(s.open(UINT64_MAX,page,dir)==EINVAL);
    check(s.open(length,page-1,dir)==EINVAL);
    check(s.open(length,page*2,dir)==0);
    check(s.open(page,page,dir)==EBUSY);
    check(s.release()==EINVAL);
    check(s.acquire(length-page,page*2)==EINVAL);
    check(s.acquire(UINT64_MAX-page+1,page)==EINVAL);
    check(s.acquire(0,0)==EINVAL);
    check(s.acquire(0,page*3)==ENOSPC);
    check(s.acquire(1,page)==EINVAL);
    check(!s.resident() && !s.data());
    // Never have more than one mapping. Keep distinct contents of all
    // logical regions and prove they can be reloaded in another order.
    for (unsigned i=0;i<32;++i) {
        const uint64_t at = (uint64_t(i/2)<<30) + (i%2 ? (1ull<<30)-page : 0);
        check(!s.acquire(at,page));
        check(s.resident()==page && s.offset()==at && s.data());
        check(s.acquire(0,page)==EBUSY);
        check(s.discard(at,page)==EBUSY);
        auto *words = static_cast<uint64_t *>(s.data());
        for (size_t k=0;k<page/8;++k) {
            check(words[k]==0);
            words[k]=at+8*k+1;
        }
        check(!s.release());
        check(!s.resident() && !s.data());
    }
    for (unsigned i=0;i<32;++i) {
        const unsigned n = (i*13+7)%32;
        const uint64_t at = (uint64_t(n/2)<<30) + (n%2 ? (1ull<<30)-page : 0);
        check(!s.acquire(at,page));
        for (size_t k=0;k<page/8;++k)
            check(static_cast<const uint64_t *>(s.data())[k]==at+8*k+1);
        check(!s.release());
        check(!s.discard(at,page));
        check(!s.acquire(at,page));
        for (size_t k=0;k<page/8;++k)
            check(!static_cast<const uint64_t *>(s.data())[k]);
        check(!s.release());
    }
    check(!s.acquire(length-page*2,page*2));
}
int main() {
    // Exercise allocation failure without filling a filesystem.
    rlimit orig;
    check(!getrlimit(RLIMIT_FSIZE,&orig));
    rlimit tiny=orig;
    tiny.rlim_cur=4096;
    check(std::signal(SIGXFSZ,SIG_IGN)!=SIG_ERR);
    check(!setrlimit(RLIMIT_FSIZE,&tiny));
    hsw::Store retry;
    check(retry.open(8192,4096)==EFBIG);
    check(!setrlimit(RLIMIT_FSIZE,&orig));
    check(!retry.open(8192,4096));
    check(!retry.acquire(4096,4096));
    check(!retry.release());
    backing(-1);
    int dir=open(".", O_DIRECTORY|O_CLOEXEC|O_RDONLY);
    check(dir>=0);
    backing(dir);
    check(!close(dir));
    std::printf("PASS store abi=%zu memfd=1 disk=1 checks=%u\n",sizeof(void*)*8,checks);
}
