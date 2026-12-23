// SPDX-License-Identifier: MIT
#include "nir.h"
#include <cassert>
#include <cstdio>
#include "stats.inc"
int main() {
    nir_alu_instr records[35]{};
    for (auto &r:records) r.op=nir_op_frsq;
    unsigned checks=0;
    for(unsigned reserved=0;reserved<=32;++reserved) {
        Stats stats{};
        for(unsigned i=0;i<reserved;++i) stats.quantized[stats.count++]=&records[i].def;
        stats.paired(&records[34].def,MESA_SHADER_VERTEX);
        stats.paired(&records[33].def,MESA_SHADER_COMPUTE);
        assert(stats.count==reserved);
        for(unsigned i=reserved;i<=32;++i) stats.paired(&records[i].def,MESA_SHADER_FRAGMENT);
        assert(stats.count==32);
        for(unsigned i=0;i<35;++i) {
            assert(stats.internal(&records[i])==(i<32));
            records[i].op=nir_op_fsqrt;
            assert(!stats.internal(&records[i]));
            records[i].op=nir_op_frsq;
            ++checks;
        }
    }
    std::printf("SCOPE_PASS identities=%u\n",checks);
}
