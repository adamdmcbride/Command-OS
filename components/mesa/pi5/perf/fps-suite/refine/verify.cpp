// SPDX-License-Identifier: MIT
#include "reference.hpp"
#include "binary32.hpp"
#include <cstdio>
#include <initializer_list>
using namespace exact;
struct Cpu {
    using Word=W;
    W constant(W n)const{return n;}
    W pick(W c,W a,W b)const{return c?a:b;}
};
int main() {
    binary32::Normal<Cpu> ir{};
    for (W m=0;m<u;m++) {
        W b=u+m, r=ir.seed(b);
        W err=0u-r*b;
        W q=(r<<8)+binary32::floor_shift(binary32::floor_shift(err,11)*r,20);
        if(r>=u || q*b!=binary32::product24(q,b))return 1;
        W x=127*u+m;
        if(ir.reciprocal(x)!=div_ref(127*u,x))return 2;
        if(ir.reciprocal(x|0x80000000u)!=div_ref(127*u,x|0x80000000u))return 3;
    }
    for (W e=1;e<255;e++)
    for (W m:{0u,1u,42u,u/2,u-2,u-1})
    for (int s=-62;s<=62;s++) {
        const W x=e*u+m;
        W q=sqrt_sig(Wide(u+m)<<(23+((e+1)&1)));
        W target=div_ref(W(127+s)*u,((e+127)/2-1)*u+q);
        for (bool vertex:{true,false}) {
            ir.vertex=vertex;
            if(ir.root(x,true,s)!=target)return 4;
        }
    }
    std::puts("EXTRA_OK reciprocal=16777216 scaled_inverse=381000");
}
