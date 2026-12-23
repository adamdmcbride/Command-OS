// Only a cluster of scalar quotients with one identical dynamic channel.
// Each numerator must already be available at the first instruction.
// Moving the pure calculations must never move their dependencies.
inline bool shared_three(nir_instr *first, nir_alu_instr *(&ops)[3])
{
    unsigned n=0;
    nir_instr *cursor=first;
    for (unsigned step=0; cursor && step<16; ++step,cursor=nir_instr_next(cursor)) {
        if (cursor->type!=nir_instr_type_alu) return false;
        auto *a=nir_instr_as_alu(cursor);
        if (a->op!=nir_op_fdiv) {
            if (step==0) return false;
            continue;
        }
        if (a->def.num_components!=1 || a->def.bit_size!=32 ||
            nir_src_is_const(a->src[0].src) || nir_src_is_const(a->src[1].src))
            return false;
        if (n && (a->src[1].src.ssa!=ops[0]->src[1].src.ssa ||
                  a->src[1].swizzle[0]!=ops[0]->src[1].swizzle[0]))
            return false;
        for (auto *p=first; p!=cursor; p=nir_instr_next(p))
            if (nir_def_instr(a->src[0].src.ssa)==p) return false;
        ops[n++]=a;
        if (n==3) return true;
    }
    return false;
}
