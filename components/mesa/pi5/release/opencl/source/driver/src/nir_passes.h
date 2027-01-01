/*
 * Copyright 2022 Red Hat.
 *
 * SPDX-License-Identifier: MIT
 */

#include "nir.h"

struct cl_nir_lower_state {
    size_t base_global_invoc_id_loc;
    size_t base_workgroup_id_loc;
    size_t const_buf_loc;
    size_t global_size_loc;
    size_t printf_buf_loc;
    size_t work_dim_loc;
    size_t num_workgroups_loc;
    size_t global_var_loc;
    size_t clock_counter_loc;
    size_t device_enqueue_loc;
    size_t enqueued_local_size_loc;
};

bool cl_nir_lower_intrinsics(nir_shader *nir, struct cl_nir_lower_state *state);
bool cl_nir_lower_inputs(nir_shader *nir);
bool cl_nir_insert_libclc_config(nir_shader *nir);
bool cl_nir_uses_generic(nir_shader *nir);
unsigned cl_nir_ptr_size(const nir_shader *nir);
bool cl_nir_lower_flat_shared(nir_shader *nir);
bool cl_nir_uses_shader_clock(nir_shader *nir);
bool cl_nir_uses_device_enqueue(nir_shader *nir);
bool cl_nir_fix_generic_null(nir_shader *nir);
bool cl_nir_lower_device_enqueue(nir_shader *nir, size_t loc);
bool cl_nir_lower_non_uniform_ids(nir_shader *nir, bool non_uniform);
bool cl_nir_lower_shader_clock(nir_shader *nir, size_t loc);
