// SPDX-License-Identifier: MIT
// Exhaust the underflow selection for all normal operand pairs by
// collapsing equal exponent and significand differences. A quotient
// surviving the selection is the same packed word in both paths.
#include <cstdint>
#include <cstdio>
using W=uint32_t;
constexpr W u=1u<<23;
enum class Pick : W { zero, rounded, minimum };
constexpr Pick expected(int exponent,int diff) {
    // Exact significand ratio in [1/2,2). Without a borrow only
    // (2u-1)/u can reach the half-unit threshold at exponent zero.
    if (exponent>0 || (exponent==0 && diff>=0)) return Pick::rounded;
    if (exponent==-1 && diff==int(u)-1) return Pick::minimum;
    return Pick::zero;
}
constexpr Pick actual(int exponent,int diff) {
    W code=W(exponent)*u+W(diff);
    if(code<0xbf000000u) return Pick::rounded;
    return code-(W(diff)>>31)==0xffffffffu ? Pick::minimum : Pick::zero;
}
int main() {
    static_assert(actual(-1,u-1)==Pick::minimum);
    static_assert(actual(0,-1)==Pick::zero);
    static_assert(actual(0,0)==Pick::rounded);
    static_assert(actual(-127,1-int(u))==Pick::zero);
    static_assert(actual(379,u-1)==Pick::rounded);
    uint64_t total=0, minimum=0, rounded=0;
    for (int e=-127;e<=379;e++) {
        uint64_t errors=0;
        for(int d=1-int(u);d<int(u);d++) {
            const auto pick=actual(e,d);
            errors+=pick!=expected(e,d);
            minimum+=pick==Pick::minimum;
            rounded+=pick==Pick::rounded;
        }
        if(errors) {std::fprintf(stderr,"exponent=%d errors=%llu\n",e,(unsigned long long)errors);return 1;}
        total+=2*u-1;
    }
    if(minimum!=1 || rounded!=379ull*(2*u-1)+u) return 2;
    std::printf("CLASS_PASS pairs=%llu round=%llu min=%llu\n",
        (unsigned long long)total,(unsigned long long)rounded,(unsigned long long)minimum);
}
