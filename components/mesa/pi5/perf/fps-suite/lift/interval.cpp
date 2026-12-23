// SPDX-License-Identifier: MIT
// Exhaust both exponent parities and every pair of integer estimates in
// a +/-32 step window. An inverse estimate only affects the first step
// through its high 14 bits. Enumerate each distinct bucket, then test
// every inverse estimate independently against the corrected root.
#include "reference.hpp"
#include "binary32.hpp"
#include <algorithm>
#include <cstdio>
using namespace exact;

struct Cpu {
    using Word=W;
    W constant(W x) const { return x; }
    W pick(W c,W x,W y) const { return c?x:y; }
};
int main(){
    using namespace binary32;
    Normal<Cpu> ir{};
    Wide square=0,reciprocal=0,pairs=0;
    constexpr W span=32;
    for (W i=0;i<2*u;i++) {
        const W a=(u+i%u)<<(i/u);
        const W q=sqrt_sig(Wide(a)<<23);
        const W target=rounded(Wide(1)<<47,q);
        const W t=127*u+i, s=estimate(t,true);
        const W r=upper_clamp(s-125*u,2*u-1);
        const W h=upper_clamp(times(t,s)-126*u,2*u-1);
        const W low=target-span, high=std::min(target+span,2*u-1);
        const W head=q-span, tail=std::min(q+span,2*u-1);
        if(h<head||h>tail||r<low||r>high)return 1;
        for(W k=low>>10;k<=high>>10;k++) {
            for(W v=head;v<=tail;v++) {
                W delta=(a<<23)-product24(v,v);
                W guess=v+floor_shift(signed24(floor_shift(delta,15),k),23);
                if(guess>=2*u)return 2;
                W gap=(a<<23)-product24(guess,guess);
                if(guess+((guess-gap)>>31)!=q)return 3;
                square++;
            }
        }
        for(W v=low;v<=high;v++) {
            W g=ir.quotient_estimate(v,0u-product24(v,q),v);
            if(g>2*u || (g==2*u && q!=u))return 4;
            W residual=0u-product24(g,q);
            if(g+(((q>>1)-residual)>>31)!=target)return 5;
            reciprocal++;
        }
        pairs+=Wide(tail-head+1)*(high-low+1);
    }
    std::printf("INTERVAL_PASS normalized=%u root=%llu reciprocal=%llu pairs=%llu\n",
        2*u,(unsigned long long)square,(unsigned long long)reciprocal,(unsigned long long)pairs);
}
