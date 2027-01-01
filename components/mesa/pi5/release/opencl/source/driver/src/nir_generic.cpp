// SPDX-License-Identifier: MIT
/* Does a kernel use the OpenCL generic address space? Those kernels get
 * local and private memory lowered to flat device addresses. */
#include "nir.h"
#include "nir_builder.h"

extern "C" bool
cl_nir_uses_generic(nir_shader *nir)
{
   nir_foreach_function_impl(impl, nir) {
      nir_foreach_block(block, impl) {
         nir_foreach_instr(instr, block) {
            /* nir_var_mem_generic is the set of all modes a generic pointer
             * can have. An ordinary pointer has one of them.
             */
            if (instr->type == nir_instr_type_deref &&
                util_bitcount(nir_instr_as_deref(instr)->modes &
                              nir_var_mem_generic) > 1)
               return true;
         }
      }
   }
   return false;
}

/* After nir_lower_explicit_io of local memory with a global address format
 * the shared intrinsics carry full device addresses (shared base included),
 * while the driver adds the shared base again. Turn them into global access
 * on that address, as Panfrost's pan_nir_lower_mem_to_global does. */
static bool
lower_flat_shared(nir_builder *b, nir_intrinsic_instr *intr, void *)
{
   nir_intrinsic_op op;
   switch (intr->intrinsic) {
   case nir_intrinsic_load_shared: op = nir_intrinsic_load_global; break;
   case nir_intrinsic_store_shared: op = nir_intrinsic_store_global; break;
   case nir_intrinsic_shared_atomic: op = nir_intrinsic_global_atomic; break;
   case nir_intrinsic_shared_atomic_swap: op = nir_intrinsic_global_atomic_swap; break;
   default: return false;
   }

   b->cursor = nir_before_instr(&intr->instr);
   bool store = intr->intrinsic == nir_intrinsic_store_shared;
   unsigned addr_src = store ? 1 : 0;
   nir_def *addr = intr->src[addr_src].ssa;
   if (nir_intrinsic_has_base(intr) && nir_intrinsic_base(intr))
      addr = nir_iadd_imm(b, addr, nir_intrinsic_base(intr));

   nir_intrinsic_instr *g = nir_intrinsic_instr_create(b->shader, op);
   unsigned nsrc = nir_intrinsic_infos[op].num_srcs;
   for (unsigned i = 0; i < nsrc; i++)
      g->src[i] = nir_src_for_ssa(i == addr_src ? addr : intr->src[i].ssa);
   g->num_components = intr->num_components;
   if (nir_intrinsic_has_write_mask(g))
      nir_intrinsic_set_write_mask(g, nir_intrinsic_write_mask(intr));
   if (nir_intrinsic_has_access(g))
      nir_intrinsic_set_access(g, nir_intrinsic_access(intr));
   if (nir_intrinsic_has_align_mul(g) && nir_intrinsic_has_align_mul(intr))
      nir_intrinsic_set_align(g, nir_intrinsic_align_mul(intr),
                              nir_intrinsic_align_offset(intr));
   if (nir_intrinsic_has_atomic_op(g))
      nir_intrinsic_set_atomic_op(g, nir_intrinsic_atomic_op(intr));
   if (nir_intrinsic_infos[op].has_dest) {
      nir_def_init(&g->instr, &g->def, intr->def.num_components,
                   intr->def.bit_size);
      nir_builder_instr_insert(b, &g->instr);
      nir_def_replace(&intr->def, &g->def);
   } else {
      nir_builder_instr_insert(b, &g->instr);
      nir_instr_remove(&intr->instr);
   }
   return true;
}

/* The launch passes a local memory argument as the offset in the memory of the
 * work-group (vtn_emit_kernel_entry_point_wrapper marks the variable). */
static bool
add_shared_base(nir_builder *b, nir_intrinsic_instr *intr, void *)
{
   if (intr->intrinsic != nir_intrinsic_load_deref)
      return false;
   nir_variable *var = nir_intrinsic_get_var(intr, 0);
   if (!var || var->data.mode != nir_var_uniform ||
       !var->data.aliased_shared_memory)
      return false;

   assert(intr->def.num_components == 1);
   b->cursor = nir_after_instr(&intr->instr);
   nir_def *base = nir_u2uN(b, nir_load_shared_base_ptr(b, 1, 32),
                            intr->def.bit_size);
   nir_def *addr = nir_iadd(b, &intr->def, base);
   nir_def_rewrite_uses_after(&intr->def, addr);
   return true;
}

extern "C" bool
cl_nir_lower_flat_shared(nir_shader *nir)
{
   bool progress = nir_shader_intrinsics_pass(nir, add_shared_base,
                                              nir_metadata_control_flow, NULL);
   progress |= nir_shader_intrinsics_pass(nir, lower_flat_shared,
                                          nir_metadata_control_flow, NULL);
   return progress;
}

/* cl_khr_kernel_clock without a hardware shader clock (V3D has no counter a
 * QPU can read): every clock read is a 64-bit atomic increment of one counter
 * per device, which is monotonic at device, work-group and sub-group scope.
 * Runs after nir_lower_explicit_io of global memory, so it emits a raw global
 * atomic on the counter address loaded from the uniform at `loc`. */
extern "C" bool
cl_nir_uses_shader_clock(nir_shader *nir)
{
   nir_foreach_function_impl(impl, nir) {
      nir_foreach_block(block, impl) {
         nir_foreach_instr(instr, block) {
            if (instr->type == nir_instr_type_intrinsic &&
                nir_instr_as_intrinsic(instr)->intrinsic == nir_intrinsic_shader_clock)
               return true;
         }
      }
   }
   return false;
}

static bool
lower_shader_clock(nir_builder *b, nir_intrinsic_instr *intr, void *data)
{
   if (intr->intrinsic != nir_intrinsic_shader_clock)
      return false;
   size_t loc = *(size_t *)data;
   b->cursor = nir_before_instr(&intr->instr);
   nir_variable *var =
      nir_find_variable_with_location(b->shader, nir_var_uniform, loc);
   nir_def *addr = nir_load_var(b, var);
   nir_def *v = nir_global_atomic(b, 64, addr, nir_imm_int64(b, 1),
                                  .atomic_op = nir_atomic_op_iadd);
   nir_def_replace(&intr->def, nir_unpack_64_2x32(b, v));
   return true;
}

extern "C" bool
cl_nir_lower_shader_clock(nir_shader *nir, size_t loc)
{
   return nir_shader_intrinsics_pass(nir, lower_shader_clock,
                                     nir_metadata_control_flow, &loc);
}

/* Device-side enqueue (spirv/vtn_enqueue.cpp): the launch-record buffer
 * address comes from the uniform at `loc`, a per-launch buffer. */
extern "C" bool
cl_nir_uses_device_enqueue(nir_shader *nir)
{
   nir_foreach_function_impl(impl, nir) {
      nir_foreach_block(block, impl) {
         nir_foreach_instr(instr, block) {
            if (instr->type == nir_instr_type_intrinsic &&
                nir_instr_as_intrinsic(instr)->intrinsic ==
                   nir_intrinsic_load_device_enqueue_buffer_address)
               return true;
         }
      }
   }
   return false;
}

static bool
lower_device_enqueue(nir_builder *b, nir_intrinsic_instr *intr, void *data)
{
   if (intr->intrinsic != nir_intrinsic_load_device_enqueue_buffer_address)
      return false;
   size_t loc = *(size_t *)data;
   b->cursor = nir_before_instr(&intr->instr);
   nir_variable *var =
      nir_find_variable_with_location(b->shader, nir_var_uniform, loc);
   nir_def_replace(&intr->def,
                   nir_u2uN(b, nir_load_var(b, var), intr->def.bit_size));
   return true;
}

extern "C" bool
cl_nir_lower_device_enqueue(nir_shader *nir, size_t loc)
{
   return nir_shader_intrinsics_pass(nir, lower_device_enqueue,
                                     nir_metadata_control_flow, &loc);
}

/* Flat generic addressing keeps vtn's NULL of local and private pointers
 * (the offset format's ~0), but a generic NULL is 0. Map one to the other at
 * every cast between those spaces and generic, so NULL stays NULL (as
 * nir_lower_explicit_io does for the 62bit_generic format). */
static bool
fix_generic_null(nir_builder *b, nir_instr *instr, void *)
{
   if (instr->type != nir_instr_type_deref)
      return false;
   nir_deref_instr *cast = nir_instr_as_deref(instr);
   if (cast->deref_type != nir_deref_type_cast)
      return false;
   nir_def *src = cast->parent.ssa;
   /* the pointer may come through moves (vtn copies) */
   nir_def *d = src;
   unsigned part = 0; /* of a vector that a move takes it from */
   while (nir_def_instr(d)->type == nir_instr_type_alu &&
          nir_def_as_alu(d)->op == nir_op_mov) {
      part = nir_def_as_alu(d)->src[0].swizzle[part];
      d = nir_def_as_alu(d)->src[0].src.ssa;
   }
   if (!nir_def_is_deref(d)) {
      /* clang writes a local NULL as the cast of a constant generic NULL. */
      const bool null = nir_def_instr(d)->type == nir_instr_type_load_const &&
                        !nir_const_value_as_uint(nir_def_as_load_const(d)->value[part], d->bit_size);
      if (!null || cast->modes & ~(unsigned)(nir_var_mem_shared | nir_var_function_temp | nir_var_shader_temp))
         return false;
      b->cursor = nir_before_instr(instr);
      nir_src_rewrite(&cast->parent, nir_imm_intN_t(b, src->bit_size == 64 ? ~0ull : 0xffffffffull, src->bit_size));
      return true;
   }
   nir_variable_mode from = nir_def_as_deref(d)->modes;
   const nir_variable_mode flat = (nir_variable_mode)(nir_var_mem_shared |
                                                      nir_var_function_temp |
                                                      nir_var_shader_temp);
   const unsigned other = nir_var_all & ~(unsigned)flat;
   bool to_generic = !(from & other) && (cast->modes & other);
   bool from_generic = (from & other) && !(cast->modes & other) && (from & flat);
   if (!to_generic && !from_generic)
      return false;
   /* The address of a variable (or of a part of one) is never NULL. Keep
    * that cast plain: a select on it hides the variable from the deref
    * alias analysis, which then dropped stores to block literals made in a
    * loop (CTS execute_block block_typedef_loop). */
   if (to_generic) {
      nir_deref_instr *root = nir_def_as_deref(d);
      while (root->deref_type != nir_deref_type_var &&
             root->deref_type != nir_deref_type_cast)
         root = nir_deref_instr_parent(root);
      if (root->deref_type == nir_deref_type_var)
         return false;
   }
   b->cursor = nir_before_instr(instr);
   unsigned bits = src->bit_size;
   nir_def *offset_null = nir_imm_intN_t(b, bits == 64 ? ~0ull : 0xffffffffull, bits);
   nir_def *zero = nir_imm_intN_t(b, 0, bits);
   nir_def *v;
   if (to_generic)
      v = nir_bcsel(b, nir_ieq(b, src, offset_null), zero, src);
   else
      v = nir_bcsel(b, nir_ieq(b, src, zero), offset_null, src);
   nir_src_rewrite(&cast->parent, v);
   return true;
}

extern "C" bool
cl_nir_fix_generic_null(nir_shader *nir)
{
   return nir_shader_instructions_pass(nir, fix_generic_null,
                                       nir_metadata_control_flow, NULL);
}

/* Non-uniform work-groups: a launch is split into uniform regions (core/kernel.rs), and the
 * remainder regions run with a smaller work-group. OpenCL defines
 *    get_global_id = get_group_id * get_enqueued_local_size + get_local_id + offset,
 * so the global id must use the enqueued size, not the size of the running group.
 * With `non_uniform` false (launches known to be uniform) the enqueued size is the group size. */
static bool
lower_non_uniform_ids(nir_builder *b, nir_intrinsic_instr *intr, void *data)
{
   bool non_uniform = *(bool *)data;
   b->cursor = nir_before_instr(&intr->instr);
   unsigned bits = intr->def.bit_size;

   switch (intr->intrinsic) {
   case nir_intrinsic_load_enqueued_workgroup_size:
      if (non_uniform)
         return false;
      nir_def_replace(&intr->def, nir_u2uN(b, nir_load_workgroup_size(b), bits));
      return true;
   case nir_intrinsic_load_global_invocation_id:
   case nir_intrinsic_load_global_invocation_index: {
      if (!non_uniform)
         return false;
      unsigned gbits = bits;
      nir_def *group = nir_iadd(b, nir_u2uN(b, nir_load_workgroup_id(b), gbits),
                                nir_load_base_workgroup_id(b, gbits));
      nir_def *size = nir_load_enqueued_workgroup_size(b, gbits);
      nir_def *id = nir_iadd(b, nir_imul(b, group, size),
                             nir_u2uN(b, nir_load_local_invocation_id(b), gbits));
      if (intr->intrinsic == nir_intrinsic_load_global_invocation_index) {
         /* global_linear_id ignores the global offset:
          * id.x + (id.y + id.z * size.y) * size.x */
         nir_def *gsize = nir_load_global_size(b, gbits);
         nir_def *index = nir_imul(b, nir_channel(b, id, 2), nir_channel(b, gsize, 1));
         index = nir_iadd(b, nir_channel(b, id, 1), index);
         index = nir_imul(b, nir_channel(b, gsize, 0), index);
         id = nir_iadd(b, nir_channel(b, id, 0), index);
      }
      nir_def_replace(&intr->def, id);
      return true;
   }
   default:
      return false;
   }
}

extern "C" bool
cl_nir_lower_non_uniform_ids(nir_shader *nir, bool non_uniform)
{
   return nir_shader_intrinsics_pass(nir, lower_non_uniform_ids,
                                     nir_metadata_control_flow, &non_uniform);
}
