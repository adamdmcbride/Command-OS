// SPDX-License-Identifier: MIT
// Host arithmetic model for 1 / round_binary32(sqrt(x)).
#include "reference.hpp"
#include "binary32.hpp"
#include "nested.hpp"
#include <cstdio>
#include <initializer_list>

namespace {
using namespace exact;
struct Cpu {
    using Word=W;
    W constant(W x) const { return x; }
    W pick(W t,W a,W b) const { return t?a:b; }
};
constexpr W sign=0x80000000u, inf=255*u;
W expected(W x) {
    if((x&~sign)<u)return (x&sign)|inf;
    if(x>inf)return 0x7fc00000u;
    if(x==inf)return 0;
    const W e=x/u;
    const W significand=sqrt_sig(Wide(u+x%u)<<(23+((e+1)&1)));
    return div_ref(127*u,((e+127)/2-1)*u+significand);
}
Wide count, differences;
void trial(W x) {
    const W target=expected(x);
    if(count<33554432 && binary32::estimate(x,true)!=target)++differences;
    for(bool vertex:{false,true}) {
        const W a=nested::Normal<Cpu>{{},vertex,!vertex}.root(x,true);
        const W b=binary32::Normal<Cpu>{{},vertex,!vertex}.root(x,true);
        if(a!=target || b!=target) {
            std::fprintf(stderr,"HOLD input=%08x vs=%d nested=%08x once=%08x target=%08x\n",
                         x,vertex,a,b,target);
            std::exit(1);
        }
        ++count;
    }
}
}
int main() {
    for(W i=0;i<2*u;++i)trial(127*u+i);
    for(W e=0;e<256;e++)for(W f:{0u,1u,u/2,u-2,u-1}) {
        trial(e*u+f);
        trial(sign+e*u+f);
    }
    if(count!=33559552 || !differences)return 2;
    std::printf("PAIRED_PASS comparisons=%llu direct_mismatches=%llu\n",
                (unsigned long long)count,(unsigned long long)differences);
}
