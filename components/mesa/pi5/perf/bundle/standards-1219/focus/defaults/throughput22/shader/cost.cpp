// SPDX-License-Identifier: MIT
// Count only scalar expressions reachable from the result. A select
// references all of its arguments. Constants and inputs are free.
// This deliberately does not guess instruction combining or QPU costs.
#include <array>
#include <cassert>
#include <cstdio>
#include "binary32.hpp"

namespace model {
struct Word { unsigned id; };
struct Op { Word a,b,c; bool visited; };
static std::array<Op,160> ops;
static unsigned index;
static Word node(Word a,Word b={},Word c={}) {
    ops.at(++index)={a,b,c,false};
    return {index};
}
static unsigned count(Word x) {
    if (!x.id) return 0;
    auto &n=ops.at(x.id);
    if(n.visited) return 0;
    n.visited=true;
    return 1+count(n.a)+count(n.b)+count(n.c);
}
struct Emit {
    using Word=model::Word;
    Word pick(Word cond,Word a,Word b) const {return node(cond,a,b);}
    Word constant(unsigned) const {return {};}
};
#define BINARY(name) Word name(Word x,Word y) {return node(x,y);}
BINARY(operator+) BINARY(operator-) BINARY(operator&) BINARY(operator|)
BINARY(operator^) BINARY(operator>>) BINARY(operator<<) BINARY(operator<)
BINARY(operator==) BINARY(product24) BINARY(signed24)
BINARY(upper_clamp) BINARY(times)
#undef BINARY
Word estimate(Word x,bool) {return node(x);}
Word floor_shift(Word x,unsigned) {return node(x);}
unsigned measure(bool inverse,binary32::RootDomain d) {
    index=0;
    return count(binary32::Normal<Emit>{}.root({},inverse,0,d));
}
}

int main() {
    using binary32::RootDomain;
    for(bool inverse:{false,true}) {
        unsigned base=model::measure(inverse,RootDomain::general);
        unsigned trial=model::measure(inverse,RootDomain::squares);
        assert(base>trial);
        std::printf("scalar_model inverse=%u general=%u squares=%u\n",unsigned(inverse),base,trial);
    }
}
