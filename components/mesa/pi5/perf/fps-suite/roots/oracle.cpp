// SPDX-License-Identifier: MIT
// Exact integer oracle for two exponent parities and normalized division.
// The implementation under test is included independently of the parent.
#include "reference.hpp"
using namespace exact;
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include "binary32.hpp"

namespace {
struct Cpu {
    using Word=uint32_t;
    Word constant(Word x) const {return x;}
    Word pick(Word cond,Word a,Word b) const {return cond?a:b;}
};
static Wide checks;
void expect(W x,W y,W got,W want) {
    if (got!=want) {
        std::fprintf(stderr,"FAIL x=%08x y=%08x got=%08x want=%08x\n",x,y,got,want);
        std::exit(1);
    }
    ++checks;
}
}
int main() {
    binary32::Normal<Cpu> ir{};
    for (W i=0;i<u;++i) {
        for (W p=0;p<2;++p) {
            W x=(127+p)*u+i;
            W q=sqrt_sig(Wide(u+i)<<(23+p));
            for(bool vertex:{false,true}) {
                ir.vertex=vertex;
                expect(x,0,ir.root(x),126*u+q);
                expect(x,1,ir.root(x,true),125*u+rounded(Wide(1)<<47,q));
            }
        }
        const W y=127*u+i;
        for(W x:{127*u,128*u-1,y-1,y,y+1,127*u+((1664525u*i+1013904223u)%u)})
            expect(x,y,ir.div(x,y),div_ref(x,y));
    }
    constexpr W cases[]={0u,1u,u-1,u,u+1,2*u-1,126*u,127*u,127*u+1,
                         128*u-1,128*u,253*u,255*u-1,255*u,255*u+1,256*u-1};
    for(W x:cases) for(W y:cases) for(W sx:{0u,1u<<31}) for(W sy:{0u,1u<<31})
        expect(x|sx,y|sy,ir.div(x|sx,y|sy),div_ref(x|sx,y|sy));
    std::printf("ORACLE_PASS checks=%llu\n",(unsigned long long)checks);
}
