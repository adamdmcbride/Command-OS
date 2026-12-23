// SPDX-License-Identifier: MIT
// Check every normalized denominator and each allowed encoded SFU seed.
#include "reference.hpp"
#include "binary32.hpp"
#include <algorithm>
#include <cstdio>
#include <initializer_list>

using namespace exact;
namespace {
struct Cpu {
    using Word=W;
    W constant(W x)const{return x;}
    W pick(W c,W x,W y)const{return c?x:y;}
};
void check(bool ok,W b,W r) {
    if (!ok) {
        std::fprintf(stderr,"HOLD b=%08x seed=%08x\n",b,r);
        std::exit(1);
    }
}
}

int main() {
    binary32::Normal<Cpu> ir{};
    Wide seeds=0, checks=0, bound=0;
    for (W b=u;b<2*u;++b) {
        const W q=rounded(Wide(1)<<47,b);
        const W mid=125*u+q;
        check(binary32::estimate(b|0x3f000000u,false)==mid,b,mid);
        for (W raw=mid-31;raw<=mid+31;++raw) {
            const W r=raw-125*u-32;
            const Wide e=(Wide(1)<<47)-Wide(r)*b;
            check(r<2*u && e<(Wide(1)<<31),b,raw);
            bound=std::max(bound,e);
            const W g=ir.reciprocal_guess(b,raw);
            check(g<2*u && (g==q || g+1==q),b,raw);
            check(g+(((b>>1)+binary32::product24(g,b))>>31)==q,b,raw);
            ++seeds;
        }
        for (W exponent=0;exponent<256;++exponent) {
            for (W sign:{0u,256*u}) {
                const W x=sign|(exponent*u+(b-u));
                const W want=div_ref(127*u,x);
                check(ir.reciprocal(x)==want,x,mid);
                ++checks;
            }
        }
    }
    for(W exponent=0;exponent<256;++exponent) {
        for(W f:{0u,1u,u/2,u-2,u-1}) for(W sign:{0u,256*u}) {
            const W x=sign|(exponent*u+f);
            for (W mode:{0u,1u,2u}) {
                ir.vertex=mode==1;
                ir.compact=mode==2;
                check(ir.reciprocal(x)==div_ref(127*u,x),x,mode);
                ++checks;
            }
            if(!sign && exponent>=95 && exponent<=190) {
                check(ir.reciprocal(x,true)==div_ref(127*u,x),x,3);
                ++checks;
            }
        }
    }
    if(seeds!=528482304ull || checks!=(Wide(1)<<32)+8160)return 2;
    std::printf("RECIPROCAL_PASS seeds=%llu checks=%llu max_residual=%llu\n",
        (unsigned long long)seeds,(unsigned long long)checks,(unsigned long long)bound);
}
