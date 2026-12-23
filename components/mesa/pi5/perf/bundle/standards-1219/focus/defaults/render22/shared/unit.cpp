// SPDX-License-Identifier: MIT
#include "binary32.hpp"
#include "reference.hpp"
#include <cassert>
#include <cstdio>
#include <cstdint>
struct Host {
    using Word=uint32_t;
    Word constant(Word x) const { return x; }
    Word pick(Word b, Word y, Word n) const { return b ? y : n; }
};
int main(){
    const binary32::Normal<Host> math{};
    uint64_t n=0, full=0;
    for (uint64_t i=0;i<(1ull<<32);++i) {
        const uint32_t x=uint32_t(i);
        const uint32_t want=exact::div_ref(x,0x3f800000u);
        assert(math.by_one(x)==want);
        ++n;
        if ((x&255)==0 || (x&0x7fffffu)>=0x7ffffcu || (x&0x7fffffu)<=4) {
            assert(math.div(x,0x3f800000u)==want);
            ++full;
        }
    }
    std::printf("BY_ONE_PASS oracle=%llu prior=%llu\n",(unsigned long long)n,(unsigned long long)full);
}
