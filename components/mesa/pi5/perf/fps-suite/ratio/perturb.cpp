// SPDX-License-Identifier: MIT
// Test the exact emitted template with forced SFU errors, including
// exponent transitions, on the complete normalized denominator domain.
#include "reference.hpp"
#include "binary32.hpp"
#include <cstdio>
#include <initializer_list>
using namespace exact;
using namespace binary32;
struct Cpu {
    using Word=W;
    W constant(W x)const{return x;}
    W pick(W c,W x,W y)const{return c?x:y;}
};
int main(){
    Normal<Cpu> ir{};
    Wide count=0;
    for(W b=u;b<2*u;b++) {
        const W seed=125*u+rounded(Wide(1)<<47,b);
        for(W raw:{seed-31,seed+31}){
            for(W a:{u,b-1,b,b+1,2*u-1,u+((b*1664525u+1013904223u)%u)}) {
                if(a<u||a>=2*u)continue;
                const W less=a<b;
                const W n=a<<less;
                const W h=times(a+126*u,raw)+(less<<23)-(126*u+40);
                W low=n<<23;
                if(h>=2*u)return 1;
                W q=ir.quotient_estimate(h,low-product24(h,b),raw-125*u);
                if(q>=2*u)return 2;
                q+=(((b>>1)-(low-product24(q,b)))>>31);
                if(q!=rounded(Wide(n)<<23,b))return 3;
                ++count;
            }
        }
    }
    std::printf("PERTURB_PASS checks=%llu\n",(unsigned long long)count);
}
