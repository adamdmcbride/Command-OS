// SPDX-License-Identifier: MIT
// One anonymous CPU buffer per sample. Never use these write patterns for
// volatile, shared, DMA, device or already published application data.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/mman.h>
#include <sys/resource.h>
#include <unistd.h>

namespace {
using W=uint64_t;
using Clock=std::chrono::steady_clock;
constexpr size_t bytes=16u<<20, alignment=2u<<20, count=bytes/sizeof(W);
constexpr size_t chunk=65536/sizeof(W), stripe=4096/sizeof(W);
constexpr W total=count*(count+1)/2;
static_assert(sizeof(void*)==8 && count%chunk==0 && chunk==16*stripe);
void need(bool ok,const char* message) {
    if(!ok){std::fprintf(stderr,"HOLD %s\n",message);std::exit(2);}
}
struct Time {long long ns; long minor, switches;};
template<class F> Time measure(F f) {
    rusage a{},b{};
    need(getrusage(RUSAGE_SELF,&a)==0,"usage");
    auto start=Clock::now();
    f();
    asm volatile("" ::: "memory");
    auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count();
    need(getrusage(RUSAGE_SELF,&b)==0 && ns>0,"clock");
    need(a.ru_majflt==b.ru_majflt && b.ru_minflt>=a.ru_minflt,"fault");
    return {ns,b.ru_minflt-a.ru_minflt,b.ru_nvcsw+b.ru_nivcsw-a.ru_nvcsw-a.ru_nivcsw};
}
// Change only the order of private stores, or pay to fault each batch
// before filling it. Both advice calls are charged to cold initialization.
[[gnu::noinline]] void fill(W* v,unsigned mode,W bias) {
    if(mode==0) {
        for(size_t i=0;i<count;++i)v[i]=bias+i;
    } else if(mode==1) {
        for(size_t j=0;j<count;j+=4*chunk) {
            if(!bias)need(madvise(v+j,4*chunk*sizeof(W),MADV_POPULATE_WRITE)==0,"populate");
            for(size_t k=0;k<4*chunk;k++)v[j+k]=bias+j+k;
        }
    } else if(mode==2) {
        for(size_t j=0;j<count;j+=chunk)
            for(size_t s=chunk;s;s-=stripe)
                for(size_t i=j+s-stripe;i<j+s;i++)v[i]=bias+i;
    } else {
        for(size_t j=0;j<count;j+=chunk)
            for(size_t k=0;k<chunk/2;k++) {
                v[j+k]=bias+j+k;
                v[j+k+chunk/2]=bias+j+k+chunk/2;
            }
    }
}
void verify(const W* v,W bias){
    for(size_t i=0;i<count;i++)need(v[i]==bias+i,"word");
}
void trial(unsigned round,unsigned mode,bool reject) {
    void *base=nullptr;
    W *v=nullptr;
    auto cold=measure([&]{
        base=mmap(nullptr,bytes+alignment,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
        need(base!=MAP_FAILED,"map");
        auto addr=(reinterpret_cast<uintptr_t>(base)+alignment-1)&~uintptr_t(alignment-1);
        v=reinterpret_cast<W*>(addr);
        need(madvise(v,bytes,MADV_HUGEPAGE)==0,"hugepage");
        fill(v,mode,0);
    });
    need(cold.minor>0,"not cold");
    verify(v,0);
    auto warm=measure([&]{fill(v,mode,1);});
    if(reject)std::swap(v[0],v[count-1]);
    verify(v,1);
    Time reads[2]{};
    for(unsigned j=0;j<2;j++) {
        auto k=(round+j)%2;
        W sum=0;
        reads[k]=measure([&]{
            if(k)for(size_t i=0;i<count;i++)sum+=v[(i*4051)&(count-1)];
            else for(size_t i=0;i<count;i++)sum+=v[i];
            asm volatile("" : "+r"(sum) :: "memory");
        });
        need(sum==total,"sum");
    }
    need(munmap(base,bytes+alignment)==0,"unmap");
    std::printf("BLOCK %u %u",round,mode);
    for(auto t:{cold,warm,reads[0],reads[1]})std::printf(" %lld %ld %ld",t.ns,t.minor,t.switches);
    std::puts("");
}
}
int main(int argc,char** argv) {
    bool reject=argc==2 && !std::strcmp(argv[1],"--reject-swap");
    need(argc==2 && (reject || !std::strcmp(argv[1],"--bounded")),"args");
    long page=sysconf(_SC_PAGESIZE);
    need(page>0 && 65536%page==0,"page");
    constexpr unsigned order[4]={0,1,3,2};
    const auto end=Clock::now()+std::chrono::seconds(8);
    std::printf("FILL %ld %zu\n",page,bytes);
    for(unsigned r=0;r<8;r++)for(unsigned j=0;j<4;j++){
        trial(r,(r+order[r<4?j:3-j])%4,reject);
        need(Clock::now()<end,"deadline");
    }
    std::puts("BLOCKS_OK");
}
