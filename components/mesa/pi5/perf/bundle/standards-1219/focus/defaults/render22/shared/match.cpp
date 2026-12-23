// SPDX-License-Identifier: MIT
#include "nir.h"
#include <cassert>
#include <cstdio>
#include <new>
#include "matcher.inc"
struct Record {
    alignas(nir_alu_instr) unsigned char data[sizeof(nir_alu_instr)+2*sizeof(nir_alu_src)]{};
    nir_alu_instr *a=new(data) nir_alu_instr{};
};
int main() {
    unsigned accepted=0,rejected=0;
    for (unsigned last=2;last<20;++last) for(unsigned sw=0;sw<4;++sw)
    for(unsigned scenario=0; scenario<11; ++scenario) {
        exec_list list;
        exec_list_make_empty(&list);
        Record data[20], inputs[5];
        for(auto &in:inputs) {
            in.a->instr.type=nir_instr_type_alu;
            in.a->def.num_components=4;
            in.a->def.bit_size=32;
        }
        for(unsigned i=0;i<=last;++i) {
            auto *a=data[i].a;
            a->instr.type=nir_instr_type_alu;
            a->def.num_components=1;
            a->def.bit_size=32;
            a->op=(i<2||i==last)?nir_op_fdiv:nir_op_fadd;
            a->src[0].src.ssa=&inputs[i==last?2:i%2].a->def;
            a->src[1].src.ssa=&inputs[3].a->def;
            a->src[1].swizzle[0]=sw;
            exec_list_push_tail(&list,&a->instr.node);
        }
        auto *end=data[last].a;
        switch(scenario) {
            case 1: end->src[1].swizzle[0]=(sw+1)%4;break;
            case 2: end->src[1].src.ssa=&inputs[4].a->def;break;
            case 3: end->src[0].src.ssa=&data[last-1].a->def;break;
            case 4: end->def.num_components=2;break;
            case 5: end->def.bit_size=16;break;
            case 6: inputs[2].a->instr.type=nir_instr_type_load_const;break;
            case 7: inputs[3].a->instr.type=nir_instr_type_load_const;break;
            case 8: data[1].a->instr.type=nir_instr_type_intrinsic;break;
            case 9: end->op=nir_op_fmul;break;
            case 10: data[0].a->op=nir_op_fmul;break;
        }
        nir_alu_instr *ops[3]{};
        bool match=shared_three(&data[0].a->instr,ops);
        assert(match==(scenario==0 && last<16));
        if(match){
            assert(ops[0]==data[0].a && ops[1]==data[1].a && ops[2]==end);
            ++accepted;
        }else ++rejected;
    }
    std::printf("MATCH_PASS admitted=%u refused=%u\n",accepted,rejected);
}
