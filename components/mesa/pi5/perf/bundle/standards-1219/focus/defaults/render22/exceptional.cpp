// SPDX-License-Identifier: MIT
#include "binary32.hpp"
#include "before.hpp"
#include "reference.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using namespace exact;
struct Cpu {
    using Word=W;
    W constant(W v) const {return v;}
    W pick(W c,W a,W b) const {return c?a:b;}
};
int main(){
    const binary32::Normal<Cpu> changed{};
    const before::Normal<Cpu> original{};
    const W inf=255*u, sign=0x80000000;
    Wide n=0;
    for(W i=0;i<u;++i){
        const W x=((1+i%254)*u+i) | (i&1 ? sign : 0);
        for(W d:{i,inf+i}) for(W b:{0u,sign}) {
            const W y=d|b, want=div_ref(x,y);
            assert(changed.div(x,y)==want && original.div(x,y)==want);
            assert(changed.div(y,x)==div_ref(y,x));
            n+=2;
        }
    }
    std::printf("SPECIAL_PASS %llu\n",(unsigned long long)n);
}
