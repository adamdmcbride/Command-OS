// SPDX-License-Identifier: MIT
#include "binary32_nir.hpp"
#include "reference.hpp"
#include <cassert>
#include <cstdio>
#include <iterator>
namespace stable_ratio { bool separated(unsigned,unsigned) { std::abort(); } }

static void check(uint32_t d, const uint32_t *x, bool vector) {
    nir_shader_compiler_options opt{};
    opt.float_mul_add32=nir_float_muladd_support_has_ffma;
    auto b=nir_builder_init_simple_shader(MESA_SHADER_FRAGMENT,&opt,"dynamic");
    auto *s=b.shader;
    s->num_uniforms=4;
    auto *zero=nir_imm_int(&b,0);
    auto *v=nir_load_uniform(&b,4,32,zero,.base=0,.range=4);
    nir_def *out;
    unsigned order[3]={2,0,1};
    if (vector) {
        out=nir_fdiv(&b,v,v);
        auto *a=nir_instr_as_alu(nir_def_instr(out));
        a->def.num_components=3;
        for (unsigned i=0;i<3;i++) {
            a->src[0].swizzle[i]=order[i];
            a->src[1].swizzle[i]=3;
        }
        a->src[0].swizzle[3]=a->src[1].swizzle[3]=0;
    } else {
        auto *den=nir_channel(&b,v,3);
        nir_def *parts[3];
        for(unsigned i=0;i<3;i++) parts[i]=nir_channel(&b,v,order[i]);
        for(auto &p:parts) p=nir_fdiv(&b,p,den);
        out=nir_vec(&b,parts,3);
    }
    nir_store_output(&b,out,zero,.src_type=nir_type_float32,.io_semantics={.location=FRAG_RESULT_DATA0,.num_slots=1});
    nir_validate_shader(s,"input");
    binary32::lower(s);
    nir_validate_shader(s,"lowering");
    unsigned phis=0;
    nir_foreach_block(bb,b.impl) nir_foreach_instr(i,bb) phis+=i->type==nir_instr_type_phi;
    assert(phis==(vector?1u:3u));
    // Only bind the input after the dynamic shader has been lowered.
    b.cursor=nir_before_instr(nir_def_instr(v));
    nir_const_value src[4]{};
    for(unsigned i=0;i<3;i++)src[i].u32=x[i];
    src[3].u32=d;
    nir_def_rewrite_uses(v,nir_build_imm(&b,4,32,src));
    nir_progress(true,b.impl,nir_metadata_control_flow);
    bool progress;
    do {
        progress=nir_opt_constant_folding(s);
        progress|=nir_opt_dead_cf(s);
        progress|=nir_opt_remove_phis(s);
        progress|=nir_opt_copy_prop(s);
        progress|=nir_opt_dce(s);
    } while(progress);
    nir_validate_shader(s,"specialization");
    unsigned stores=0;
    nir_foreach_block(bb,b.impl) nir_foreach_instr(i,bb) {
        if(i->type!=nir_instr_type_intrinsic)continue;
        auto *a=nir_instr_as_intrinsic(i);
        assert(a->intrinsic==nir_intrinsic_store_output && nir_src_is_const(a->src[0]));
        auto *result=nir_src_as_const_value(a->src[0]);
        for(unsigned j=0;j<3;j++) {
            uint32_t n=x[order[j]],want=exact::div_ref(n,d);
            if(result[j].u32!=want) {
                std::fprintf(stderr,"BAD vec=%d x=%08x d=%08x got=%08x expected=%08x\n",vector,n,d,result[j].u32,want);
                std::abort();
            }
        }
        ++stores;
    }
    assert(stores==1);
    ralloc_free(s);
}
int main(){
    glsl_type_singleton_init_or_ref();
    constexpr uint32_t inputs[]={0,1,0x7fffff,0x800000,0x800001,0x00800002,
        0x3f800000,0x3fbfffff,0x3fc00000,0x3fc00001,0x3fc00002,0x3fffffff,
        0x7f7fffff,0x7f800000,0x7f800001,0x7fc01234,0x7fffffff,0x40000000};
    constexpr uint32_t denom[]={0x3f800000,0x3f800001,0x3f7fffff,0x3f800002,
        0x3f7ffffe,0xbf800000,0x40000000,0,0x80000000,1,0x807fffff,0x800000,
        0x7f7fffff,0x7f800000,0x7fc00000,0xffffffff};
    unsigned count=0;
    for(auto d:denom) for(unsigned sign:{0u,0x80000000u})
        for(unsigned i=0;i<std::size(inputs);i+=3) {
            uint32_t v[]={inputs[i]^sign,inputs[i+1]^sign,inputs[i+2]^sign};
            for(bool vector:{false,true}) { check(d,v,vector);count+=3; }
        }
    glsl_type_singleton_decref();
    std::printf("NIR_FOLD_PASS lanes=%u\n",count);
}
