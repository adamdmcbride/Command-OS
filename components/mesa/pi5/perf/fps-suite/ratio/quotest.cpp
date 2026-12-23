// SPDX-License-Identifier: MIT
// Exercise the fragment path with the complete set of normalized divisors,
// carry and borrow boundaries and a permutation of the numerator field.
#include "reference.hpp"
#include "binary32.hpp"
#include <cstdio>
#include <initializer_list>
using namespace exact;
struct Cpu {
    using Word=W;
    W constant(W x)const{return x;}
    W pick(W c,W x,W y)const{return c?x:y;}
};
int main(){
    binary32::Normal<Cpu> ir{};
    Wide checks=0;
    for(W i=0;i<u;i++){
        const W b=u+i;
        const W perm=(i*1664525u+1013904223u)%u;
        for(W a:{u,2*u-1,b,b+(b<2*u-1),b-(b>u),u+perm}){
            W x=126*u+a,y=126*u+b;
            if(ir.div(x,y)!=div_ref(x,y))return 1;
            ++checks;
        }
        for(W y:{127*u+i,128*u+i}){
            for(W x:{127*u+perm,127*u}){
                if(ir.div(x,y)!=div_ref(x,y))return 2;
                ++checks;
            }
            if(ir.reciprocal(y)!=div_ref(127*u,y))return 3;
            ++checks;
        }
    }
    std::printf("FRAGMENT_PASS checks=%llu\n",(unsigned long long)checks);
}
