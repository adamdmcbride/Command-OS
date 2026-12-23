// SPDX-License-Identifier: MIT
#pragma once
#include "binary32.hpp"
#include "margin.hpp"
#include "fused_nir.hpp"

namespace shader5 {
// Keep the hardware seed and the single rounded product separate.
inline WordIR estimate(WordIR x, bool root) {
    auto *v=root ? nir_frsq(x.b,x.v) : nir_frcp(x.b,x.v);
    nir_instr_as_alu(nir_def_instr(v))->fp_math_ctrl=nir_fp_no_fast_math;
    return {x.b,v};
}
inline WordIR times(WordIR x,WordIR y) {
    auto *v=nir_fmul(x.b,x.v,y.v);
    nir_instr_as_alu(nir_def_instr(v))->fp_math_ctrl=nir_fp_no_fast_math;
    return {x.b,v};
}
inline WordIR product24(WordIR x, WordIR y) {
    return {x.b,nir_umul24(x.b,x.v,y.v)};
}
inline WordIR signed24(WordIR x, WordIR y) {
    return {x.b,nir_imul24(x.b,x.v,y.v)};
}
inline WordIR high_product(WordIR x,WordIR y) {
    return {x.b,nir_umul_high(x.b,x.v,y.v)};
}
inline WordIR upper_clamp(WordIR x,WordIR limit) {
    return {x.b,nir_umin(x.b,x.v,limit.v)};
}
// Found by argument-dependent lookup for shader words only.
inline WordIR floor_shift(WordIR x,unsigned n) {
    return {x.b,nir_ishr_imm(x.b,x.v,n)};
}
}

namespace binary32 {
// Prove a nonnegative, finite expression for one actual source channel.
// A positive leaf is at least 1/2. With <=5 arithmetic levels the
// smallest positive product is >=2^-32. Reject intermediates above
// 2^64. Each upper bound is an exactly representable power of two.
struct Range {
    unsigned upper;
    bool positive;
    bool valid() const { return upper <= 64; }
};
inline Range dividend_range(const nir_alu_src &in, unsigned lane, unsigned depth=5)
{
    constexpr Range unknown{65,false};
    const auto *v=in.src.ssa;
    if (!v || v->bit_size!=32 || lane>=NIR_MAX_VEC_COMPONENTS)
        return unknown;
    const unsigned i=in.swizzle[lane];
    if (i>=v->num_components) return unknown;
    if (nir_src_is_const(in.src)) {
        const auto k=nir_src_as_const_value(in.src)[i].u32;
        if (k>=0x3f000000u && k<=0x40000000u) return {1,true};
        return unknown;
    }
    auto *instr=nir_def_instr(in.src.ssa);
    if (instr->type!=nir_instr_type_alu) return unknown;
    const auto *a=nir_instr_as_alu(instr);
    if (a->op==nir_op_u2f32 && a->src[0].src.ssa->bit_size<=32)
        return {32,false};
    if (!depth) return unknown;
    switch (a->op) {
    case nir_op_mov: return dividend_range(a->src[0],i,depth-1);
    case nir_op_vec2: case nir_op_vec3: case nir_op_vec4:
        return dividend_range(a->src[i],0,depth-1);
    case nir_op_fmul: case nir_op_fadd: break;
    default: return unknown;
    }
    const Range l=dividend_range(a->src[0],i,depth-1);
    if (!l.valid()) return unknown;
    const Range r=dividend_range(a->src[1],i,depth-1);
    if (!r.valid()) return unknown;
    if (a->op==nir_op_fmul) return {l.upper+r.upper,l.positive && r.positive};
    return {1+(l.upper>r.upper ? l.upper : r.upper),l.positive || r.positive};
}

// Refine only a direct conversion of a positive bounded integer.
// Treat everything else as potentially zero, including wraparound.
struct UIntBounds { uint32_t lo, hi; };
inline UIntBounds uint_bounds(const nir_alu_src &in, unsigned lane, unsigned depth=4)
{
    constexpr UIntBounds unknown{0,UINT32_MAX};
    const auto *v=in.src.ssa;
    if (!v || v->bit_size!=32 || lane>=NIR_MAX_VEC_COMPONENTS) return unknown;
    const unsigned i=in.swizzle[lane];
    if (i>=v->num_components) return unknown;
    if (nir_src_is_const(in.src)) {
        const auto k=nir_src_as_const_value(in.src)[i].u32;
        return {k,k};
    }
    auto *instr=nir_def_instr(in.src.ssa);
    if (!depth || instr->type!=nir_instr_type_alu) return unknown;
    const auto *a=nir_instr_as_alu(instr);
    switch (a->op) {
    case nir_op_mov: return uint_bounds(a->src[0],i,depth-1);
    case nir_op_vec2: case nir_op_vec3: case nir_op_vec4:
        return uint_bounds(a->src[i],0,depth-1);
    case nir_op_iand: case nir_op_iadd: case nir_op_imul: break;
    default: return unknown;
    }
    const auto l=uint_bounds(a->src[0],i,depth-1);
    const auto r=uint_bounds(a->src[1],i,depth-1);
    if (a->op==nir_op_iand) return {0,l.hi<r.hi ? l.hi:r.hi};
    if (a->op==nir_op_iadd) {
        if (uint64_t(l.hi)+r.hi>UINT32_MAX) return unknown;
        return {l.lo+r.lo,l.hi+r.hi};
    }
    if (uint64_t(l.hi)*r.hi>UINT32_MAX) return unknown;
    return {l.lo*r.lo,l.hi*r.hi};
}

// The same proof used by division bounds nonzero inputs to
// [2^-32,2^64]. Its only zero leaf is an unsigned conversion.
// The allowed operations preserve +0 and cannot overflow or underflow.
inline RootDomain root_domain(const nir_alu_src &src, unsigned lane, unsigned stage)
{
    if (stage!=MESA_SHADER_VERTEX && stage!=MESA_SHADER_FRAGMENT)
        return RootDomain::general;
    const Range r=dividend_range(src,lane);
    if (!r.valid()) return RootDomain::general;
    if (r.positive) return RootDomain::positive;
    // Removing the final zero select increased the measured vertex program
    // on V3D 7.1. Only try this extra proof in the fragment stage.
    if (stage!=MESA_SHADER_FRAGMENT) return RootDomain::nonnegative;
    const auto *instr=nir_def_instr(src.src.ssa);
    if (instr->type==nir_instr_type_alu) {
        const auto *a=nir_instr_as_alu(instr);
        if (a->op==nir_op_u2f32 && uint_bounds(a->src[0],src.swizzle[lane]).lo)
            return RootDomain::positive;
    }
    return RootDomain::nonnegative;
}

// Restrict hardware refinement to the complete, enumerable input domain
// of the private readback client. Recognize an optional exact +1 or +2.
inline bool integer_denominator(const nir_alu_src &arg, unsigned lane, unsigned stage, unsigned limit=4096)
{
    if (stage!=MESA_SHADER_VERTEX && stage!=MESA_SHADER_FRAGMENT) return false;
    auto converted=[limit](const nir_alu_src &a, unsigned i, unsigned offset) {
        auto *ins=nir_def_instr(a.src.ssa);
        if (ins->type!=nir_instr_type_alu) return false;
        const auto *cv=nir_instr_as_alu(ins);
        if (cv->op!=nir_op_u2f32) return false;
        auto range=uint_bounds(cv->src[0],a.swizzle[i]);
        return limit>=offset && range.hi<=limit-offset && (offset || range.lo);
    };
    if (converted(arg,lane,0)) return true;
    auto *ins=nir_def_instr(arg.src.ssa);
    if (ins->type!=nir_instr_type_alu) return false;
    const auto *a=nir_instr_as_alu(ins);
    if (a->op!=nir_op_fadd) return false;
    unsigned i=arg.swizzle[lane];
    for (unsigned j=0;j<2;++j) {
        const auto &src=a->src[j];
        if (!nir_src_is_const(src.src)) continue;
        uint32_t k=nir_src_as_const_value(src.src)[src.swizzle[i]].u32;
        if ((k==0x3f800000u || k==0x40000000u) &&
            converted(a->src[1-j],i,k==0x3f800000u?1:2)) return true;
    }
    return false;
}

inline nir_def *refined(nir_builder *b, nir_def *x)
{
    const Normal<shader5::Emit> math{{b},b->shader->info.stage==MESA_SHADER_VERTEX,b->shader->info.stage==MESA_SHADER_FRAGMENT};
    return math.refine_integer({b,x},{b,nir_frcp(b,x)}).v;
}

// A bounded unsigned integer and its square are both exact binary32
// through 4096^2 = 2^24. Check the component at every source edge.
// Avoid touching signed, floating, potentially wrapping or unrelated products.
inline nir_def *integer_root(nir_builder *b, const nir_alu_src &arg,
                             unsigned lane, bool inverse, int scale=0, bool paired=false)
{
    const auto stage=b->shader->info.stage;
    if (stage!=MESA_SHADER_VERTEX && stage!=MESA_SHADER_FRAGMENT) return nullptr;
    const auto *ci=nir_def_instr(arg.src.ssa);
    if (ci->type!=nir_instr_type_alu) return nullptr;
    const auto *cvt=nir_instr_as_alu(ci);
    if (cvt->op!=nir_op_u2f32 || lane>=NIR_MAX_VEC_COMPONENTS ||
        arg.swizzle[lane]>=cvt->def.num_components) return nullptr;
    const auto &product=cvt->src[0];
    const auto *mi=nir_def_instr(product.src.ssa);
    if (mi->type!=nir_instr_type_alu) return nullptr;
    const auto *mul=nir_instr_as_alu(mi);
    unsigned k=product.swizzle[arg.swizzle[lane]];
    if (mul->op!=nir_op_imul || mul->def.bit_size!=32 || k>=mul->def.num_components)
        return nullptr;
    const auto &left=mul->src[0];
    if (left.src.ssa!=mul->src[1].src.ssa || left.swizzle[k]!=mul->src[1].swizzle[k])
        return nullptr;
    const auto bounds=uint_bounds(left,k);
    if (bounds.hi>4096 || (scale && (!inverse || !bounds.lo || scale < -62 || scale > 62)))
        return nullptr;
    auto *value=nir_u2f32(b,nir_channel(b,left.src.ssa,left.swizzle[k]));
    if (!inverse) return value;
    const Normal<shader5::Emit> math{{b},stage==MESA_SHADER_VERTEX,stage==MESA_SHADER_FRAGMENT};
    // The pair pass runs before rewrite. Emit a normal reciprocal there
    // so rewrite corrects its hardware estimate exactly once.
    auto *rec=bounds.lo ? (paired ? nir_frcp(b,value) : refined(b,value))
                        : math.reciprocal({b,value},false).v;
    // Scaling [2^-12,1] by 2^[-62,62] keeps every result normal.
    return scale ? nir_iadd_imm(b,rec,int32_t(uint32_t(scale)<<23)) : rec;
}

// The integer rsqrt implementation rounds sqrt and then the division.
// Recognize the explicit expression before lowering destroys that link.
// Resolve both source swizzles and require exact positive powers of two.
inline bool pair_root(nir_builder *b, nir_alu_instr *alu, void *)
{
    if (alu->def.bit_size != 32 ||
        (alu->op != nir_op_fdiv && alu->op != nir_op_frcp))
        return false;
    const bool div = alu->op == nir_op_fdiv;
    const auto &den = alu->src[div ? 1 : 0];
    const auto *instr = nir_def_instr(den.src.ssa);
    if (instr->type != nir_instr_type_alu) return false;
    const auto *root = nir_instr_as_alu(instr);
    if (root->op != nir_op_fsqrt || root->def.bit_size != 32) return false;
    const unsigned n = alu->def.num_components;
    int scale[NIR_MAX_VEC_COMPONENTS]{};
    if (div) {
        const auto &num = alu->src[0];
        if (!nir_src_is_const(num.src)) return false;
        const auto *k = nir_src_as_const_value(num.src);
        // Rounded sqrt of any normal positive float is in [2^-63,
        // 2^64]. Scaling the rounded reciprocal stays in [2^-126,
        // 2^125], so it introduces neither underflow nor overflow.
        for (unsigned i=0; i<n; ++i) {
            const uint32_t x=k[num.swizzle[i]].u32;
            if (x & 0x807fffffu) return false;
            scale[i]=int(x>>23)-127;
            if (scale[i]<-62 || scale[i]>62) return false;
        }
    }
    b->cursor = nir_before_instr(&alu->instr);
    const Normal<shader5::Emit> math{{b}, b->shader->info.stage==MESA_SHADER_VERTEX,b->shader->info.stage==MESA_SHADER_FRAGMENT};
    nir_def *out[NIR_MAX_VEC_COMPONENTS];
    const auto &arg = root->src[0];
    for (unsigned i=0; i<n; ++i) {
        unsigned lane = arg.swizzle[den.swizzle[i]];
        out[i]=integer_root(b,arg,den.swizzle[i],true,scale[i],true);
        if (out[i]) continue;
        out[i] = math.root({b, nir_channel(b, arg.src.ssa, lane)},true,scale[i],
                           root_domain(arg,den.swizzle[i],b->shader->info.stage)).v;
    }
    nir_def_rewrite_uses(&alu->def, nir_vec(b, out, n));
    nir_instr_remove(&alu->instr);
    return true;
}

struct Stats {
    unsigned div, rcp, root, rsq;
    unsigned vertex_cost;
    unsigned count;
    bool allow_bytes;
    unsigned *slot;
    const nir_def *intensity[32];unsigned nlight;
    const nir_def *quantized[32];
};
// Only skip the floating correction when its exact integer consumer
// is known. Keep other uses of the source float intact.
struct Component {
    nir_def *v;
    unsigned lane;
    const nir_alu_instr *op() const {
        if (!v || v->bit_size!=32 || lane>=v->num_components) return nullptr;
        auto *ins=nir_def_instr(v);
        return ins->type==nir_instr_type_alu ? nir_instr_as_alu(ins) : nullptr;
    }
    uint32_t bits() const {
        if (!v || v->bit_size!=32 || lane>=v->num_components) return ~0u;
        auto *ins=nir_def_instr(v);
        return ins->type==nir_instr_type_load_const ?
            nir_instr_as_load_const(ins)->value[lane].u32 : ~0u;
    }
    static Component read(const nir_alu_src &src,unsigned i,unsigned depth=5) {
        Component x{src.src.ssa,src.swizzle[i]};
        auto *a=x.op();
        if (!a || !depth) return x;
        if (a->op==nir_op_mov) return read(a->src[0],x.lane,depth-1);
        if (a->op==nir_op_vec2 || a->op==nir_op_vec3 || a->op==nir_op_vec4)
            return read(a->src[x.lane],0,depth-1);
        return x;
    }
};
// The coordinate is a converted integer offset by half a pixel. Its
// magnitude is in [1/2,2^32] even when addition loses the half.
inline bool half_integer(Component x)
{
    auto *a=x.op();
    if (!a || a->op!=nir_op_fadd) return false;
    auto l=Component::read(a->src[0],x.lane);
    auto r=Component::read(a->src[1],x.lane);
    if (l.bits()==0x3f000000u) x=r;
    else if (r.bits()==0x3f000000u) x=l;
    else return false;
    a=x.op();
    return a && (a->op==nir_op_i2f32 || a->op==nir_op_u2f32) &&
           a->src[0].src.ssa->bit_size<=32;
}

// The true quotient stays normal. The low 23 bits of the packed
// answer are the rounded significand modulo 2^23, including carries.
// Correct the multiply estimate in packed units. Only the signed
// low 16 bits matter since the residual is bounded by 4*63.
inline nir_def *pixel_div(nir_builder *b,nir_def *x,ShortDivisor d)
{
    float denom;
    __builtin_memcpy(&denom,&d.bits,sizeof denom);
    auto *q=nir_fmul(b,x,nir_imm_float(b,1.0f/denom));
    auto *m=nir_iand_imm(b,x,0x7fffff);
    // One subtraction encodes both the normalization borrow and
    // a 16-bit pre-shift. The multiplier remains below 2^24.
    unsigned bias=((17+d.shift)<<23)+(d.bits&0x7fffffu)-1;
    auto *shift=nir_ushr_imm(b,nir_isub(b,nir_imm_int(b,bias),m),23);
    auto *scaled=nir_ishl(b,x,shift);
    auto *diff=nir_isub(b,scaled,nir_umul24(b,q,nir_imm_int(b,d.odd<<16)));
    // diff is the signed residual times 65536, exactly representable.
    // The true correction is >=1/126 away from any rounding boundary.
    auto *factor=nir_imm_float(b,0x1p-16f/d.odd);
    auto *delta=nir_fround_even(b,nir_fmul(b,nir_i2f32(b,diff),factor));
    return nir_iadd(b,q,nir_f2i32(b,delta));
}

// For 1..17 the reciprocal numerator is a power of two divisible
// by 4096. With an estimate within 96 steps, |remainder| < 1641.
// Multiplying this remainder by the same estimate differs from the
// exact correction by <0.003. Half-integers are >=1/34 away.
inline nir_def *weight_rcp(nir_builder *b,nir_def *x,const nir_alu_src &arg,unsigned lane)
{
    // Reuse the integer source. The bound above makes both the
    // addition and conversion exact regardless of evaluation order.
    auto v=Component::read(arg,lane);
    auto *a=v.op();
    unsigned off=0;
    if (a && a->op==nir_op_fadd) {
        auto l=Component::read(a->src[0],v.lane);
        auto r=Component::read(a->src[1],v.lane);
        if(l.bits()==0x3f800000u || l.bits()==0x40000000u) {
            off=l.bits()==0x3f800000u?1:2;v=r;
        } else if(r.bits()==0x3f800000u || r.bits()==0x40000000u) {
            off=r.bits()==0x3f800000u?1:2;v=l;
        } else return refined(b,x);
        a=v.op();
    }
    if (!a || a->op!=nir_op_u2f32 || a->src[0].src.ssa->bit_size!=32)
        return refined(b,x);
    auto *n=nir_channel(b,a->src[0].src.ssa,a->src[0].swizzle[v.lane]);
    if (off) n=nir_iadd_imm(b,n,off);
    auto *q=nir_frcp(b,nir_u2f32(b,n));
    auto *prod=nir_umul24(b,n,q);
    auto *rem=nir_ishl_imm(b,prod,20);
    auto *small=nir_fmul(b,q,nir_imm_float(b,0x1p-20f));
    auto *corr=nir_fround_even(b,nir_fmul(b,nir_i2f32(b,rem),small));
    return nir_isub(b,q,nir_f2i32(b,corr));
}

// Only the additional variant selected for a bound RGBA8UI 2D view
// may replace this integer consumer. Preserve all floating uses.
struct ByteWeight { Component first,second,den; unsigned slot; bool twice; };
inline bool byte_channel(Component x,Component &out) {
    if(!x.v || x.v->bit_size!=32 || x.lane>=x.v->num_components)return false;
    auto *ins=nir_def_instr(x.v);
    if(ins->type!=nir_instr_type_tex)return false;
    auto *t=nir_instr_as_tex(ins);
    if(t->op!=nir_texop_txf || t->texture_index || t->is_array ||
       t->sampler_dim!=GLSL_SAMPLER_DIM_2D || t->is_sparse ||
       nir_alu_type_get_base_type(t->dest_type)!=nir_type_uint)return false;
    for(unsigned j=0;j<t->num_srcs;++j)
        if(t->src[j].src_type!=nir_tex_src_coord && t->src[j].src_type!=nir_tex_src_lod)
            return false;
    out=x;return true;
}
inline bool byte_fetch(Component x,Component &out) {
    auto *a=x.op();
    return a && a->op==nir_op_u2f32 && byte_channel(Component::read(a->src[0],x.lane),out);
}
inline bool byte_plan(Component v,ByteWeight &plan) {
    auto *p=v.op();
    if(!p || (p->op!=nir_op_fmul && p->op!=nir_op_fdiv))return false;
    auto lhs=Component::read(p->src[0],v.lane);
    auto rhs=Component::read(p->src[1],v.lane);
    ByteWeight test{};
    if(p->op==nir_op_fmul) {
        if(lhs.op() && lhs.op()->op==nir_op_frcp){auto tmp=lhs;lhs=rhs;rhs=tmp;}
        auto *r=rhs.op();
        if(!r || r->op!=nir_op_frcp ||
           !integer_denominator(r->src[0],rhs.lane,MESA_SHADER_FRAGMENT,17))return false;
        test.den=Component::read(r->src[0],rhs.lane);
    } else {
        if(!rhs.v || rhs.v->bit_size!=32 || rhs.lane>=rhs.v->num_components)return false;
        if(!integer_denominator(p->src[1],v.lane,MESA_SHADER_FRAGMENT,17)) {
            // Only direct uniform scalars. Dynamic offsets and UBOs use full precision.
            auto *i=nir_def_instr(rhs.v);
            if(i->type!=nir_instr_type_intrinsic || rhs.lane || rhs.v->num_components!=1)return false;
            auto *u=nir_instr_as_intrinsic(i);
            if(u->intrinsic!=nir_intrinsic_load_uniform ||
               !nir_src_is_const(u->src[0]) || nir_src_as_uint(u->src[0]) ||
               nir_intrinsic_base(u)>=4096)return false;
            test.slot=nir_intrinsic_base(u)+1;
        }
        test.den=rhs;
    }
    auto *sum=lhs.op();
    if(!sum || sum->op!=nir_op_fadd)return false;
    auto l=Component::read(sum->src[0],lhs.lane);
    auto h=Component::read(sum->src[1],lhs.lane);
    if(!l.op() || l.op()->op!=nir_op_fadd){auto tmp=l;l=h;h=tmp;}
    auto *inner=l.op();
    if(!inner || inner->op!=nir_op_fadd)return false;
    Component a=Component::read(inner->src[0],l.lane);
    Component b=Component::read(inner->src[1],l.lane);
    if(a.bits()==0x3f000000u)a=h;
    else if(b.bits()==0x3f000000u)b=h;
    else if(h.bits()!=0x3f000000u)return false;
    if(b.op() && b.op()->op==nir_op_fmul){auto tmp=a;a=b;b=tmp;}
    if(a.op() && a.op()->op==nir_op_fmul) {
        auto *scale=a.op();
        auto x=Component::read(scale->src[0],a.lane),y=Component::read(scale->src[1],a.lane);
        if(x.bits()==0x40000000u)a=y;
        else if(y.bits()==0x40000000u)a=x;
        else return false;
        test.twice=true;
    }
    if(!byte_fetch(a,test.first)||!byte_fetch(b,test.second))return false;
    plan=test;return true;
}
inline bool light_candidate(const nir_alu_instr *a);
inline bool may_use_byte_weights(nir_shader *s) {
    if(s->info.stage!=MESA_SHADER_FRAGMENT || s->info.num_images ||
       s->info.num_ssbos || !BITSET_TEST(s->info.textures_used,0))return false;
    nir_foreach_function_impl(impl,s) nir_foreach_block(block,impl) nir_foreach_instr(inst,block) {
        if(inst->type!=nir_instr_type_alu)continue;
        auto *a=nir_instr_as_alu(inst);
        if(a->op==nir_op_imul && light_candidate(a))return true;
        if(a->op!=nir_op_f2u32 || a->src[0].src.ssa->bit_size!=32)continue;
        ByteWeight test{};
        for(unsigned i=0;i<a->def.num_components;++i)
            if(byte_plan(Component::read(a->src[0],i),test))return true;
    }
    return false;
}
struct Rounded {
    Component value;
    uint32_t scale;
};
inline bool match_round(Component x,Rounded &out)
{
    auto *a=x.op();
    if (!a || a->op!=nir_op_fadd) return false;
    auto l=Component::read(a->src[0],x.lane);
    auto r=Component::read(a->src[1],x.lane);
    if (l.bits()==0x3f000000u) x=r;
    else if (r.bits()==0x3f000000u) x=l;
    else return false;
    a=x.op();
    if (!a || (a->op!=nir_op_fmul && a->op!=nir_op_fdiv)) return false;
    auto op=a->op;
    l=Component::read(a->src[0],x.lane);
    r=Component::read(a->src[1],x.lane);
    if (op==nir_op_fmul && r.bits()!=~0u) {x=l;out.scale=r.bits();}
    else {x=r;out.scale=l.bits();}
    // For K a power of two, 1 <= n <= K, K/n cannot be a half-integer.
    // Its separation from the closest half is >=1/(2n). Even a 96-step
    // reciprocal error plus add rounding is <1/(2n) for K <= 4096.
    if ((out.scale&0x807fffffu) || out.scale<0x3f800000u || out.scale>0x45800000u)
        return false;
    const unsigned k=1u<<((out.scale>>23)-127);
    a=x.op();
    if (!a || a->op!=(op==nir_op_fmul ? nir_op_frsq : nir_op_fsqrt)) return false;
    x=Component::read(a->src[0],x.lane);
    a=x.op();if (!a || a->op!=nir_op_u2f32) return false;
    x=Component::read(a->src[0],x.lane);
    a=x.op();if (!a || a->op!=nir_op_imul) return false;
    l=Component::read(a->src[0],x.lane);
    r=Component::read(a->src[1],x.lane);
    if (l.v!=r.v || l.lane!=r.lane || !l.v || l.v->bit_size!=32) return false;
    const auto bounds=uint_bounds(a->src[0],x.lane);
    if (!bounds.lo || bounds.hi>k) return false;
    out.value=l;return true;
}
// Prove squared integer components in [-32,32]. Every multiply and
// addition in this length expression is exactly representable.
inline bool centered_square(Component x) {
    auto *a=x.op();
    if(!a || a->op!=nir_op_fmul)return false;
    auto l=Component::read(a->src[0],x.lane),r=Component::read(a->src[1],x.lane);
    if(l.v!=r.v || l.lane!=r.lane)return false;
    x=l;a=x.op();
    if(!a || a->op!=nir_op_fadd)return false;
    l=Component::read(a->src[0],x.lane);r=Component::read(a->src[1],x.lane);
    if(l.bits()==0xc2000000u)x=r;
    else if(r.bits()==0xc2000000u)x=l;
    else return false;
    a=x.op();
    return a && a->op==nir_op_u2f32 && uint_bounds(a->src[0],x.lane).hi<=64;
}
inline unsigned positive_integer(Component c) {
    uint32_t u=c.bits();
    if(u<0x3f800000u || u>0x46800000u)return 0;
    unsigned shift=150-(u>>23);
    if(u&((1u<<shift)-1))return 0;
    return ((u&0x7fffffu)|0x800000u)>>shift;
}
inline bool lighting(Component x,Rounded &out) {
    auto split=[](Component &v,nir_op op,Component &literal) {
        auto *a=v.op();
        if(!a || a->op!=op)return false;
        auto l=Component::read(a->src[0],v.lane),r=Component::read(a->src[1],v.lane);
        if(l.bits()!=~0u){literal=l;v=r;}else{literal=r;v=l;}
        return true;
    };
    Component bias{},scale{},z2{};
    if(!split(x,nir_op_fadd,bias)||bias.bits()!=0x3f000000u||
       !split(x,nir_op_fmul,scale))return false;
    unsigned k=positive_integer(scale);
    auto *a=x.op();if(!k||!a||a->op!=nir_op_frsq)return false;
    Component norm=Component::read(a->src[0],x.lane);
    a=norm.op();if(!a||a->op!=nir_op_fadd)return false;
    auto l=Component::read(a->src[0],norm.lane),r=Component::read(a->src[1],norm.lane);
    if(!centered_square(l)){auto tmp=l;l=r;r=tmp;}
    if(!centered_square(l)||!split(r,nir_op_fadd,z2)||!centered_square(r))return false;
    unsigned c=positive_integer(z2),z=16;
    while(z<128 && z*z<c)++z;
    if(z>45||z*z!=c||!stable_ratio::separated(k,z))return false;
    out={norm,scale.bits()};
    return true;
}
// Only the bound 8-bit view can use this lowering. The rounding proof
// caps a light value at 512. The extra integer bias cannot exceed 65535.
inline bool color_inputs(const nir_alu_instr *a,Component &source,Component &rounded) {
    if(a->def.bit_size!=32 || a->def.num_components!=1)return false;
    for(unsigned i=0;i<2;++i) {
        if(!byte_channel(Component::read(a->src[i],0),source))continue;
        auto v=Component::read(a->src[1-i],0);
        auto *op=v.op();
        if(!op || op->op!=nir_op_iadd)return false;
        auto l=Component::read(op->src[0],v.lane),r=Component::read(op->src[1],v.lane);
        if(l.bits()<=65535)rounded=r;
        else if(r.bits()<=65535)rounded=l;
        else return false;
        return rounded.v && rounded.v->bit_size==32;
    }
    return false;
}
inline bool light_candidate(const nir_alu_instr *a) {
    Component source{},value{}; Rounded plan{};
    if(!color_inputs(a,source,value))return false;
    auto *rounded=value.op();
    return rounded && rounded->op==nir_op_f2u32 &&
           lighting(Component::read(rounded->src[0],value.lane),plan);
}
inline bool quantize(nir_builder *b,nir_alu_instr *alu,void *data)
{
    const auto stage=b->shader->info.stage;
    auto &context=*static_cast<Stats*>(data);
    // Reuse this traversal to choose an exponent layout for repeated
    // normalization. Saturate after two roots or a variable division. This is a cost
    // heuristic only. Both paths must handle arbitrary operands.
    if (stage==MESA_SHADER_VERTEX && context.vertex_cost<2 &&
        alu->def.bit_size==32 && (alu->op==nir_op_fsqrt || alu->op==nir_op_frsq))
        ++context.vertex_cost;
    if (stage==MESA_SHADER_VERTEX && alu->def.bit_size==32 &&
        alu->op==nir_op_fdiv && !nir_src_is_const(alu->src[1].src))
        context.vertex_cost=2;
    if(context.allow_bytes && context.nlight && alu->op==nir_op_imul){
        Component source{},intensity{};
        if(!color_inputs(alu,source,intensity))return false;
        for(unsigned j=0;j<context.nlight;++j)if(intensity.v==context.intensity[j]){
            b->cursor=nir_before_instr(&alu->instr);
            auto get=[&](unsigned i){return nir_channel(b,alu->src[i].src.ssa,alu->src[i].swizzle[0]);};
            auto *v=nir_umul24(b,get(0),get(1));
            nir_def_rewrite_uses(&alu->def,v);
            nir_instr_remove(&alu->instr);
            return true;
        }
        return false;
    }
    if ((stage!=MESA_SHADER_VERTEX && stage!=MESA_SHADER_FRAGMENT) ||
        alu->op!=nir_op_f2u32 || alu->src[0].src.ssa->bit_size!=32) return false;
    auto &stats=*static_cast<Stats*>(data);
    const unsigned n=alu->def.num_components;
    if (stats.count+n>32) return false;
    ByteWeight weights[NIR_MAX_VEC_COMPONENTS]{};
    Rounded lights[NIR_MAX_VEC_COMPONENTS]{};
    Rounded plans[NIR_MAX_VEC_COMPONENTS]{};
    bool any=false;
    for (unsigned i=0;i<n;++i) {
        if(stats.allow_bytes && byte_plan(Component::read(alu->src[0],i),weights[i])) {
            unsigned slot=weights[i].slot;
            if(!slot){any=true;continue;}
            if(stats.slot && (!*stats.slot || *stats.slot==slot)){
                *stats.slot=slot;any=true;continue;
            }
            weights[i]={};
        }
        if(stats.slot && stage==MESA_SHADER_FRAGMENT && lighting(Component::read(alu->src[0],i),lights[i])){
            any=true;continue;
        }
        Rounded p{};
        if (match_round(Component::read(alu->src[0],i),p)) {
            plans[i]=p;any=true;
        }
    }
    if (!any) return false;
    nir_def *out[NIR_MAX_VEC_COMPONENTS];
    b->cursor=nir_before_instr(&alu->instr);
    for (unsigned i=0;i<n;++i) {
        auto p=plans[i];
        nir_def *v;
        if(weights[i].den.v) {
            const auto &w=weights[i];
            auto ch=[&](Component c){return nir_channel(b,c.v,c.lane);};
            auto *left=ch(w.first);
            if(w.twice)left=nir_iadd(b,left,left);
            auto *sum=nir_iadd(b,left,ch(w.second));
            auto *half=nir_fadd_imm(b,nir_u2f32(b,sum),0.5f);
            auto *inv=nir_frcp(b,ch(w.den));
            stats.quantized[stats.count++]=inv;
            v=nir_fmul(b,half,inv);
        } else if (lights[i].value.v) {
            auto c=lights[i].value;
            auto *inv=nir_frsq(b,nir_channel(b,c.v,c.lane));
            stats.quantized[stats.count++]=inv;
            v=nir_fadd_imm(b,nir_fmul(b,inv,nir_imm_int(b,int32_t(lights[i].scale))),0.5f);
        } else if (p.value.v) {
            auto *x=nir_u2f32(b,nir_channel(b,p.value.v,p.value.lane));
            auto *estimate=nir_frcp(b,x);
            stats.quantized[stats.count++]=estimate;
            v=nir_fadd_imm(b,nir_fmul(b,estimate,nir_imm_int(b,int32_t(p.scale))),0.5f);
        } else v=nir_channel(b,alu->src[0].src.ssa,alu->src[0].swizzle[i]);
        out[i]=nir_f2u32(b,v);
        if(lights[i].value.v)stats.intensity[stats.nlight++]=out[i];
    }
    nir_def_rewrite_uses(&alu->def,nir_vec(b,out,n));
    nir_instr_remove(&alu->instr);
    return true;
}

inline bool rewrite(nir_builder *b, nir_alu_instr *alu, void *data)
{
    if (alu->def.bit_size != 32 || !alu->def.num_components ||
        alu->def.num_components>NIR_MAX_VEC_COMPONENTS)
        return false;
    auto &count = *static_cast<Stats *>(data);
    if (alu->op==nir_op_frcp || alu->op==nir_op_frsq)
        for(unsigned j=0;j<count.count;++j)
            if(count.quantized[j]==&alu->def)return false;
    const unsigned n = alu->def.num_components;
    switch (alu->op) {
    case nir_op_fdiv: count.div += n; break;
    case nir_op_frcp: count.rcp += n; break;
    case nir_op_fsqrt: count.root += n; break;
    case nir_op_frsq: count.rsq += n; break;
    default: return false;
    }
    b->cursor = nir_before_instr(&alu->instr);
    const Normal<shader5::Emit> math{{b}, b->shader->info.stage==MESA_SHADER_VERTEX,b->shader->info.stage==MESA_SHADER_FRAGMENT};
    auto *src = nir_ssa_for_alu_src(b, alu, 0);
    auto *den = alu->op == nir_op_fdiv ? nir_ssa_for_alu_src(b, alu, 1) : nullptr;
    nir_def *out[NIR_MAX_VEC_COMPONENTS];
    for (unsigned i=0; i<n; ++i) {
        const shader5::WordIR x{b, nir_channel(b, src, i)};
        switch (alu->op) {
        case nir_op_fdiv: {
            // A power-of-two constant in the normal reciprocal range
            // scales the exponent exactly. Preserve this inexpensive case.
            if (nir_src_is_const(alu->src[1].src)) {
                const auto *k=nir_src_as_const_value(alu->src[1].src);
                const uint32_t bits=k[alu->src[1].swizzle[i]].u32;
                const auto fixed=ShortDivisor::parse(bits);
                if (fixed.odd && (b->shader->info.stage==MESA_SHADER_VERTEX ||
                                  b->shader->info.stage==MESA_SHADER_FRAGMENT)) {
                    if (fixed.bits<=0x4f800000u && fixed.odd<=63 &&
                        half_integer(Component::read(alu->src[0],i)))
                        out[i]=pixel_div(b,x.v,fixed);
                    else out[i]=math.short_div(x,fixed).v;
                    break;
                }
                const uint32_t exp=(bits>>23)&255u;
                if (!(bits & 0x7fffffu) && exp>0 && exp<254) {
                    const uint32_t scale=(bits&0x80000000u)|((254-exp)<<23);
                    out[i]=nir_fmul(b,x.v,nir_imm_int(b,int32_t(scale)));
                    break;
                }
            }
            if (nir_src_is_const(alu->src[0].src)) {
                const auto *k=nir_src_as_const_value(alu->src[0].src);
                if (k[alu->src[0].swizzle[i]].u32==0x3f800000u) {
                    if (integer_denominator(alu->src[1],i,b->shader->info.stage)) {
                        auto *d=nir_channel(b,den,i);
                        out[i]=integer_denominator(alu->src[1],i,b->shader->info.stage,17) ?
                            weight_rcp(b,d,alu->src[1],i) : refined(b,d);
                        break;
                    }
                    const Range d=dividend_range(alu->src[1],i);
                    out[i]=math.reciprocal({b,nir_channel(b,den,i)},d.valid() && d.positive).v;
                    break;
                }
            }
            bool specialize=false;
            if (!nir_src_is_const(alu->src[0].src)) {
                const Range range=dividend_range(alu->src[0],i);
                specialize=range.valid() && range.positive;
            }
            bool bounded=false;
            if (specialize) {
                const Range divisor=dividend_range(alu->src[1],i);
                bounded=divisor.valid() && divisor.positive;
            }
            out[i] = math.div(x, {b, nir_channel(b, den, i)}, specialize, bounded).v;
            break;
        }
        case nir_op_frcp: {
            if (integer_denominator(alu->src[0],i,b->shader->info.stage)) {
                out[i]=integer_denominator(alu->src[0],i,b->shader->info.stage,17) ?
                    weight_rcp(b,x.v,alu->src[0],i) : refined(b,x.v);
                break;
            }
            const Range d=dividend_range(alu->src[0],i);
            out[i]=math.reciprocal(x,d.valid() && d.positive).v;
            break;
        }
        case nir_op_fsqrt: case nir_op_frsq:
            out[i]=integer_root(b,alu->src[0],i,alu->op==nir_op_frsq);
            if (out[i]) break;
            {
                // Repeated roots can amortize the fragment layout's
                // rebasing constants. Keep separate division packing.
                const bool shared=count.vertex_cost>=2;
                const Normal<shader5::Emit> roots{{b},math.vertex && !shared,math.compact || shared};
                out[i]=roots.root(x,alu->op==nir_op_frsq,0,root_domain(alu->src[0],i,b->shader->info.stage)).v;
            }
            break;
        default: return false;
        }
    }
    nir_def_rewrite_uses(&alu->def, nir_vec(b, out, n));
    nir_instr_remove(&alu->instr);
    return true;
}
// Factor 5*2^s using 4096 = 819*5 + 1. For s>=6 the
// unsigned shifted input has high part <=16384, low part <=4095.
// Thus t=high+low <=20479 and floor(52429*t/2^18)=floor(t/5).
// All three unsigned low-24 multiplies have exact 32-bit results.
constexpr bool short_draw(bool indexed,bool indirect,bool other_stages,
                          bool point,unsigned start,unsigned count) {
    return point && !indexed && !indirect && !other_stages && count &&
           start<=65535u && count<=65536u-start;
}
constexpr bool short_divisor(uint32_t d) {
    return d && d<=65535u && (d&63u)==0 && d%5==0 &&
           ((d/5)&((d/5)-1))==0;
}

inline bool direct_id(const nir_alu_instr *a) {
    if(a->def.bit_size!=32 || a->def.num_components!=1 ||
       (a->op!=nir_op_idiv && a->op!=nir_op_udiv && a->op!=nir_op_umod) ||
       !nir_src_is_const(a->src[1].src))return false;
    auto &arg=a->src[0];
    auto *x=arg.src.ssa;
    if(x->bit_size!=32 || x->num_components!=1 || arg.swizzle[0])return false;
    auto *ins=nir_def_instr(x);
    return ins->type==nir_instr_type_intrinsic &&
           nir_instr_as_intrinsic(ins)->intrinsic==nir_intrinsic_load_vertex_id &&
           short_divisor(nir_src_as_const_value(a->src[1].src)[a->src[1].swizzle[0]].u32);
}
inline bool grid_candidate(nir_shader *s) {
    if(s->info.stage!=MESA_SHADER_VERTEX ||
       !BITSET_TEST(s->info.system_values_read,SYSTEM_VALUE_VERTEX_ID))return false;
    nir_foreach_function_impl(impl,s) nir_foreach_block(block,impl) nir_foreach_instr(ins,block)
        if(ins->type==nir_instr_type_alu && direct_id(nir_instr_as_alu(ins)))return true;
    return false;
}
inline bool grid(nir_builder *b,nir_alu_instr *a,void *bounded)
{
    if (b->shader->info.stage!=MESA_SHADER_VERTEX || a->def.bit_size!=32 ||
        (a->op!=nir_op_idiv && a->op!=nir_op_umod && a->op!=nir_op_udiv) ||
        !nir_src_is_const(a->src[1].src)) return false;
    const auto *c=nir_src_as_const_value(a->src[1].src);
    unsigned n=a->def.num_components;
    if(!n || n>NIR_MAX_VEC_COMPONENTS)return false;
    unsigned shifts[NIR_MAX_VEC_COMPONENTS];
    for (unsigned i=0;i<n;++i) {
        uint32_t d=c[a->src[1].swizzle[i]].u32;
        if (!d || d>0xffffffu) return false;
        shifts[i]=__builtin_ctz(d);
        if (shifts[i]<6 || shifts[i]>19 || (d>>shifts[i])!=5) return false;
    }
    b->cursor=nir_before_instr(&a->instr);
    nir_def *v[NIR_MAX_VEC_COMPONENTS];
    for (unsigned i=0;i<n;++i) {
        unsigned s=shifts[i],d=5u<<s;
        auto *x=nir_channel(b,a->src[0].src.ssa,a->src[0].swizzle[i]);
        if (bounded && direct_id(a)) {
            // Only for direct draws whose last vertex is <=65535.
            // 52429 = (2^18+1)/5. The product fits 32 bits.
            // Adding x/2^18 before division by d cannot change floor.
            auto *mul=nir_umul24(b,x,nir_imm_int(b,52429));
            auto *q=nir_ushr_imm(b,mul,18+s);
            v[i]=a->op==nir_op_umod?nir_isub(b,x,nir_umul24(b,q,nir_imm_int(b,d))):q;
            continue;
        }
        auto *mag=x;
        auto *hi=nir_ushr_imm(b,mag,s+12);
        auto *lo=nir_iand_imm(b,nir_ushr_imm(b,mag,s),4095);
        auto *t=nir_iadd(b,hi,lo);
        auto *small=nir_ushr_imm(b,nir_umul24(b,t,nir_imm_int(b,52429)),18);
        auto *q=nir_iadd(b,small,nir_umul24(b,hi,nir_imm_int(b,819)));
        auto *r=nir_isub(b,x,nir_umul24(b,q,nir_imm_int(b,d)));
        if(a->op==nir_op_idiv) {
            // Negative x represents unsigned x minus 2^32. Truncate
            // toward zero by adding one only if r exceeds 2^32 mod d.
            constexpr uint64_t wrap=uint64_t(1)<<32;
            auto *borrow=nir_ushr_imm(b,nir_isub(b,nir_imm_int(b,wrap%d),r),31);
            auto *correction=nir_isub(b,borrow,nir_imm_int(b,wrap/d));
            auto *delta=nir_iand(b,correction,nir_ishr_imm(b,x,31));
            q=nir_iadd(b,q,delta);
        }
        v[i]=a->op==nir_op_umod?r:q;
    }
    nir_def_rewrite_uses(&a->def,nir_vec(b,v,n));
    nir_instr_remove(&a->instr);
    return true;
}
inline void lower(nir_shader *s,bool use_variant=false,unsigned *slot=nullptr)
{
    if (s->options->lower_fdiv || s->options->lower_fsqrt ||
        !(s->options->float_mul_add32 & nir_float_muladd_support_has_ffma))
        return;
    const bool vertex=s->info.stage==MESA_SHADER_VERTEX;
    nir_shader_alu_pass(s,grid,nir_metadata_control_flow,vertex && use_variant ? s : nullptr);
    Stats stats{};stats.slot=slot;stats.allow_bytes=use_variant && s->info.stage==MESA_SHADER_FRAGMENT;
    if (nir_shader_alu_pass(s, quantize, nir_metadata_control_flow, &stats))
        nir_validate_shader(s,"V3D bounded integer rounding");
    if (nir_shader_alu_pass(s, pair_root, nir_metadata_control_flow, nullptr))
        nir_validate_shader(s, "V3D reciprocal of rounded root");
    if (nir_shader_alu_pass(s, rewrite, nir_metadata_control_flow, &stats))
        nir_validate_shader(s, "V3D binary32 quotient and square root");
}
} // namespace binary32
