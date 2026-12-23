// SPDX-License-Identifier: MIT
#include "reference.hpp"
#include "binary32.hpp"
#include "injected.hpp"
#include <cassert>
#include <cstdio>
#include <cstdint>
using namespace exact;
struct Cpu {
    using Word=W;
    W constant(W v) const {return v;}
    W pick(W c,W a,W b) const {return c?a:b;}
};

int main(){
    Wide pairs=0, crossed=0;
    using Domain=injected::RootDomain;
    const injected::Normal<Cpu> test{Cpu{}, false, true, true};
    for(W x=127*u;x<129*u;++x){
        const W sig=sqrt_sig(Wide(u+x%u)<<(23+((x/u+1)&1)));
        const W expected=126*u+sig;
        const W reciprocal=div_ref(127*u,expected);
        const W center=binary32::estimate(x,true);
        for(int i=-31;i<=31;++i){
            injected::raw=center+i;
            W product=binary32::times(x,injected::raw);
            assert(product>=126*u);
            crossed+=product>=128*u;
            auto check=[&](Domain domain){
                W seed=0;
                W result=test.root(x,true,0,domain,&seed);
                assert(result==reciprocal && seed==injected::raw);
                assert(test.root(x,false,0,domain)==expected);
            };
            check(Domain::general);
            check(Domain::squares);
            ++pairs;
        }
    }
    assert(pairs==1056964608 && crossed>0);
    std::printf("ROOT_PASS pairs=%llu capped=%llu\n",
        (unsigned long long)pairs,(unsigned long long)crossed);
}
