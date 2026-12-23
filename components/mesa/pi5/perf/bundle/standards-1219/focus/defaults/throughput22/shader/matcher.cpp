// SPDX-License-Identifier: MIT
#include "nir.h"
#include "load.inc"
#include "binary32.hpp"
using binary32::RootDomain;
#include "range.inc"
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <memory>

// Minimal in-memory NIR definitions. No renderer, driver or lowering
// pipeline. All swizzles and instruction layout come from Mesa.
using Domain=binary32::RootDomain;
static unsigned total,matched;
struct Node {
    std::unique_ptr<nir_alu_instr,decltype(&std::free)> a;
    explicit Node(nir_op op,unsigned components=4)
        :a(static_cast<nir_alu_instr *>(std::calloc(1,sizeof(nir_alu_instr)+4*sizeof(nir_alu_src))),std::free) {
        if (!a) std::abort();
        a->instr.type=nir_instr_type_alu;
        a->op=op;
        a->def.bit_size=32;
        a->def.num_components=components;
    }
    nir_alu_src src() const {
        nir_alu_src out{};
        out.src.ssa=&a->def;
        for(unsigned j=0;j<a->def.num_components;++j) out.swizzle[j]=j;
        return out;
    }
    nir_alu_src &operator[](unsigned j) {return a->src[j];}
};
static void expect(nir_alu_src arg,unsigned lane,Domain want,unsigned stage=MESA_SHADER_FRAGMENT) {
    Domain got=root_domain(arg,lane,stage);
    if(got!=want) {
        std::fprintf(stderr,"failed row=%u lane=%u want=%u got=%u\n",total,lane,unsigned(want),unsigned(got));
        std::exit(1);
    }
    ++total;
    matched+=got==Domain::squares;
}
int main() {
    constexpr Domain yes=Domain::squares,no=Domain::general;
    Node a(nir_op_fneg),b(nir_op_fneg),mul(nir_op_fmul),add(nir_op_fadd),mac(nir_op_ffma),move(nir_op_mov);
    // Vary both source swizzles and the component requested by the root.
    for(unsigned j=0;j<4;++j) for(unsigned k=0;k<4;++k)
    for(unsigned x=0;x<4;++x) for(unsigned y=0;y<4;++y) {
        mul[0]=mul[1]=a.src();
        mul[0].swizzle[j]=x;
        mul[1].swizzle[j]=y;
        auto in=mul.src();
        in.swizzle[k]=j;
        const Domain same=x==y ? yes:no;
        expect(in,k,same);
        expect(in,k,no,MESA_SHADER_VERTEX);
        expect(in,k,no,MESA_SHADER_COMPUTE);
        add[0]=add[1]=in;
        expect(add.src(),k,same);
        move[0]=add.src();
        expect(move.src(),k,same);
        add[1]=a.src();
        expect(add.src(),k,no);
        for(nir_op op:{nir_op_ffma,nir_op_ffma_weak}) {
            mac.a->op=op;
            mac[0]=mac[1]=a.src();
            mac[2]=in;
            expect(mac.src(),k,same);
            mac[1]=b.src();
            expect(mac.src(),k,no);
            mac[1]=a.src(); mac[2]=b.src();
            expect(mac.src(),k,no);
        }
        mul[1].src.ssa=&b.a->def;
        expect(in,k,no);
    }
    for(nir_op op:{nir_op_fdot2,nir_op_fdot3,nir_op_fdot4}) {
        const unsigned n=op==nir_op_fdot2?2:op==nir_op_fdot3?3:4;
        Node dot(op,1);
        for(unsigned mask=0;mask<16;++mask) {
            dot[0]=dot[1]=a.src();
            for(unsigned i=0;i<4;++i) if(mask&(1u<<i)) dot[1].swizzle[i]^=1;
            expect(dot.src(),0,(mask&((1u<<n)-1))?no:yes);
            dot[1].src.ssa=&b.a->def;
            expect(dot.src(),0,no);
        }
    }
    mul[0]=mul[1]=a.src();
    expect(mul.src(),0,yes);
    a.a->def.bit_size=16;
    expect(mul.src(),0,no);
    a.a->def.bit_size=32;
    nir_undef_instr undef{};
    undef.instr.type=nir_instr_type_undef;
    undef.def.bit_size=32;undef.def.num_components=4;
    mul[0].src.ssa=mul[1].src.ssa=&undef.def;
    expect(mul.src(),0,no);
    mul[0]=mul[1]=a.src();
    Node m1(nir_op_mov),m2(nir_op_mov),m3(nir_op_mov),m4(nir_op_mov),m5(nir_op_mov);
    m1[0]=mul.src();m2[0]=m1.src();m3[0]=m2.src();m4[0]=m3.src();m5[0]=m4.src();
    expect(m4.src(),0,yes);
    expect(m5.src(),0,no);
    Node conv(nir_op_u2f32);
    conv[0]=b.src();
    mul[0]=mul[1]=conv.src();
    expect(mul.src(),0,Domain::nonnegative);
    expect(mul.src(),0,Domain::nonnegative,MESA_SHADER_VERTEX);
    expect(mul.src(),0,no,MESA_SHADER_COMPUTE);
    expect({},0,no);
    expect(a.src(),NIR_MAX_VEC_COMPONENTS,no);
    // With a reversed mov and a second swizzle, each lane must resolve
    // through both sources to the same component of the same definition.
    mul[0]=mul[1]=a.src();
    mul[1].swizzle[2]=1;
    move[0]=mul.src();
    for(unsigned j=0;j<4;++j) move[0].swizzle[j]=3-j;
    for(unsigned j=0;j<4;++j) for(unsigned k=0;k<4;++k) {
        auto in=move.src();
        in.swizzle[k]=j;
        expect(in,k,j==1?no:yes);
    }
    using Constant=std::unique_ptr<nir_load_const_instr,decltype(&std::free)>;
    Constant literal(static_cast<nir_load_const_instr *>(std::calloc(1,sizeof(nir_load_const_instr)+sizeof(nir_const_value))),std::free);
    if (!literal) std::abort();
    literal->instr.type=nir_instr_type_load_const;
    literal->def.bit_size=32;
    literal->def.num_components=1;
    literal->value[0].u32=0x80000000u;
    nir_alu_src negzero{};
    negzero.src.ssa=&literal->def;
    expect(negzero,0,no);
    mul[0]=mul[1]=negzero;
    expect(mul.src(),0,yes);
    mul[1]=a.src();
    expect(mul.src(),0,no);
    literal->value[0].u32=0x3f800000u;
    expect(negzero,0,Domain::positive);
    std::printf("PASS decisions=%u squares=%u other=%u\n",total,matched,total-matched);
}
