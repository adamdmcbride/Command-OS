// SPDX-License-Identifier: MIT
// The integer oracle never invokes either of the tested templates.
#include "reference.hpp"
#include "binary32.hpp"
#include "before.hpp"
#include "nested.hpp"
#include <cstdio>
#include <initializer_list>
#include <cassert>
using namespace exact;
struct Cpu {
    using Word=W;
    W constant(W v) const {return v;}
    W pick(W c,W a,W b) const {return c?a:b;}
};
constexpr W inf=255*u,sign=0x80000000u,nan32=0x7fc00000u;
static Wide quotients,roots,mismatches;
static void divide(W x,W y) {
    const W expected=div_ref(x,y);
    const W actual=binary32::Normal<Cpu>{}.div(x,y);
    const W old=before::Normal<Cpu>{}.div(x,y);
    if(actual!=expected||old!=expected) {
        std::fprintf(stderr,"division x=%08x y=%08x new=%08x old=%08x ref=%08x\n",x,y,actual,old,expected);
        std::abort();
    }
    ++quotients;
}
static W ref(W x,int power) {
    if ((x&~sign)<u) return (x&sign)|inf;
    if (x>inf) return nan32;
    if (x==inf) return 0;
    const W e=x/u;
    const W sig=sqrt_sig(Wide(u+x%u)<<(23+((e+1)&1)));
    return div_ref(W(127+power)*u,((e+127)/2-1)*u+sig);
}
static void paired(W x,int scale) {
    W seed=0;
    const W after=binary32::Normal<Cpu>{}.root(x,true,scale,binary32::RootDomain::general,&seed);
    const W old=nested::Normal<Cpu>{}.root(x,true,scale);
    const W wanted=ref(x,scale);
    assert(after==wanted && old==wanted);
    assert(seed>=126*u && seed<=127*u);
    ++roots;
}
int main() {
    for(W f=0;f<u;++f) {
        const W y=127*u+f, shuffled=127*u+((1664525u*f+1013904223u)%u);
        for(W x:{127*u,128*u-1,y,y-1,y+1,shuffled}) divide(x,y);
        for(W x:{y,y+u}) {
            paired(x,0);
            paired(x,int(f%125)-62);
            if (binary32::estimate(x,true)!=ref(x,0)) ++mismatches;
        }
    }
    for(W e=0;e<256;++e) for(W d=0;d<256;++d)
        for(W a:{0u,1u,u/2,u-2,u-1})for(W b:{0u,1u,u/2,u-2,u-1})
            for(W s:{0u,sign})for(W t:{0u,sign}) divide((e*u+a)|s,(d*u+b)|t);
    for(W e=0;e<256;++e)for(W f:{0u,1u,u/2,u-2,u-1})for(W s:{0u,sign})
        for(int i=-62;i<=62;++i) paired((e*u+f)|s,i);
    assert(mismatches>0 && quotients==56885248 && roots==33874432);
    std::printf("ARITH_PASS divide=%llu paired=%llu single_round_errors=%llu\n",
        (unsigned long long)quotients,(unsigned long long)roots,(unsigned long long)mismatches);
}
