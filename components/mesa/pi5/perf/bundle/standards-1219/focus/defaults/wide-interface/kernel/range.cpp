// SPDX-License-Identifier: GPL-2.0-only
// Compile the extracted kernel helper with deterministic DMA descriptors.
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
using u32 = uint32_t;
using u64 = uint64_t;
struct scatterlist { u64 addr; u32 len; };
struct sg_table { scatterlist *sgl; unsigned nents; };
struct v3d_bo { struct { sg_table* sgt; struct {u64 size;} base; } base; bool read_only; };
#define for_each_sgtable_dma_sg(t,s,i) for ((i)=0,(s)=(t)->sgl;(i)<(t)->nents;++(i),++(s))
#define sg_dma_address(s) ((s)->addr)
#define sg_dma_len(s) ((s)->len)
#define BIT_ULL(n) (1ULL<<(n))
#define BIT(n) (1UL<<(n))
#define SZ_4K 4096U
#define IS_ALIGNED(n,a) (!((n)&((u64)(a)-1)))
using std::min;
#include "range.inc"
static_assert(V3D_MMU_PAGE_SHIFT==12);
int main() {
    constexpr u64 top=1ull<<36;
    static constexpr u32 pad=0x13579bdf;
    std::array<u32,300> dst;
    unsigned ok=0,bad=0;
    scatterlist list[]={{0x100000,256*4096},{0x990000,16*4096},{top-8192,8192}};
    sg_table sg{list,3};
    v3d_bo bo{{&sg,{274*4096}},false};
    for(int ro:{0,1}){
        bo.read_only=ro;
        for(u32 begin=0;begin<274;begin++)for(u32 end=begin+1;end<=274;end++){
            dst.fill(pad);
            if(v3d_mmu_stage_pages(&bo,begin*4096,end*4096-begin*4096,dst.data()+1,end-begin))return 1;
            for(unsigned i=0;i<dst.size();i++){
                u32 expect=pad;
                if(i&&i<=end-begin){
                    u32 k=begin+i-1;
                    u32 pfn=k<256?0x100+k:k<272?0x990+k-256:0xfffffe + k-272;
                    expect=(ro?0x10000000:0x30000000)|pfn;
                }
                if(expect!=dst[i])return 2;
            }
            ok++;
        }
        auto reject=[&](int error,u64 off=0,u64 len=274*4096,u32 count=274){
            dst.fill(pad);
            if(v3d_mmu_stage_pages(&bo,off,len,dst.data()+1,count)!=-error ||
               !std::all_of(dst.begin(),dst.end(),[](u32 n){return n==pad;}))std::abort();
            ++bad;
        };
        reject(EINVAL,0,0);reject(EINVAL,1,4096);reject(EINVAL,0,4095);
        reject(EINVAL,UINT64_MAX-4095,4096);reject(EINVAL,4096,UINT64_MAX-4095);
        reject(ENOSPC,0,274*4096,273);reject(EINVAL,4096,274*4096);
        sg.nents=2;reject(EINVAL);sg.nents=3;
        list[2].addr++;reject(EINVAL);list[2].addr=top-4096;reject(ERANGE);
        list[2].addr=UINT64_MAX-4095;reject(ERANGE);list[2].addr=top-8192;
        list[2].len=0;reject(EINVAL);list[2].len=8193;reject(EINVAL);list[2].len=8192;
    }
    std::printf("RANGE_PASS spans=%u refused=%u pte=4096 access=ro,rw\n",ok,bad);
}
