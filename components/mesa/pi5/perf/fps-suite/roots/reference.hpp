// SPDX-License-Identifier: MIT
#pragma once
#include <cmath>
#include <cstdlib>
#include <cstdint>
namespace exact {
using W=uint32_t;
using Wide=uint64_t;
constexpr W u=1u<<23;
inline W rounded(Wide a,W b) {
    const Wide q=a/b,r=a%b;
    return W(q+(2*r>b || (2*r==b && (q&1))));
}
inline W sqrt_sig(Wide a) {
    // The double estimate is only used to locate an integer. Verify
    // the bracketing squares before deciding rounding in integers.
    const Wide q=Wide(std::sqrt(double(a)));
    if(q*q>a || (q+1)*(q+1)<=a) std::abort();
    return W(q+(a-q*q>q));
}
inline W div_ref(W a,W b) {
    auto mag=[](W x){x&=0x7fffffffu;return x<u?0:x;};
    const W x=mag(a),y=mag(b),sign=(a^b)&0x80000000u,inf=255*u;
    if (x>inf || y>inf || (x==y && (x==0 || x==inf))) return sign|0x7fc00000;
    if (!x || y==inf) return sign;
    if (!y || x==inf) return sign|inf;
    const W m=u+x%u,n=u+y%u;
    int e=int(x/u)-int(y/u)+127-(m<n);
    if(e>=255) return sign|inf;
    if(e<0) return sign;
    if(!e) return sign|(rounded(Wide(m)<<(22+(m<n)),n)==u?u:0);
    return sign|((e-1)*u+rounded(Wide(m)<<(23+(m<n)),n));
}
}
