// SPDX-License-Identifier: MIT
// Only the model's estimate function is replaced in injected.hpp.
#include "reference.hpp"
#include "binary32.hpp"
#include "injected.hpp"
#include "previous_seed.hpp"
#include <cstdio>
#include <cassert>
#include <initializer_list>
using namespace exact;
struct Cpu {
    using Word=W;
    W constant(W v) const {return v;}
    W pick(W c,W a,W b) const {return c?a:b;}
};
int main(){
    Wide count=0, divisions=0;
    previous_seed::raw=0x3f190b68;
    const W witness=previous_seed::Normal<Cpu>{}.root(0x403311c5,true);
    assert(witness==0x3f190ac2);
    injected::raw=previous_seed::raw;
    assert(injected::Normal<Cpu>{}.root(0x403311c5,true)==0x3f190b87);
    std::puts("NEGATIVE_PASS x=403311c5 seed=3f190b68 old=3f190ac2 corrected=3f190b87");
    for(W f=0;f<u;++f) {
        const W y=127*u+f;
        const W center=binary32::estimate(y,false);
        for(W x:{127*u,128*u-1,y,y-(f>0),y+(f+1<u),127*u+((1664525u*f+1013904223u)%u)}) {
            const W want=div_ref(x,y);
            for(int i:{-31,31}) {
                injected::raw=center+i;
                assert(injected::Normal<Cpu>{}.div(x,y)==want);
                ++divisions;
            }
        }
    }
    assert(divisions==100663296);
    std::printf("QUOTIENT_PASS perturbed=%llu\n",(unsigned long long)divisions);
    for(W x=127*u;x<129*u;++x) {
        const W sig=sqrt_sig(Wide(u+x%u)<<(23+((x/u+1)&1)));
        const W expected=div_ref(127*u,126*u+sig);
        const W center=binary32::estimate(x,true);
        for(int i=-31;i<=31;++i){
            injected::raw=center+i;
            W captured=0;
            const W got=injected::Normal<Cpu>{}.root(x,true,0,injected::RootDomain::general,&captured);
            if(injected::Normal<Cpu>{}.root(x)!=126*u+sig || got!=expected || captured!=injected::raw) {
                std::fprintf(stderr,"REFUSED x=%08x seed=%08x got=%08x expected=%08x\n",x,injected::raw,got,expected);
                return 1;
            }
            ++count;
        }
    }
    assert(count==1056964608);
    std::printf("ENVELOPE_PASS inputs=16777216 seeds=63 pairs=%llu\n",(unsigned long long)count);
}
