// SPDX-License-Identifier: MIT
// Use the exact stage flags of the real shader pass. Exercise the extra
// vertex path directly, including callers with proven finite inputs.
#include "reference.hpp"
#include "binary32.hpp"
#include <cstdio>
#include <initializer_list>
using namespace exact;

namespace {
struct Cpu {
    using Word=W;
    W constant(W x)const{return x;}
    W pick(W c,W x,W y)const{return c?x:y;}
};
constexpr W sign=1u<<31, inf=255*u, nan=0x7fc00000;
W root_ref(W x,bool inverse) {
    if((x&~sign)<u) return (x&sign)|(inverse?inf:0);
    if(x>inf) return nan;
    if(x==inf) return inverse?0:inf;
    W e=x/u, n=(e+127)/2;
    W r=(n-1)*u+sqrt_sig(Wide(u+x%u)<<(23+((e+1)&1)));
    return inverse?div_ref(127*u,r):r;
}
Wide checks=0;
void check(W actual,W expected,W x,W y) {
    if(actual!=expected){
        std::fprintf(stderr,"FAIL %08x %08x got=%08x want=%08x\n",x,y,actual,expected);
        std::exit(1);
    }
    ++checks;
}
}
int main(){
    binary32::Normal<Cpu> vs{{},true,false};
    for(W i=0;i<2*u;++i) {
        W x=127*u+i, y=127*u+((i*1664525u+1013904223u)%u);
        check(vs.root(x),root_ref(x,false),x,0);
        check(vs.root(x,true),root_ref(x,true),x,1);
        check(vs.reciprocal(x),div_ref(127*u,x),x,2);
        W q=div_ref(y,x);
        check(vs.div(y,x),q,y,x);
        check(vs.div(y,x,true,true),q,y,x);
        check(vs.div(y,x|sign,true,false),q|sign,y,x|sign);
    }
    for(W a=0;a<256;++a) for(W f:{0u,1u,u/2,u-2,u-1})
    for(W sx:{0u,sign}) {
        W x=sx|(a*u+f);
        check(vs.root(x),root_ref(x,false),x,0);
        check(vs.root(x,true),root_ref(x,true),x,1);
        check(vs.reciprocal(x),div_ref(127*u,x),x,2);
        for(W b=0;b<256;++b) for(W g:{0u,1u,u/2,u-2,u-1})
        for(W sy:{0u,sign}) {
            W y=sy|(b*u+g);
            check(vs.div(x,y),div_ref(x,y),x,y);
        }
    }
    if(checks!=107224576)return 2;
    std::printf("VERTEX_CPU_PASS words=%llu\n",(unsigned long long)checks);
}
