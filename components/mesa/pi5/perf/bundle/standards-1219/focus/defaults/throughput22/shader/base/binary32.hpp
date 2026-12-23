// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <cmath>
#include <cstring>

// Exact reference lowering. The same code emits scalar 32-bit NIR for V3D
// and executes with unsigned integers in the standalone oracle comparison.
namespace binary32 {
// The V3D 24-bit multiplies still return the low 32 bits. Only narrow
// products of normalized significands or bounded fixed-point terms.
inline uint32_t product24(uint32_t x, uint32_t y) {
    return (x & 0xffffffu) * (y & 0xffffffu);
}
inline uint32_t signed24(uint32_t x, uint32_t y) {
    auto sx=[](uint32_t v) { return ((v & 0xffffffu)^0x800000u)-0x800000u; };
    return sx(x) * sx(y);
}
// Interpret the sign bit without relying on signed shifts or overflow.
inline uint32_t floor_shift(uint32_t x,unsigned n) {
    return ((x ^ 0x80000000u) >> n) - (0x80000000u >> n);
}
inline uint32_t upper_clamp(uint32_t x,uint32_t cap) { return x<cap ? x : cap; }
// Proven per lane by the NIR pass. Nonnegative includes +0 only.
enum class RootDomain { general, nonnegative, positive };
// A finite |divisor| > 1 whose 24-bit significand has odd part
// at most 181 after removing all trailing zeroes.
struct ShortDivisor {
    uint32_t bits, odd, shift;
    static ShortDivisor parse(uint32_t bits) {
        const uint32_t magnitude=bits & 0x7fffffffu;
        const uint32_t m=(magnitude & 0x7fffffu) | 0x800000u;
        if (magnitude<=0x3f800000u || magnitude>=0x7f800000u ||
            m==0x800000u || (m & 0xffffu))
            return {};
        uint32_t v=m>>16, k=7;
        while (!(v&1u)) {v>>=1; --k;}
        return v<=181 ? ShortDivisor{bits,v,k} : ShortDivisor{};
    }
};
inline uint32_t high_product(uint32_t x,uint32_t y) {
    return uint32_t(uint64_t(x)*y>>32);
}
// Host model. Device suitability is checked separately on [1,4).
inline float as_float(uint32_t v) {
    float x;
    std::memcpy(&x,&v,sizeof x);
    return x;
}
inline uint32_t as_word(float v) {
    uint32_t x;
    std::memcpy(&x,&v,sizeof x);
    return x;
}
inline uint32_t estimate(uint32_t x, bool root) {
    double v=as_float(x);
    return as_word(float(1.0/(root ? std::sqrt(v) : v)));
}
inline uint32_t times(uint32_t x, uint32_t y) {
    return as_word(as_float(x)*as_float(y));
}
template<class Ops> struct Normal {
    using W = typename Ops::Word;
    Ops op;
    // Select this schedule only in the vertex stage. Fragment lighting
    // retained a shorter program with the original exponent sequence.
    bool vertex=false;
    bool compact=true;
    W c(uint32_t n) const { return op.constant(n); }
    W mantissa(W x) const { return (x & c(0x7fffff)) | c(0x800000); }
    W exponent(W x) const { return (x >> c(23)) & c(255); }
    W choose(W t, W yes, W no) const { return op.pick(t, yes, no); }
    W seed(W b) const {
        const W d=b>>c(8);
        const W v=c(73728)-d;
        const W r=c(31775)+(product24(product24(v,v)>>c(15),c(42367))>>c(16));
        return ((product24(r,c(65536)-(product24(d,r)>>c(16))))>>c(15))+c(2);
    }
    // Reduce a low-word residual by a signed correction. The
    // normalized reciprocal seed has 24 fractional bits.
    W quotient_estimate(W initial,W error,W inverse) const {
        return initial+floor_shift(signed24(floor_shift(error,15),inverse>>c(10)),22);
    }
    W reciprocal(W x, bool positive_bounded=false) const {
        // Normalize once for both exact powers of two and the open
        // interval. The carry at b = 2^23 adjusts the packed exponent.
        const W sign=x & c(0x80000000), ax=x & c(0x7fffffff);
        const W zero=c(0), unit=c(0x800000), inf=c(0x7f800000);
        const W b=mantissa(x), r=seed(b);
        const W err=zero-product24(r,b);
        W q=(r<<c(8))+floor_shift(floor_shift(err,11)*r,20);
        const W residual=zero-product24(q,b);
        q=q+(((b>>c(1))-residual)>>c(31));
        W result=(c(252u<<23)-(ax & c(0x7f800000)))+q;
        // A proven [2^-32,2^64] input has a finite normal reciprocal.
        if (positive_bounded) return result;
        // Reciprocal of 2^126 is the smallest normal. The next input
        // rounds below that threshold. Preserve signed FTZ and NaNs.
        result=choose(c(253u<<23)<ax,zero,result);
        result=choose(ax<unit,inf,result);
        return sign | choose(inf<ax,c(0x7fc00000),result);
    }
    // Private V3D 7.1 trial. x is an exactly converted integer in [1,4096].
    // The hardware estimate must be within 96 encoding steps of RN(1/x).
    // b is divisible by 4096. Exponent bits drop out of both low products.
    W refine_integer(W x, W estimate) const {
        const W b=mantissa(x);
        const W q=estimate+(x & c(0x7f800000))-c(252u<<23);
        const W residual=c(0)-estimate*b;
        const W adjustment=floor_shift(floor_shift(residual,12)*(q>>c(12)),23);
        const W y=estimate+adjustment;
        return y+(((b>>c(1))+y*b)>>c(31));
    }
    W short_div(W x, ShortDivisor d) const {
        const uint32_t ay=d.bits & 0x7fffffffu;
        const W ax=x & c(0x7fffffff), a=mantissa(x);
        const W sign=(x^c(d.bits)) & c(0x80000000);
        const W less=(a-c((ay & 0x7fffffu)|0x800000u)) >> c(31);
        // q = round(a * 2^(k+less) / odd). Since odd is odd, no tie
        // is possible. The shifted numerator is at most odd*2^24-2^k
        // and the bias is below 2^k, so n < odd*2^24 < 2^32.
        const W n=(a<<(c(d.shift)+less))+c(d.odd>>1);
        // ceil(2^(32+k)/odd) rounds upward by less than one. Since
        // odd^2 <= 2^(8+k) for k<=6 and 181^2 < 2^15 for k=7,
        // n/2^(32+k) < 1/odd. The floor is therefore exact.
        const uint32_t mul=uint32_t(((uint64_t(1)<<(32+d.shift))+d.odd-1)/d.odd);
        const W q=high_product(n,c(mul))>>c(d.shift);
        // Packed subtraction also accounts for the borrow when a<b.
        // At biased exponent zero, a>=b has b>2^23 and a<b gives
        // a*2^24/b <= 2^24-2^24/b. Neither can round up to min-normal.
        const W threshold=c(ay-(126u<<23)), inf=c(0x7f800000);
        W result=((ax-threshold)&c(0xff800000))+q;
        result=choose(ax<threshold,c(0),result);
        return sign|choose(ax<inf,result,choose(inf<ax,c(0x7fc00000),inf));
    }
    W div(W x, W y, bool positive_normal=false, bool both_bounded=false) const {
        const W zero=c(0), one=c(1), inf=c(0x7f800000), nan=c(0x7fc00000);
        const W sign=(positive_normal ? y : x^y) & c(0x80000000);
        const W ax=positive_normal ? x : x & c(0x7fffffff), ay=y & c(0x7fffffff);
        const W a=mantissa(ax), b=mantissa(ay);
        const W difference=a-b;
        const W less=difference>>c(31);
        const W n=a<<less;
        W q;
        if (compact || vertex) {
            const W s=estimate(b|c(0x3f000000),false);
            const W m=a+c(126u<<23);
            const W correction=less<<c(23);
            const W initial=times(m,s)+correction-c((126u<<23)+40);
            q=quotient_estimate(initial,(n<<c(23))-product24(initial,b),s-c(125u<<23));
        } else {
            // Complete the square in a quadratic estimate of 2^31 / d.
            // One integer Newton step, then a 2-unit bias. The exhaustive
            // denominator proof covers truncation and both signs of error.
            const W recip=seed(b);
            const W initial=product24(n>>c(9),recip)>>c(16);
            const W err=(n<<c(14))-product24(initial,b);
            // Floor the signed residual directly. The discarded fraction is
            // strictly below one in magnitude even for a negative residual.
            // The signed product stays within +/- 2,028 million.
            const W delta=floor_shift(signed24(floor_shift(err,11),recip),19);
            q=(initial<<c(9))+delta;
        }
        const W residual=(n<<c(23))-product24(q,b);
        // Before flooring, the correction error is strictly below 1/2.
        // Its floor can only be nearest or one below. A tie is impossible
        // since b has fewer than 24 factors of two. Increment for
        // residual > floor(b/2) using the sign of the small difference.
        q=q+(((b>>one)-residual)>>c(31));
        W result;
        const W unit=c(0x800000);
        if (compact && !vertex) {
            // Subtracting packed magnitudes borrows exactly when a < b.
            // Subtract the implicit leading unit from the biased exponent.
            const W code=ax-ay+c(0x3f000000);
            result=(code & c(0xff800000))+q;
            // For overflow, code is in [254,379] exponent units.
            // The normalized q is at least unit, so the shared cap below
            // also saturates this entire range without a per-lane select.
            // Both operands in [2^-32,2^64] give a positive quotient in
            // [2^-96,2^96]. All exceptional and boundary cases are excluded.
            if (positive_normal && both_bounded) return result;
            // Merge the whole underflow interval into a single selection.
            // With normal inputs the rebased exponent is between -128
            // and 379 units. Only exponent -1 with a non-borrowed maximum
            // fraction can round to minimum normal. A borrow cannot turn
            // code=0 into a false hit since equal fractions never borrow.
            const W edge=choose(code-less==c(0xffffffff),unit,zero);
            result=choose(code<c(0xbf000000),result,edge);
        } else {
            // Subtracting packed magnitudes borrows exactly when a < b.
            // Thus code / 2^23 (floor) already has the normalized exponent.
            // Before unsigned wrap it lies in [-127,380] for normal inputs.
            const W code=ax-ay+c(0x3f800000);
            result=(code & c(0xff800000))+(q-unit);
            // For overflow, code is in [255,380] exponent units.
            // The normalized q is at least unit, so the shared cap below
            // also saturates this entire range without a per-lane select.
            // Both operands in [2^-32,2^64] give a positive quotient in
            // [2^-96,2^96]. All exceptional and boundary cases are excluded.
            if (positive_normal && both_bounded) return result;
            result=choose(code<c(0xc0000000),result,zero);
            // At exponent 0 only a=0xffffff and b=0x800000 can
            // round up to min-normal. A borrowed exponent has a smaller
            // exact quotient even when code ends in 0x7fffff.
            const W edge=choose(difference==c(0x7fffff),unit,zero);
            result=choose(code<unit,edge,result);
        }
        // Signed FTZ, infinities and invalid operations.
        if (positive_normal) {
            // With a positive normal numerator, exceptional denominators
            // determine the complete result. Share the clamp and signed
            // replacement across all lanes that use the same denominator.
            const W cap=choose((ay-unit)<(inf-unit),inf,zero);
            const W fix=choose(ay<unit,inf,choose(inf<ay,nan,zero)) | sign;
            return upper_clamp(result,cap) | fix;
        }
        // Hoist all three exceptional numerator results to the divisor.
        // Finite normals use the same shared correction as bounded x.
        const W z=choose((ay-unit)<(inf-unit+one),zero,nan);
        const W hi=choose(ay<inf,inf,nan);
        const W cap=choose((ay-unit)<(inf-unit),inf,zero);
        const W fix=choose(ay<unit,inf,choose(inf<ay,nan,zero));
        result=upper_clamp(result,cap)|fix;
        result=choose(ax<unit,z,choose(ax<inf,result,choose(ax==inf,hi,nan)));
        return result | sign;
    }

    W root(W x, bool reciprocal=false, int scale=0,
           RootDomain domain=RootDomain::general) const {
        const W zero=c(0), one=c(1), inf=c(0x7f800000), nan=c(0x7fc00000);
        const bool finite=domain!=RootDomain::general;
        const W e=finite ? x>>c(23) : exponent(x);
        const W biased=vertex ? e+c(125) : e+one;
        // All but the low bits of x vanish when aligning the residual.
        // Keep the vertex layout. Other stages already need x rebased
        // by 127 exponent units. The low 24 bits include the inverted
        // parity, so share them with the seed and the shift count.
        const W offset=c(127u<<23);
        const W rebased=x+offset;
        const W mant=vertex ? ((x&c(0xffffff))^c(0x800000))
                            : rebased&c(0xffffff);
        const W odd=vertex ? biased&one : mant>>c(23);
        const W low=x << (c(23)+odd);
        const W t=mant+offset;
        const W s=estimate(t,true);
        // In fragment shaders both seeds are biased down to fit the low
        // 24-bit products. Verify the raw estimate window separately.
        const W r=(!compact || vertex) ? upper_clamp(s-c(125u<<23),c(0xffffff)) : s-c((125u<<23)+32);
        const W h=(!compact || vertex) ? upper_clamp(times(t,s)-c(126u<<23),c(0xffffff)) : times(t,s)-c((126u<<23)+32);
        const W delta=low-product24(h,h);
        W q=h+floor_shift(signed24(floor_shift(delta,15),r>>c(10)),23);
        const W gap=low-product24(q,q);
        q=q+((q-gap)>>c(31));
        // Shift before masking. The 22 low mantissa bits cannot carry
        // past the 23-bit field after adding a half exponent.
        const W field=(rebased>>one)&c(0x7f800000);
        const W power=vertex ? (biased>>one)<<c(23)
                             : field-c(1u<<23);
        W result=power+q;
        if (reciprocal) {
            // Compute the reciprocal of the rounded result, not a
            // single rounded reciprocal square root.
            W g=quotient_estimate(r,zero-product24(r,q),r);
            const W residual=zero-product24(g,q);
            g=g+(((q>>one)-residual)>>c(31));
            // For a positive power of two numerator, adjust the exponent
            // after rounding. The compiler proves |scale| <= 62. The
            // quotient remains normal for every positive normal input.
            const uint32_t bias=uint32_t(252+scale);
            const W packed=vertex ? (c((bias-1u)<<23)-power)+g
                                  : (c(bias<<23)-field)+g;
            if (finite)
                return domain==RootDomain::positive ? packed : choose(x==zero,inf,packed);
            const W normal=choose(x==inf,zero,choose(inf<x,nan,packed));
            return choose(e==zero,inf|(x & c(0x80000000)),normal);
        }
        if (finite)
            return domain==RootDomain::positive ? result : choose(x==zero,zero,result);
        result=choose(x==inf, inf, choose(inf<x, nan, result));
        return choose(e==zero, x & c(0x80000000), result);
    }
    W rsqrt(W x) const { return root(x,true); }
};
} // namespace binary32
