// SPDX-License-Identifier: MIT
// Exercise full host mappings independently. No Vulkan object or GPU submission.
#include "anv_hsw_pager.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>

static void check(bool ok,int line) {
    if (!ok) {
        std::fprintf(stderr,"wide check line=%d errno=%d\n",line,errno);
        std::exit(1);
    }
}
#define CHECK(x) check((x),__LINE__)

static void span(const char *path,uint64_t length) {
    hsw::Pager pager;
    if (length > SIZE_MAX) {
        CHECK(pager.init(length,path)==EINVAL);
        std::printf("PASS address_width abi=%zu rejected=%llu\n",
                    sizeof(void*)*8,(unsigned long long)length);
        return;
    }
    // The build VM is shared. Keep over 5 GiB free even for a transient test.
    struct statvfs fs{};
    CHECK(!statvfs(path,&fs) && fs.f_frsize);
    CHECK((length+(5ull<<30))/fs.f_frsize < fs.f_bavail);
    CHECK(!pager.init(length,path) && pager.size()==length);
    const uint64_t page=uint64_t(sysconf(_SC_PAGESIZE));
    CHECK(page>=4096 && page<=65536 && !(page&(page-1)));
    std::vector<uint64_t> offsets;
    for (uint64_t i=0;i<length;i+=1u<<24) {
        offsets.push_back(i);
        offsets.push_back(i+(1u<<24)-page);
    }
    auto *base=static_cast<uint64_t *>(pager.address());
    CHECK(base);
    const auto marker=[](uint64_t off){return (off+1)*0x9e3779b97f4a7c15ull;};
    pager.host(true);
    for (auto off:offsets)
        for (uint64_t j=0;j<page;j+=8)
            base[(off+j)/8]=marker(off+j);
    pager.host(false);
    CHECK(!pager.retire([](){return true;}));
    CHECK(!pager.candidate() && pager.address()==base);
    pager.host(true);
    for (size_t k=offsets.size();k--;) {
        const auto off=offsets[k];
        for (uint64_t j=0;j<page;j+=8)
            CHECK(base[(off+j)/8]==marker(off+j));
    }
    pager.host(false);
    CHECK(!pager.retire([](){return true;}));
    std::printf("PASS wide abi=%zu length=%llu last=%llu sample_bytes=%llu stable=1\n",
                sizeof(void*)*8,(unsigned long long)length,(unsigned long long)(length-8),
                (unsigned long long)(offsets.size()*page));
}
int main(int argc,char **argv) {
    CHECK(argc==2);
    span(argv[1],16ull<<30);
    span(argv[1],4ull<<30);
}
