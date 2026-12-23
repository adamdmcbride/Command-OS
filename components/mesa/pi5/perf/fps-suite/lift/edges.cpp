// SPDX-License-Identifier: MIT
// Signed FTZ and exact infinity/NaN payload policy for the vector-divisor path.
#include "reference.hpp"
#include "binary32.hpp"
#include <cstdio>
#include <initializer_list>
using namespace exact;
struct Cpu {
    using Word=W;
    W constant(W v) const {return v;}
    W pick(W k,W v,W f) const {return k?v:f;}
};
int main() {
    binary32::Normal<Cpu> ir{};
    Wide n=0;
    auto check=[&](W x,W y) {
        const W got=ir.div(x,y), want=div_ref(x,y);
        if (got!=want) {
            std::fprintf(stderr,"x=%08x y=%08x got=%08x expected=%08x\n",x,y,got,want);
            std::exit(1);
        }
        ++n;
    };
    for(W i=0;i<u;++i) {
        W x=127*u+i;
        for(W y:{i,255*u+i}) {
            check(x,y);
            check(y,x);
            check(y,0u);
            check(0u,y);
            check(255*u,y);
            check(y,255*u);
        }
    }
    for(W a=0;a<256;a++)for(W b=0;b<256;b++)
    for(W m:{0u,1u,u/2,u-2,u-1})for(W k:{0u,1u,u/2,u-2,u-1})
    for(W sx:{0u,1u<<31})for(W sy:{0u,1u<<31})
        check(sx|(a*u+m),sy|(b*u+k));
    std::printf("EDGES_PASS checks=%llu\n",(unsigned long long)n);
}
