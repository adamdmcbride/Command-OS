// SPDX-License-Identifier: MIT
// Scope is exact parity with the selected arithmetic path.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#define binary32 previous
#include "prev/binary32.hpp"
#undef binary32
#include "patch/binary32.hpp"

struct Cpu {
    using Word = uint32_t;
    Word constant(Word w) const { return w; }
    Word pick(Word p,Word y,Word n) const { return p ? y : n; }
};
static uint64_t checks;
static void equal(uint32_t before, uint32_t after) {
    if(before!=after) {
        std::fprintf(stderr,"difference %llu %08x %08x\n",
            (unsigned long long)checks,before,after);
        std::exit(1);
    }
    ++checks;
}
int main() {
    previous::Normal<Cpu> before{};
    binary32::Normal<Cpu> after{};
    uint32_t state=0xb829ac25;
    for(uint32_t i=0;i<0x800000u;++i) {
        uint32_t b=i|0x800000;
        uint32_t seed=after.seed(b);
        equal(before.seed(b),seed);
        if(seed>0x1ffffu) return 2;
        for(uint32_t x:{0x3f800000u+i,0x40000000u+i}) {
            equal(before.root(x),after.root(x));
            equal(before.root(x,true),after.root(x,true));
        }
        state=state*1664525u+1013904223u;
        auto y=i|(state&0xff800000u);
        equal(before.reciprocal(y),after.reciprocal(y));
        for(auto a:{state,y-1,y,y+1,0x3f800000u,0x3fffffffu})
            equal(before.div(a,y),after.div(a,y));
    }
    if(checks!=100663296) return 3;
    for(auto x:{0u,0x80000000u,1u,0x007fffffu,0x800000u,0x7f7fffffu,
                0x7f800000u,0xff800000u,0xffc12345u,0x7fa00001u})
        for(bool vertex:{false,true}) {
            before.vertex=after.vertex=vertex;
            for(int s:{-62,0,62}) equal(before.root(x,true,s),after.root(x,true,s));
            equal(before.root(x),after.root(x));
        }
    std::printf("same %llu\n",(unsigned long long)checks);
}
