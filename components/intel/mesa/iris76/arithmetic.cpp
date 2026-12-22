// SPDX-License-Identifier: MIT
// Instantiate the same address lowering as the NIR builder, then compare
// each result against an independent 64-bit byte-address calculation.
#include "anv_hsw_va.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using U = uint32_t;
using D = uint64_t;
struct WordOps {
    U word(U a) const { return a; }
    U add(U x,U y) const { return x+y; }
    U sub(U x,U y) const { return x-y; }
    U carry(U x,U y) const { return U(x<y); }
    U select_eq(U x,U y,U t,U f) const { return x==y?t:f; }
    U shl(U x,U s) const { return x<<s; }
    U shr(U x,U s) const { return x>>s; }
    U combine(U x,U y) const { return x|y; }
    U min16(U x) const { return std::min(x,16u); }
    U mask(U x,U y) const { return x&y; }
};
static WordOps op;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"line %d: %s\n",__LINE__,#x); std::abort(); } } while (0)
static void check(D index,U scale,U header,U bits) {
    const auto s=hsw::storage(op,U(index),U(index>>32),scale,header,bits);
    const D size=D(16)<<bits;
    if(index>(UINT64_MAX-header)>>scale || index*(D(1)<<scale)+header>=size) {
        CHECK(s.slot==16);
    } else {
        const D addr=index*(D(1)<<scale)+header;
        CHECK(s.slot==addr/(D(1)<<bits));
        CHECK(s.offset==addr%(D(1)<<bits));
    }
}
int main(int argc,char **argv) {
    CHECK(argc==1 || (argc==2 && !std::strcmp(argv[1],"full")));
    for(const D base:{hsw::legacy_base,hsw::wide_base}) {
        for(const D off:{D(0),D(1),D(65536),D(0xfffffc),D(0xffffff),D(0x1000000),
                         D(0x1000001),D(0x3fff0000),D(0x40000000),D(0x5fffffff),D(0xfffffffe)}) {
            const D ptr=base+off;
            CHECK(hsw::arena_offset(op,U(ptr),U(ptr>>32),base)==off);
            CHECK(hsw::leaf_hi(op,U(ptr),base)==ptr>>32);
            for(const U flip:{1u,2u,0x10000u,0x80000000u})
                CHECK(hsw::arena_offset(op,U(ptr),U(ptr>>32)^flip,base)==UINT32_MAX);
        }
        const D prev=base-4;
        CHECK(hsw::arena_offset(op,U(prev),U(prev>>32),base)==UINT32_MAX);
    }
    D boundary=0;
    for(U bits=26;bits<=30;++bits) for(U s=2;s<=4;++s)
        for(U prefix:{0u,16u,64u,65536u,0x7ffffff0u}) {
            for(D cut=0;cut<=16;++cut) {
                const D seam=cut<<bits;
                if (seam<prefix) continue;
                for(int i=-3;i<=3;++i) {
                    check(((seam-prefix)>>s)+i,s,prefix,bits);
                    ++boundary;
                }
            }
            for(D index:{D(0),D(0xffffffff),D(1)<<32,(D(1)<<32)+1,D(1)<<62,UINT64_MAX}) {
                check(index,s,prefix,bits);
                ++boundary;
            }
        }
    U rng=7;
    for(U i=0;i<1000000;++i) {
        rng=rng*1664525u+1013904223u;
        check(rng,2+i%3,(rng>>1)&0xfffffff0,26+i%5);
    }
    std::printf("PASS limbs abi=%zu boundaries=%llu random=1000000 tag_aliases=88\n",sizeof(void*)*8,(unsigned long long)boundary);
    if(argc==1) return 0;
    D checksum=0;
    for(U i=0;i<(1u<<30);++i) {
        const auto input=hsw::storage(op,i,0u,4,0,30);
        const auto output=hsw::storage(op,i,0u,2,0,30);
        const D a=(D(input.slot)<<30)+input.offset;
        const D b=(D(output.slot)<<30)+output.offset;
        CHECK(a==D(i)*16 && b==D(i)*4);
        checksum+=a+b;
    }
    CHECK(checksum==D(10)*(D(1)<<30)*((D(1)<<30)-1));
    std::printf("PASS host address pairs=1073741824 checksum=%llu shaders=0\n",(unsigned long long)checksum);
}
