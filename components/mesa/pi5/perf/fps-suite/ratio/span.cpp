// SPDX-License-Identifier: MIT
// For each denominator, bound ALL numerators in [b, 2b).
// CPU proof with a specified SFU input window. No CPU emulation of V3D.
#include "reference.hpp"
#include "binary32.hpp"
#include <cstdio>
#include <algorithm>
using namespace exact;
using namespace binary32;
static Wide distance(Wide a,Wide b){return a>b?a-b:b-a;}
int main(){
    constexpr W margin=31;
    constexpr Wide aim=Wide(4)*u*u;
    Wide worst=0,rows=0,max_product=0,max_correction=0,max_initial=0;
    for (W b=u;b<2*u;++b){
        const W expected=rounded(Wide(1)<<47,b);
        const W hardware_model=estimate(b|(126*u),false);
        if(distance(hardware_model-125*u,expected)>margin)return 1;
        // The encoded seed, its float value and its truncated multiplier
        // are monotonic. Check both extremes of each interval.
        for(W r:{expected-margin,expected+margin}){
            const W s=125*u+r;
            const double scaled=double(as_float(s))*(4*u);
            const W fixed=W(scaled);
            if(scaled!=double(fixed))return 2;
            // Absolute relative seed error <= 32/u.
            Wide err=distance(Wide(fixed)*b,aim);
            worst=std::max(worst,err);
            if(err>Wide(32)*4*u)return 3;
            // Maximum numerator in the two ranges a<b and a>=b.
            // Conversion to float and multiplication are monotonic in a.
            for(W a:{b-1,2*u-1}){
                if(a<u) continue;
                const W less=a<b;
                const W initial=times(a+126*u,s)+(less<<23)-(126*u+40);
                if(initial>=2*u)return 4;
                max_initial=std::max(max_initial,Wide(initial));
            }
            // Seed times normalized numerator differs by <= 64 in
            // significand units. See README for crossings and rounding.
            constexpr Wide span=106;
            const Wide residual=span*b;
            if(residual>=0x80000000u)return 5;
            const Wide k=r>>10;
            const Wide product=((residual+32767)>>15)*k;
            max_product=std::max(product,max_product);
            if(product>=0x80000000u || k>=(1u<<23))return 6;
            // |floor(err/2^15)*k / 2^22 - err/b| times 2^37
            const Wide deviation=span*distance(b*k,Wide(1)<<37)+(k<<15);
            if(deviation>=(Wide(1)<<36))return 7;
            max_correction=std::max(max_correction,deviation);
            rows++;
        }
    }
    std::printf("SPAN_PASS divisors=%u seeds=%llu extrema=%llu relative_num=%llu initial=%llu product=%llu correction_num=%llu\n",
        u,(unsigned long long)(Wide(u)*(2*margin+1)),(unsigned long long)rows,
        (unsigned long long)worst,(unsigned long long)max_initial,
        (unsigned long long)max_product,(unsigned long long)max_correction);
}
