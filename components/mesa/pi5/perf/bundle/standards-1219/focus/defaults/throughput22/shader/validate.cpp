// SPDX-License-Identifier: MIT
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include "binary32.hpp"
#include "reference.hpp"

using namespace exact;
struct Cpu {
    using Word=uint32_t;
    Word constant(Word v) const {return v;}
    Word pick(Word cond,Word a,Word b) const {return cond?a:b;}
};

static Wide checked;
static void check(W x,bool inverse,int scale,W expect)
{
    using Domain=binary32::RootDomain;
    binary32::Normal<Cpu> ir{};
    W before=ir.root(x,inverse,scale,Domain::general);
    W after=ir.root(x,inverse,scale,Domain::squares);
    if (before!=expect || after!=expect) {
        std::fprintf(stderr,"input %08x inverse %u scale %d old %08x new %08x expected %08x\n",
                     x,unsigned(inverse),scale,before,after,expect);
        std::exit(1);
    }
    ++checked;
}

int main()
{
    constexpr W inf=255*u,nan=0x7fc00000;
    for(W i=0;i<u;++i) {
        for(W p:{0u,1u}) {
            W x=(127+p)*u+i;
            W q=sqrt_sig(Wide(u+i)<<(23+p));
            check(x,false,0,126*u+q);
            check(x,true,0,125*u+rounded(Wide(1)<<47,q));
        }
        check(i,false,0,0);
        check(i,true,0,inf);
        if(i) for(W sign:{0u,0x80000000u}) {
            check((inf|sign)+i,false,0,nan);
            check((inf|sign)+i,true,0,nan);
        }
    }
    check(inf,false,0,inf);
    check(inf,true,0,0);
    for(int e=1;e<=254;++e) {
        const int parity=(e+127)%2;
        const int shift=(e-127-parity)/2;
        for(W i:{0u,1u,2u,u/2-1,u/2,u/2+1,u-2,u-1}) {
            W x=e*u+i;
            W q=sqrt_sig(Wide(u+i)<<(23+parity));
            check(x,false,0,(126+shift)*u+q);
            for(int scale=-62;scale<=62;++scale)
                check(x,true,scale,(125-shift+scale)*u+rounded(Wide(1)<<47,q));
        }
    }
    // The transformation must not apply to arbitrary signed inputs.
    binary32::Normal<Cpu> ir{};
    for(bool inv:{false,true}) {
        if (ir.root(0x80000000u,inv)!=((inv?inf:0)|0x80000000u) ||
            ir.root(0x80000000u,inv,0,binary32::RootDomain::squares)==ir.root(0x80000000u,inv))
            return 1;
    }
    std::printf("PASS integer_oracle=%llu signed_zero_controls=2\n",(unsigned long long)checked);
}
