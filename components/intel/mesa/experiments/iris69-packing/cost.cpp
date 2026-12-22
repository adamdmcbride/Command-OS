#include "util/vma.h"
#include "hsw_packing.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <time.h>

namespace {
constexpr uint64_t KiB=1024, unit=64*KiB, total=64*1024*KiB;
uint64_t cpu(){
    timespec t{};
    if(clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t))__builtin_trap();
    return uint64_t(t.tv_sec)*1000000000+t.tv_nsec;
}
uint64_t bench(bool pack,int pages){
    constexpr uint64_t count=640;
    hsw_packing policy{};policy.enabled=pack;
    util_vma_heap h{};
    util_vma_heap_init(&h,2*unit,total-unit);h.alloc_high=false;
    std::array<uint64_t,count> offsets{};
    auto t=cpu();
    for(unsigned j=0;j<8;j++){
        auto bytes=[&](unsigned i){return 4096ull*(pages?pages:1+(i+j)%12);};
        for(unsigned i=0;i<count;++i){
            auto size=bytes(i);
            offsets[i]=util_vma_heap_alloc(&h,size,hsw_alignment(&policy,size,false,false));
            assert(offsets[i]);
        }
        for(unsigned k=0;k<count;++k){
            unsigned i=(k*37)%count;
            util_vma_heap_free(&h,offsets[i],bytes(i));
        }
        assert(h.free_size==total-unit);
    }
    auto dt=cpu()-t;
    assert(util_vma_heap_get_max_free_continuous_size(&h)==total-unit);
    util_vma_heap_finish(&h);
    return dt/(8*count);
}
}
int main(){
    for(int pages:{1,0,16}){
        std::array<uint64_t,19> results[2];
        for(int i=-1;i<19;i++)for(int j=0;j<2;j++){
            int pack=(i+j)&1;
            auto ns=bench(pack,pages);
            if(i>=0)results[pack][i]=ns;
        }
        for(int p=0;p<2;p++){
            auto &v=results[p];std::sort(v.begin(),v.end());
            std::printf("pages=%d pack=%d median_pair_ns=%llu q1=%llu q3=%llu\n",
                        pages,p,(unsigned long long)v[9],(unsigned long long)v[4],(unsigned long long)v[14]);
        }
    }
}
