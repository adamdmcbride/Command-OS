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
    const binary32::Normal<Host> math{{},false,true};
    for (uint32_t d=0x3f7fffff;d<=0x3f800001;++d) {
        uint64_t full=0;
        for (uint64_t i=0;i<(1ull<<32);++i) {
            const uint32_t x=uint32_t(i), f=x&0x7fffffu;
            const uint32_t want=exact::div_ref(x,d);
            if (math.near_one(x,d)!=want) {
                std::fprintf(stderr,"mismatch %08x %08x %08x %08x\n",x,d,math.near_one(x,d),want);
                return 1;
            }
            if ((x&255)==0 || f>=0x7ffffcu || f<=4 || f-0x3ffffcu<12) {
                assert(math.div(x,d)==want);
                ++full;
            }
        }
        std::printf("NEAR_ONE_PASS d=%08x oracle=4294967296 prior=%llu\n",d,(unsigned long long)full);
        std::fflush(stdout);
    }
}
