// SPDX-License-Identifier: MIT
#include "compiler/nir/nir_builder.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

extern "C" bool v3d_nir_lower_subgroup64(nir_shader *);

static void require(bool check) {
    if (!check) std::abort();
}

int main() {
    glsl_type_singleton_init_or_ref();
    nir_shader_compiler_options options{};
    unsigned cases = 0, changed = 0;
    for (auto stage : {MESA_SHADER_COMPUTE, MESA_SHADER_KERNEL, MESA_SHADER_FRAGMENT})
    for (unsigned width : {1u, 2u, 3u, 4u})
    for (unsigned bits : {16u, 32u, 64u})
    for (unsigned cluster : {0u, 2u, 4u, 8u, 16u})
    for (auto op : {nir_op_iadd, nir_op_imul, nir_op_ixor})
    for (int source : {-1, 0, 1, 2, 3}) {
        auto b = nir_builder_init_simple_shader(stage, &options, "count-test");
        nir_def *input = source < 0 ? nir_undef(&b, width, bits) :
            nir_imm_intN_t(&b, source, bits);
        if (source >= 0 && width > 1) {
            nir_const_value values[4] = {};
            for (auto &v : values) v = nir_const_value_for_int(source,bits);
            input = nir_build_imm(&b,width,bits,values);
        }
        auto *r = nir_reduce(&b, input, .reduction_op = op);
        auto *intr = nir_instr_as_intrinsic(nir_def_instr(r));
        nir_intrinsic_set_cluster_size(intr,cluster);
        nir_def *use = nir_iadd_imm(&b,r,3);
        nir_validate_shader(b.shader,"before active lanes");
        const bool want = stage == MESA_SHADER_COMPUTE && width == 1 && bits == 32 &&
            cluster == 0 && op == nir_op_iadd && source == 1;
        require(v3d_nir_lower_subgroup64(b.shader) == want);
        nir_validate_shader(b.shader,"after active lanes");
        require(!v3d_nir_lower_subgroup64(b.shader));
        nir_def *out = nir_instr_as_alu(nir_def_instr(use))->src[0].src.ssa;
        if (want) {
            auto *count = nir_instr_as_alu(nir_def_instr(out));
            require(count->op == nir_op_bit_count);
            auto *vote = nir_instr_as_intrinsic(nir_def_instr(count->src[0].src.ssa));
            require(vote->intrinsic == nir_intrinsic_ballot);
            require(nir_src_as_bool(vote->src[0]));
            ++changed;
        } else require(out == r);
        ralloc_free(b.shader);
        ++cases;
    }
    glsl_type_singleton_decref();
    require(cases == 2700 && changed == 1);
    std::printf("NIR_PASS cases=%u changed=%u\n",cases,changed);
}

