/*
 * Copyright 2020 Red Hat.
 * Copyright 2022 Red Hat.
 * SPDX-License-Identifier: MIT
 *
 * From SPIR-V to the code a driver takes. Ported from rusticl core/kernel.rs, core/program.rs,
 * core/device.rs, mesa/compiler/nir.rs and mesa/compiler/clc/spirv.rs. The passes and their order
 * are the same, so the code is too.
 */
#include "kernel.h"

#include <algorithm>
#include <cstdio>
#include <map>

#include "compiler/clc/nir_clc_helpers.h"
#include "compiler/nir/nir.h"
#include "compiler/nir/nir_builder.h"
#include "compiler/nir/nir_serialize.h"
#include "compiler/spirv/nir_spirv.h"
#include "util/blob.h"
#include "util/disk_cache.h"
#include "util/os_time.h"
#include "util/u_inlines.h"
#include "util/u_printf.h"

extern "C" { /* these two headers have no guards for C++ */
#include "compiler/spirv/spirv_info.h"
#include "nir_passes.h"
}

/* Changes when the passes here or the layout of a cache entry change. */
static constexpr char CACHE_TAG[] = "gallium_opencl kernel 3";

void
compiler_init()
{
   glsl_type_singleton_init_or_ref(); /* for good, like the platform */
}

static const nir_shader_compiler_options *
nir_options(const Device *d)
{
   return d->screen->nir_options[MESA_SHADER_COMPUTE];
}

/* --- code for the driver -------------------------------------------------------------------- */

void *
variant_cso(pipe_context *p, const Variant &v)
{
   pipe_compute_state state = {};
   state.ir_type = PIPE_SHADER_IR_NIR;
   state.prog = nir_shader_clone(nullptr, v.nir);
   state.static_shared_mem = v.shared_size;
   return p->create_compute_state(p, &state);
}

void
variant_free(Variant *v)
{
   ralloc_free(v->nir);
   ralloc_free(v->printf);
   v->nir = nullptr;
   v->printf = nullptr;
}

/* --- SPIR-V --------------------------------------------------------------------------------- */

static void
vtn_message(void *, enum nir_spirv_debug_level, size_t, const char *text)
{
   fprintf(stderr, "%s\n", text);
}

/* caps has to live as long as the result. */
static spirv_to_nir_options
spirv_options(const Device *d, unsigned bits, spirv_capabilities *caps)
{
   memset(caps, 0, sizeof(*caps));
   for (cl_uint c : d->spirv_caps)
      spirv_capabilities_set(caps, static_cast<SpvCapability>(c), true);

   const bool small = bits == 32;
   const nir_address_format global =
      small ? nir_address_format_32bit_global : nir_address_format_64bit_global;
   const nir_address_format offset =
      small ? nir_address_format_32bit_offset : nir_address_format_32bit_offset_as_64bit;

   spirv_to_nir_options o = {};
   o.environment = NIR_SPIRV_OPENCL;
   o.float_controls_execution_mode =
      FLOAT_CONTROLS_ROUNDING_MODE_RTE_FP16 | FLOAT_CONTROLS_ROUNDING_MODE_RTE_FP32 |
      FLOAT_CONTROLS_ROUNDING_MODE_RTE_FP64 |
      (d->shader().fp32_denorms ? FLOAT_CONTROLS_DENORM_PRESERVE_FP32
                                : FLOAT_CONTROLS_DENORM_FLUSH_TO_ZERO_FP32) |
      (d->shader().fp16_no_denorms ? FLOAT_CONTROLS_DENORM_FLUSH_TO_ZERO_FP16
                                   : FLOAT_CONTROLS_DENORM_PRESERVE_FP16);
   o.printf = true;
   o.constant_pointer_links = true;
   o.capabilities = caps;
   o.constant_addr_format = o.global_addr_format = global;
   o.shared_addr_format = o.temp_addr_format = offset;
   return o;
}

/* The built-in functions for one pointer width, loaded with the first build that needs them. */
static const nir_shader *
libclc(Device *d, unsigned bits)
{
   std::lock_guard<std::mutex> l(d->libclc_m);
   nir_shader **lib = &d->libclc[bits == 64];
   if (!*lib) {
      spirv_capabilities caps;
      spirv_to_nir_options o = spirv_options(d, bits, &caps);
      if (bits != d->compute().address_bits)
         caps.Float64 = caps.Int64 = caps.GenericPointer = true;
      disk_cache *cache =
         d->screen->get_disk_shader_cache ? d->screen->get_disk_shader_cache(d->screen) : nullptr;
      *lib = nir_load_libclc_shader(bits, cache, &o, nir_options(d), true);
   }
   return *lib;
}

void
libclc_free(Device *d)
{
   for (nir_shader *&lib : d->libclc) {
      ralloc_free(lib);
      lib = nullptr;
   }
}

/* --- passes --------------------------------------------------------------------------------- */

static bool
is_opaque(const glsl_type *t)
{
   return glsl_type_is_image(t) || glsl_type_is_texture(t) || glsl_type_is_sampler(t);
}

static bool
can_remove(nir_variable *var, void *)
{
   return !is_opaque(var->type);
}

static bool
is_inline_sampler(const nir_variable *var)
{
   return glsl_type_is_sampler(var->type) && var->data.sampler.is_inline_sampler;
}

static nir_variable_mode
operator+(nir_variable_mode a, nir_variable_mode b)
{
   return static_cast<nir_variable_mode>((unsigned)a | (unsigned)b);
}

static void
optimize(nir_shader *nir, bool explicit_types)
{
   const nir_shader_compiler_options *o = nir->options;
   bool progress;
   do {
      progress = false;
      NIR_PASS(progress, nir, nir_opt_copy_prop);
      NIR_PASS(progress, nir, nir_opt_copy_prop_vars);
      NIR_PASS(progress, nir, nir_opt_dead_write_vars);
      if (o->lower_to_scalar) {
         NIR_PASS(_, nir, nir_lower_alu_to_scalar, o->lower_to_scalar_filter, nullptr);
         NIR_PASS(_, nir, nir_lower_phis_to_scalar, nullptr, nullptr);
      }
      NIR_PASS(progress, nir, nir_opt_deref);
      if (explicit_types)
         NIR_PASS(progress, nir, nir_opt_memcpy);
      NIR_PASS(progress, nir, nir_opt_dce);
      NIR_PASS(progress, nir, nir_opt_undef);
      NIR_PASS(progress, nir, nir_opt_constant_folding);
      NIR_PASS(progress, nir, nir_opt_cse);
      NIR_PASS(progress, nir, nir_lower_var_copies);
      NIR_PASS(progress, nir, nir_lower_vars_to_ssa);
      NIR_PASS(_, nir, nir_lower_alu);
      NIR_PASS(progress, nir, nir_opt_phi_precision);
      NIR_PASS(progress, nir, nir_opt_algebraic);
      NIR_PASS(progress, nir, nir_opt_algebraic_integer_promotion, 8);
      NIR_PASS(progress, nir, nir_opt_if, nir_opt_if_optimize_phi_true_false);
      NIR_PASS(progress, nir, nir_opt_dead_cf);
      NIR_PASS(progress, nir, nir_opt_remove_phis);
      /* Not too aggressive, but it removes some of the control flow. */
      nir_opt_peephole_select_options select = {};
      select.limit = 8;
      select.indirect_load_ok = true;
      select.expensive_alu_ok = true;
      NIR_PASS(progress, nir, nir_opt_peephole_select, &select);
      NIR_PASS(progress, nir, nir_lower_vec3_to_vec4, nir_var_mem_generic + nir_var_uniform);
      if (o->max_unroll_iterations)
         NIR_PASS(progress, nir, nir_opt_loop_unroll);
      nir_sweep(nir);
   } while (progress);
}

/* Up to the point where the arguments of the kernel are known. */
static const char *
link_and_clean(const Device *d, nir_shader *nir, const nir_shader *lib)
{
   NIR_PASS(_, nir, nir_scale_fdiv);
   NIR_PASS(_, nir, nir_lower_goto_ifs);
   NIR_PASS(_, nir, nir_opt_dead_cf);
   /* A NULL local or private pointer has to stay NULL through a cast to the generic address space.
    * Later the casts are gone.
    */
   if (cl_nir_uses_generic(nir))
      NIR_PASS(_, nir, cl_nir_fix_generic_null);
   NIR_PASS(_, nir, nir_lower_variable_initializers, nir_var_function_temp);

   bool progress;
   do {
      progress = false;
      NIR_PASS(progress, nir, nir_opt_copy_prop);
      NIR_PASS(progress, nir, nir_opt_copy_prop_vars);
      NIR_PASS(progress, nir, nir_opt_dead_write_vars);
      NIR_PASS(progress, nir, nir_opt_deref);
      NIR_PASS(progress, nir, nir_opt_dce);
      NIR_PASS(progress, nir, nir_opt_undef);
      NIR_PASS(progress, nir, nir_opt_constant_folding);
      NIR_PASS(progress, nir, nir_opt_cse);
      NIR_PASS(progress, nir, nir_lower_vars_to_ssa);
      NIR_PASS(progress, nir, nir_opt_algebraic);
   } while (progress);

   NIR_PASS(_, nir, cl_nir_insert_libclc_config);
   NIR_PASS(_, nir, nir_lower_returns);
   NIR_PASS(_, nir, nir_link_shader_functions, lib);
   NIR_PASS(_, nir, nir_inline_functions);
   if (!nir_shader_fully_linked(nir))
      return "nir_shader not fully linked";
   nir_cleanup_functions(nir);
   nir_sweep(nir);

   NIR_PASS(_, nir, nir_dedup_inline_samplers);
   nir_lower_printf_options print = {};
   print.max_buffer_size = PRINTF_BUFFER_SIZE;
   NIR_PASS(_, nir, nir_lower_printf, &print);
   optimize(nir, false);
   return nullptr;
}

/* What spirv_to_nir lets through although the device cannot do it. */
static const char *
unsupported(const Device *d, nir_shader *nir)
{
   if (!d->has_program_globals())
      nir_foreach_variable_with_modes(var, nir, nir_var_mem_global)
         return "program-scope variables are not supported";
   if (!d->has_device_enqueue() && cl_nir_uses_device_enqueue(nir))
      return "device-side enqueue is not supported";
   /* Compilers also declare it for pointers that are gone after inlining; those are no reason to refuse. */
   if (!d->compute().generic_address_space && cl_nir_uses_generic(nir))
      return "the generic address space is not supported";
   if (!d->has_kernel_clock() && cl_nir_uses_shader_clock(nir))
      return "kernel clocks are not supported";
   return nullptr;
}

static const char *
read_args(const clc_kernel_info &info, nir_shader *nir, std::vector<KernelArg> *args)
{
   /* Samplers in the source are at the end of the list and have no place yet. */
   unsigned loc = info.num_args;
   nir_foreach_variable_with_modes(var, nir, nir_var_uniform)
      if (is_inline_sampler(var))
         var->data.location = loc++;

   for (size_t i = 0; i < info.num_args; i++) {
      const clc_kernel_arg &a = info.args[i];
      nir_variable *var = nir_find_variable_with_location(nir, nir_var_uniform, i);
      if (!var)
         var = nir_find_variable_with_location(nir, nir_var_image, i);
      if (!var)
         return "kernel argument without a variable";
      KernelArg k;
      k.name = a.name ? a.name : "";
      k.type_name = a.type_name ? a.type_name : "";
      k.type_qualifier = a.type_qualifier;
      k.access_qualifier = a.access_qualifier;
      switch (a.address_qualifier) {
      case CLC_KERNEL_ARG_ADDRESS_PRIVATE:
         k.kind = glsl_type_is_sampler(var->type) ? ArgKind::sampler : ArgKind::constant;
         k.size = k.kind == ArgKind::constant ? glsl_get_cl_size(var->type) : 0;
         break;
      case CLC_KERNEL_ARG_ADDRESS_CONSTANT:
         k.kind = ArgKind::constmem;
         break;
      case CLC_KERNEL_ARG_ADDRESS_LOCAL:
         k.kind = ArgKind::local;
         break;
      case CLC_KERNEL_ARG_ADDRESS_GLOBAL:
         k.kind = !glsl_type_is_image(var->type)               ? ArgKind::global
                  : var->data.access & ACCESS_NON_WRITEABLE ? ArgKind::texture
                  : var->data.access & ACCESS_NON_READABLE  ? ArgKind::image
                                                            : ArgKind::rw_image;
         break;
      }
      k.dead = !is_opaque(var->type);
      args->push_back(std::move(k));
   }
   return nullptr;
}

/* Before the images get their slots: what a kernel asks about an image comes from the input block,
 * and a level it writes to becomes an image of its own, because drivers only write to the level of
 * the view. places has one entry per location; of an image, offset is the level.
 */
struct ImageLowering {
   nir_shader *nir;
   std::vector<Slot> *places;
   unsigned num_levels; /* that an image can have */
   std::map<nir_variable *, nir_variable *> infos;
   std::map<std::pair<nir_variable *, unsigned>, nir_variable *> levels;

   nir_variable *info(nir_variable *image)
   {
      nir_variable *&v = infos[image];
      if (!v) {
         v = nir_variable_create(nir, nir_var_uniform, glsl_vector_type(GLSL_TYPE_UINT16, 3),
                                 "image_info");
         v->data.location = places->size();
         places->push_back({Slot::image_info, (uint16_t)image->data.location, 0});
      }
      return v;
   }

   nir_variable *at_level(nir_variable *image, unsigned level)
   {
      if (!level)
         return image;
      nir_variable *&v = levels[{image, level}];
      if (!v) {
         v = nir_variable_clone(image, nir);
         nir_shader_add_variable(nir, v);
         v->data.location = places->size();
         places->push_back({Slot::arg, (uint16_t)image->data.location, level});
      }
      return v;
   }

   void store(nir_builder *b, const nir_intrinsic_instr *old, nir_variable *image, unsigned level)
   {
      auto *n = nir_instr_as_intrinsic(nir_instr_clone(nir, &old->instr));
      n->src[0] = nir_src_for_ssa(&nir_build_deref_var(b, at_level(image, level))->def);
      n->src[4] = nir_src_for_ssa(nir_imm_int(b, 0));
      nir_builder_instr_insert(b, &n->instr);
   }

   const char *run();
};

const char *
ImageLowering::run()
{
   nir_function_impl *impl = nir_shader_get_entrypoint(nir);
   std::vector<nir_intrinsic_instr *> todo;
   nir_foreach_block(block, impl) {
      nir_foreach_instr(instr, block) {
         if (instr->type != nir_instr_type_intrinsic)
            continue;
         nir_intrinsic_instr *i = nir_instr_as_intrinsic(instr);
         const auto level0 = [&](unsigned src) {
            return nir_src_is_const(i->src[src]) && !nir_src_as_uint(i->src[src]);
         };
         switch (i->intrinsic) {
         case nir_intrinsic_image_deref_format:
         case nir_intrinsic_image_deref_order:
         case nir_intrinsic_image_deref_levels:
            todo.push_back(i);
            break;
         case nir_intrinsic_image_deref_size:
            if (!level0(1))
               todo.push_back(i);
            break;
         case nir_intrinsic_image_deref_store:
            if (!level0(4))
               todo.push_back(i);
            break;
         default:
            break;
         }
      }
   }
   if (todo.empty())
      return nullptr;

   nir_builder b = nir_builder_create(impl);
   for (nir_intrinsic_instr *i : todo) {
      nir_deref_instr *deref = nir_src_as_deref(i->src[0]);
      nir_variable *image = deref ? nir_deref_instr_get_variable(deref) : nullptr;
      if (!image)
         return "an image is not a kernel argument";
      b.cursor = nir_before_instr(&i->instr);

      if (i->intrinsic == nir_intrinsic_image_deref_store) {
         if (nir_src_is_const(i->src[4])) {
            store(&b, i, image, std::min<uint64_t>(nir_src_as_uint(i->src[4]), num_levels - 1));
         } else {
            nir_def *lod = i->src[4].ssa;
            for (unsigned level = 0; level < num_levels; level++) {
               nir_push_if(&b, nir_ieq_imm(&b, lod, level));
               store(&b, i, image, level);
               nir_pop_if(&b, nullptr);
            }
         }
         nir_instr_remove(&i->instr);
         continue;
      }

      if (i->intrinsic == nir_intrinsic_image_deref_size) {
         if (image->data.access & ACCESS_NON_WRITEABLE)
            continue; /* textures can do it */
         nir_def *lod = i->src[1].ssa, *size[4];
         nir_src_rewrite(&i->src[1], nir_imm_int(&b, 0));
         b.cursor = nir_after_instr(&i->instr);
         const unsigned n = i->def.num_components;
         for (unsigned c = 0; c < n; c++) {
            size[c] = nir_channel(&b, &i->def, c);
            if (c + nir_intrinsic_image_array(i) < n) /* layers do not get fewer */
               size[c] = nir_umax_imm(&b, nir_ushr(&b, size[c], nir_u2u32(&b, lod)), 1);
         }
         nir_def *all = nir_vec(&b, size, n);
         nir_def_rewrite_uses_after(&i->def, all);
         continue;
      }

      const unsigned c = i->intrinsic == nir_intrinsic_image_deref_format  ? 0
                         : i->intrinsic == nir_intrinsic_image_deref_order ? 1
                                                                           : 2;
      nir_def *v = nir_channel(&b, nir_load_var(&b, info(image)), c);
      nir_def_rewrite_uses(&i->def, nir_u2uN(&b, v, i->def.bit_size));
      nir_instr_remove(&i->instr);
   }
   nir_progress(true, impl, nir_metadata_none);
   return nullptr;
}

static const char *
lower_images(const Device *d, nir_shader *nir, std::vector<Slot> *places)
{
   ImageLowering l = {nir, places, 1, {}, {}};
   while (std::max<size_t>(d->caps().max_texture_2d_size, d->max_image_3d()) >> l.num_levels)
      l.num_levels++;
   if (const char *err = l.run())
      return err;

   NIR_PASS(_, nir, nir_lower_readonly_images_to_tex, true);
   NIR_PASS(_, nir, nir_lower_cl_images, !d->caps().nir_images_as_deref,
            !d->caps().nir_samplers_as_deref);

   unsigned textures = 0, images = 0, samplers = 0;
   nir_foreach_variable_with_modes(var, nir, nir_var_uniform + nir_var_image) {
      if (glsl_type_is_sampler(var->type))
         samplers++;
      else if (is_opaque(var->type))
         (var->data.access & ACCESS_NON_WRITEABLE ? textures : images)++;
   }
   if (textures > d->shader().max_sampler_views || images > d->shader().max_shader_images ||
       samplers > d->shader().max_texture_samplers)
      return "the kernel uses more images or samplers than the device has";
   return nullptr;
}

/* The last steps that all variants share. */
static const char *
prepare(const Device *d, nir_shader *nir, size_t num_args, std::vector<Slot> *places)
{
   nir_remove_dead_variables_options dead = {};
   dead.can_remove_var = can_remove;
   NIR_PASS(_, nir, nir_remove_dead_variables,
            nir_var_uniform + nir_var_image + nir_var_mem_constant + nir_var_mem_shared +
               nir_var_function_temp,
            &dead);
   for (size_t i = 0; i < num_args; i++)
      places->push_back({Slot::arg, (uint16_t)i, 0});
   nir_foreach_variable_with_modes(var, nir, nir_var_uniform)
      if (is_inline_sampler(var))
         places->push_back({Slot::arg, SamplerUse::inlined, 0});
   if (const char *err = lower_images(d, nir, places))
      return err;
   NIR_PASS(_, nir, nir_lower_vars_to_explicit_types, nir_var_mem_constant,
            glsl_get_cl_type_size_align);

   /* Before the front end adds its own arguments. */
   if (nir->constant_data_size) {
      assert(!nir->constant_data);
      nir->constant_data = rzalloc_size(nir, nir->constant_data_size);
      nir_gather_explicit_io_initializers(nir, nir->constant_data, nir->constant_data_size,
                                          nir_var_mem_constant);
   }

   NIR_PASS(_, nir, nir_lower_system_values);
   nir_shader_gather_info(nir, nir_shader_get_entrypoint(nir));
   return nullptr;
}

/* The pointers that nir_gather_explicit_io_initializers leaves to the front end. */
static const char *
links(nir_shader *nir, nir_variable_mode mode, std::vector<PointerLink> *out)
{
   out->clear();
   nir_foreach_variable_with_modes(var, nir, mode) {
      const nir_variable *to = var->pointer_initializer;
      if (!to)
         continue;
      const bool constant = to->data.mode == nir_var_mem_constant;
      /* Every kernel has its own copy of the constants, but the variables are there once. */
      if ((constant && mode == nir_var_mem_global) || (!constant && to->data.mode != nir_var_mem_global))
         return "a program-scope pointer to this address space cannot have an initial value";
      out->push_back({var->data.driver_location, to->data.driver_location, constant});
   }
   return nullptr;
}

/* Program-scope variables have their places now. */
static const char *
take_globals(nir_shader *nir, KernelCode *k)
{
   k->globals_data.assign(nir->global_mem_size, 0);
   if (nir->global_mem_size)
      nir_gather_explicit_io_initializers(nir, k->globals_data.data(), k->globals_data.size(),
                                          nir_var_mem_global);
   if (const char *err = links(nir, nir_var_mem_global, &k->globals_links))
      return err;
   return links(nir, nir_var_mem_constant, &k->constant_links);
}

/* The variables of the input block. The index is the location of the variable. */
struct Inputs {
   nir_shader *nir;
   std::vector<Slot> slots;

   void add(size_t *loc, Slot::Kind kind, const glsl_type *type, const char *name)
   {
      *loc = slots.size();
      slots.push_back({kind, 0, 0});
      nir_variable_create(nir, nir_var_uniform, type, name)->data.location = *loc;
   }
};

static void
add_opaque(const nir_variable *var, const Slot &place, Variant *v)
{
   const auto at = [&](auto &list) -> auto & {
      if (list.size() <= var->data.binding)
         list.resize(var->data.binding + 1);
      return list[var->data.binding];
   };
   if (glsl_type_is_sampler(var->type)) {
      SamplerUse &u = at(v->samplers);
      u.arg = place.index;
      const auto &s = var->data.sampler;
      if (place.index == SamplerUse::inlined)
         u.mode = sampler_mode(CL_ADDRESS_NONE + s.addressing_mode,
                               s.filter_mode == SAMPLER_FILTER_MODE_LINEAR ? CL_FILTER_LINEAR
                                                                           : CL_FILTER_NEAREST,
                               s.normalized_coordinates);
   } else if (var->data.access & ACCESS_NON_WRITEABLE) {
      at(v->textures) = place.index;
   } else {
      at(v->images) = {place.index, (uint8_t)place.offset};
   }
}

/* Turns nir into one variant and fills in everything but the driver's objects. */
static const char *
lower(const Device *d, nir_shader *nir, bool fast, const std::vector<Slot> &places, KernelCode *k)
{
   Variant *v = &k->v[fast ? KernelCode::fast : KernelCode::any];
   v->nir = nir; /* k frees it if this fails */
   const nir_shader_compiler_options *o = nir_options(d);
   const unsigned bits = cl_nir_ptr_size(nir); /* of the module, maybe wider than the device */
   const bool wide = bits == 64;
   const glsl_type *pointer = wide ? glsl_uint64_t_type() : glsl_uint_type();
   const glsl_type *size3 = glsl_vector_type(wide ? GLSL_TYPE_UINT64 : GLSL_TYPE_UINT, 3);
   const glsl_type *uint3 = glsl_vector_type(GLSL_TYPE_UINT, 3);
   const nir_address_format global = !wide               ? nir_address_format_32bit_global
                                     : o->has_global_offset ? nir_address_format_64bit_global_32bit_offset
                                                            : nir_address_format_64bit_global;
   const nir_address_format shared =
      wide ? nir_address_format_32bit_offset_as_64bit : nir_address_format_32bit_offset;

   const uint16_t *hint = nir->info.cs.workgroup_size_hint;
   if (fast && (hint[0] || hint[1] || hint[2])) {
      nir->info.workgroup_size_variable = false;
      std::copy(hint, hint + 3, nir->info.workgroup_size);
   }

   nir_lower_compute_system_values_options cs = {};
   cs.has_global_size = true;
   cs.has_base_global_invocation_id = cs.has_base_workgroup_id = !fast;
   /* The general variant also runs the smaller groups at the end of a dimension. */
   NIR_PASS(_, nir, cl_nir_lower_non_uniform_ids, !fast);
   NIR_PASS(_, nir, nir_lower_compute_system_values, &cs);
   nir_shader_gather_info(nir, nir_shader_get_entrypoint(nir));

   Inputs in = {nir, places};
   cl_nir_lower_state loc = {};
   const BITSET_WORD *read = nir->info.system_values_read;
   if (BITSET_TEST(read, SYSTEM_VALUE_BASE_GLOBAL_INVOCATION_ID))
      in.add(&loc.base_global_invoc_id_loc, Slot::global_offset, size3, "base_global_invocation_id");
   if (BITSET_TEST(read, SYSTEM_VALUE_GLOBAL_GROUP_SIZE))
      in.add(&loc.global_size_loc, Slot::global_size, size3, "global_size");
   if (BITSET_TEST(read, SYSTEM_VALUE_BASE_WORKGROUP_ID))
      in.add(&loc.base_workgroup_id_loc, Slot::group_offset, size3, "base_workgroup_id");
   if (BITSET_TEST(read, SYSTEM_VALUE_ENQUEUED_WORKGROUP_SIZE))
      in.add(&loc.enqueued_local_size_loc, Slot::enqueued_local, uint3, "enqueued_local_size");
   if (BITSET_TEST(read, SYSTEM_VALUE_NUM_WORKGROUPS))
      in.add(&loc.num_workgroups_loc, Slot::num_groups, uint3, "num_workgroups");
   if (nir->constant_data && nir->constant_data_size)
      in.add(&loc.const_buf_loc, Slot::constants, pointer, "constant_buffer_addr");
   nir_foreach_variable_with_modes(var, nir, nir_var_mem_global) {
      in.add(&loc.global_var_loc, Slot::globals, pointer, "global_variables_addr");
      break; /* one address for all */
   }
   const bool enqueues = cl_nir_uses_device_enqueue(nir);
   const bool count_clock = d->clock_emulated() && cl_nir_uses_shader_clock(nir);
   if (enqueues)
      in.add(&loc.device_enqueue_loc, Slot::enqueue_buffer, pointer, "device_enqueue_buffer_addr");
   if (count_clock)
      in.add(&loc.clock_counter_loc, Slot::clock, pointer, "clock_counter_addr");
   if (nir->printf_info && nir->printf_info_count)
      in.add(&loc.printf_buf_loc, Slot::printf_buffer, pointer, "printf_buffer_addr");
   if (BITSET_TEST(read, SYSTEM_VALUE_WORK_DIM))
      in.add(&loc.work_dim_loc, Slot::work_dim, glsl_uint8_t_type(), "work_dim");

   /* After the first optimizations, which remove unused scratch memory. */
   NIR_PASS(_, nir, nir_lower_vars_to_explicit_types,
            nir_var_mem_shared + nir_var_function_temp + nir_var_shader_temp + nir_var_uniform +
               nir_var_mem_global + nir_var_mem_generic,
            glsl_get_cl_type_size_align);
   if (!fast)
      if (const char *err = take_globals(nir, k))
         return err;
   optimize(nir, true);
   NIR_PASS(_, nir, nir_lower_memcpy);

   /* Some of the scratch and shared memory may be gone by now. */
   nir->scratch_size = 0;
   nir->info.shared_size = 0;
   nir_remove_dead_variables_options dead = {};
   dead.can_remove_var = can_remove;
   NIR_PASS(_, nir, nir_remove_dead_variables, nir_var_function_temp + nir_var_mem_shared, &dead);
   NIR_PASS(_, nir, nir_lower_vars_to_explicit_types,
            nir_var_function_temp + nir_var_mem_shared + nir_var_mem_generic,
            glsl_get_cl_type_size_align);

   if (global == nir_address_format_64bit_global_32bit_offset)
      NIR_PASS(_, nir, nir_convert_address_format, nir_var_mem_global + nir_var_mem_constant,
               nir_address_format_64bit_global, global);

   /* With flat local and private memory a kernel that uses generic pointers sees all three as plain
    * device addresses.
    */
   const bool flat = d->compute().generic_address_space && cl_nir_uses_generic(nir);
   nir_variable_mode modes = nir_var_mem_global + nir_var_mem_constant;
   if (flat)
      modes = modes + nir_var_mem_shared + nir_var_function_temp + nir_var_mem_generic;
   NIR_PASS(_, nir, nir_lower_explicit_io, modes, global);
   if (flat)
      NIR_PASS(_, nir, cl_nir_lower_flat_shared);
   NIR_PASS(_, nir, cl_nir_lower_intrinsics, &loc);
   if (count_clock)
      NIR_PASS(_, nir, cl_nir_lower_shader_clock, loc.clock_counter_loc);
   if (enqueues)
      NIR_PASS(_, nir, cl_nir_lower_device_enqueue, loc.device_enqueue_loc);
   NIR_PASS(_, nir, nir_lower_explicit_io,
            nir_var_mem_shared + nir_var_function_temp + nir_var_uniform, shared);

   if (bits > d->compute().address_bits)
      NIR_PASS(_, nir, nir_narrow_global_addresses);
   if (o->lower_int64_options && !o->late_lower_int64)
      NIR_PASS(_, nir, nir_lower_int64);
   if (o->lower_uniforms_to_ubo)
      NIR_PASS(_, nir, cl_nir_lower_inputs);
   v->input_size = nir->num_uniforms;

   NIR_PASS(_, nir, nir_lower_convert_alu_types, o->lower_convert_alu_types);
   NIR_PASS(_, nir, nir_opt_intrinsics);
   optimize(nir, true);

   /* The places of the variables that are left. Drivers may remove the variables. */
   v->address_bits = bits;
   bool variable_shared = false;
   nir_foreach_variable_with_modes(var, nir, nir_var_uniform + nir_var_image) {
      Slot s = in.slots[var->data.location];
      if (is_opaque(var->type)) {
         add_opaque(var, s, v);
         continue;
      }
      s.offset = var->data.driver_location;
      v->input_size = std::max<unsigned>(v->input_size, s.offset + glsl_get_cl_size(var->type));
      v->slots.push_back(s);
      if (s.kind == Slot::arg) {
         KernelArg &a = k->args[s.index];
         a.dead = false;
         variable_shared |= a.kind == ArgKind::local;
      }
   }
   nir->info.cs.has_variable_shared_mem = variable_shared;

   if (debug().nir) {
      fprintf(stderr, "=== %s variant before the driver ===\n", fast ? "fast" : "general");
      nir_print_shader(nir, stderr);
   }
   if (d->screen->finalize_nir)
      d->screen->finalize_nir(d->screen, nir, true);
   NIR_PASS(_, nir, nir_opt_dce);
   nir_sweep(nir);
   return nullptr;
}

/* --- cache ---------------------------------------------------------------------------------- */

static void
write_links(blob *b, const std::vector<PointerLink> &links)
{
   blob_write_uint32(b, links.size());
   for (const PointerLink &l : links) {
      blob_write_uint32(b, l.at);
      blob_write_uint32(b, l.target);
      blob_write_uint32(b, l.in_constants);
   }
}

static void
read_links(blob_reader *b, std::vector<PointerLink> *links)
{
   for (uint32_t n = blob_read_uint32(b); n && !b->overrun; n--) {
      PointerLink l;
      l.at = blob_read_uint32(b);
      l.target = blob_read_uint32(b);
      l.in_constants = blob_read_uint32(b);
      links->push_back(l);
   }
}

static void
write_code(blob *b, const KernelCode &k)
{
   blob_write_uint32(b, k.globals_data.size());
   blob_write_bytes(b, k.globals_data.data(), k.globals_data.size());
   write_links(b, k.globals_links);
   write_links(b, k.constant_links);
   blob_write_uint32(b, k.args.size());
   for (const KernelArg &a : k.args) {
      blob_write_string(b, a.name.c_str());
      blob_write_string(b, a.type_name.c_str());
      blob_write_uint32(b, (uint32_t)a.kind);
      blob_write_uint32(b, a.size);
      blob_write_uint32(b, a.type_qualifier);
      blob_write_uint32(b, a.access_qualifier);
      blob_write_uint32(b, a.dead);
   }
   blob_write_uint32(b, k.has_fast);
   for (int i = 0; i < 1 + k.has_fast; i++) {
      const Variant &v = k.v[i];
      blob_write_uint32(b, v.input_size);
      blob_write_uint32(b, v.address_bits);
      blob_write_uint32(b, v.slots.size());
      for (const Slot &s : v.slots) {
         blob_write_uint32(b, s.kind);
         blob_write_uint32(b, s.index);
         blob_write_uint32(b, s.offset);
      }
      blob_write_uint32(b, v.textures.size());
      for (uint16_t t : v.textures)
         blob_write_uint32(b, t);
      blob_write_uint32(b, v.images.size());
      for (const ImageUse &u : v.images)
         blob_write_uint32(b, u.arg | (uint32_t)u.level << 16);
      blob_write_uint32(b, v.samplers.size());
      for (const SamplerUse &u : v.samplers) {
         blob_write_uint32(b, u.arg);
         blob_write_bytes(b, &u.mode, sizeof(u.mode));
      }
      nir_serialize(b, v.nir, false);
   }
}

/* false: the entry is damaged, compile again. */
static bool
read_code(blob_reader *b, KernelCode *k)
{
   const uint32_t globals = blob_read_uint32(b);
   if (const auto *data = static_cast<const char *>(blob_read_bytes(b, globals)))
      k->globals_data.assign(data, data + globals);
   read_links(b, &k->globals_links);
   read_links(b, &k->constant_links);
   const uint32_t num_args = blob_read_uint32(b);
   for (uint32_t i = 0; i < num_args && !b->overrun; i++) {
      KernelArg a;
      const char *name = blob_read_string(b), *type = blob_read_string(b);
      if (!name || !type)
         return false;
      a.name = name;
      a.type_name = type;
      a.kind = (ArgKind)blob_read_uint32(b);
      a.size = blob_read_uint32(b);
      a.type_qualifier = blob_read_uint32(b);
      a.access_qualifier = blob_read_uint32(b);
      a.dead = blob_read_uint32(b);
      k->args.push_back(std::move(a));
   }
   k->has_fast = blob_read_uint32(b);
   for (int i = 0; i < 1 + k->has_fast && !b->overrun; i++) {
      Variant &v = k->v[i];
      v.input_size = blob_read_uint32(b);
      v.address_bits = blob_read_uint32(b);
      const uint32_t n = blob_read_uint32(b);
      for (uint32_t j = 0; j < n && !b->overrun; j++) {
         Slot s;
         s.kind = (Slot::Kind)blob_read_uint32(b);
         s.index = blob_read_uint32(b);
         s.offset = blob_read_uint32(b);
         v.slots.push_back(s);
      }
      for (uint32_t j = blob_read_uint32(b); j && !b->overrun; j--)
         v.textures.push_back(blob_read_uint32(b));
      for (uint32_t j = blob_read_uint32(b); j && !b->overrun; j--) {
         const uint32_t u = blob_read_uint32(b);
         v.images.push_back({(uint16_t)u, (uint8_t)(u >> 16)});
      }
      for (uint32_t j = blob_read_uint32(b); j && !b->overrun; j--) {
         SamplerUse u;
         u.arg = blob_read_uint32(b);
         blob_copy_bytes(b, &u.mode, sizeof(u.mode));
         v.samplers.push_back(u);
      }
      if (!b->overrun)
         v.nir = nir_deserialize(nullptr, nir_options(k->device), b);
   }
   return !b->overrun;
}

/* --- kernels -------------------------------------------------------------------------------- */

static std::string
attributes(const clc_kernel_info &i)
{
   std::string s;
   auto add = [&](const std::string &a) { s += (s.empty() ? "" : ",") + a; };
   auto sizes = [](const char *name, const unsigned *v) {
      return std::string(name) + "(" + std::to_string(v[0]) + "," + std::to_string(v[1]) + "," +
             std::to_string(v[2]) + ")";
   };
   static const char *const types[] = {"uchar", "ushort", "uint", "ulong", "half", "float", "double"};
   const unsigned n = i.vec_hint_size;
   if (((n && n <= 4) || n == 8 || n == 16) && (unsigned)i.vec_hint_type < ARRAY_SIZE(types))
      add(std::string("vec_type_hint(") + types[i.vec_hint_type] + std::to_string(n) + ")");
   if (i.local_size[0] || i.local_size[1] || i.local_size[2])
      add(sizes("reqd_work_group_size", i.local_size));
   if (i.local_size_hint[0] || i.local_size_hint[1] || i.local_size_hint[2])
      add(sizes("work_group_size_hint", i.local_size_hint));
   return s;
}

/* The parts of a variant that belong to the device. */
static const char *
finish(KernelCode *k, Variant *v)
{
   Device *d = k->device;
   nir_shader *nir = v->nir;
   v->shared_size = nir->info.shared_size;

   if (const unsigned n = nir->constant_data_size) {
      v->constants =
         pipe_buffer_create(d->screen, PIPE_BIND_GLOBAL, PIPE_USAGE_IMMUTABLE, n);
      if (!v->constants)
         return "constant buffer allocation failed";
      const auto *data = static_cast<const char *>(nir->constant_data);
      if (const char *err = upload_linked(d, v->constants, {data, data + n}, k->constant_links,
                                          k->globals, v->constants, v->address_bits))
         return err;
   }

   if (nir->printf_info) {
      v->printf = nir->printf_info;
      v->printf_count = nir->printf_info_count;
      ralloc_steal(nullptr, v->printf);
      for (unsigned i = 0; i < v->printf_count; i++) {
         ralloc_steal(v->printf, v->printf[i].arg_sizes);
         ralloc_steal(v->printf, v->printf[i].strings);
      }
      nir->printf_info = nullptr;
      nir->printf_info_count = 0;
   }

   if (d->caps().shareable_shaders) {
      std::lock_guard<std::mutex> l(d->helper_m);
      v->cso = variant_cso(d->helper, *v);
      if (!v->cso)
         return "the driver refused the kernel";
      ralloc_free(v->nir);
      v->nir = nullptr;
   }
   return nullptr;
}

static const char *
translate(Device *d, const Spirv &s, const clc_kernel_info &info, unsigned bits,
          const nir_shader *lib, KernelCode *k)
{
   spirv_capabilities caps;
   spirv_to_nir_options o = spirv_options(d, bits, &caps);
   o.clc_shader = lib;
   if (debug().program)
      o.debug.func = vtn_message;
   nir_shader *nir =
      spirv_to_nir(static_cast<const uint32_t *>(s.bin.data), s.bin.size / 4, nullptr,
                   MESA_SHADER_KERNEL, info.name, &o, nir_options(d));
   if (!nir)
      return "spirv_to_nir failed";
   if (debug().nir)
      nir_print_shader(nir, stderr);

   const char *err = link_and_clean(d, nir, lib);
   if (!err)
      err = unsupported(d, nir);
   if (!err)
      err = read_args(info, nir, &k->args);
   std::vector<Slot> places;
   if (!err)
      err = prepare(d, nir, k->args.size(), &places);
   if (err) {
      ralloc_free(nir);
      return err;
   }

   const uint16_t *hint = nir->info.cs.workgroup_size_hint;
   k->has_fast =
      !debug().no_variants &&
      (BITSET_TEST(nir->info.system_values_read, SYSTEM_VALUE_GLOBAL_INVOCATION_ID) ||
       (nir->info.workgroup_size_variable && (hint[0] || hint[1] || hint[2])));
   nir_shader *copy = k->has_fast ? nir_shader_clone(nullptr, nir) : nullptr;
   err = lower(d, nir, false, places, k);
   if (err)
      ralloc_free(copy);
   else if (copy)
      err = lower(d, copy, true, places, k);
   return err;
}

static const char *
compile_kernel(Device *d, const Spirv &s, const clc_kernel_info &info, pipe_resource **globals,
               KernelCode **out)
{
   const unsigned bits = s.address_bits ? s.address_bits : d->compute().address_bits;
   const nir_shader *lib = libclc(d, bits);
   if (!lib)
      return "libclc for the module's address width not found";

   auto k = Ref<KernelCode>::adopt(new KernelCode(d));
   k->name = info.name;
   k->attributes = attributes(info);
   std::copy(info.local_size_hint, info.local_size_hint + 3, k->group_hint);

   disk_cache *cache =
      d->screen->get_disk_shader_cache ? d->screen->get_disk_shader_cache(d->screen) : nullptr;
   cache_key key;
   bool hit = false;
   if (cache) {
      std::string id(CACHE_TAG, sizeof(CACHE_TAG));
      id += (char)debug().no_variants;
      id.append(reinterpret_cast<const char *>(lib->info.source_blake3),
                sizeof(lib->info.source_blake3));
      id.append(k->name.c_str(), k->name.size() + 1);
      id.append(static_cast<const char *>(s.bin.data), s.bin.size);
      disk_cache_compute_key(cache, id.data(), id.size(), key);

      size_t size;
      if (void *data = disk_cache_get(cache, key, &size)) {
         blob_reader b;
         blob_reader_init(&b, data, size);
         hit = read_code(&b, k.get());
         free(data);
         if (!hit) {
            for (Variant &v : k->v) {
               variant_free(&v);
               v = Variant();
            }
            k->args.clear();
            k->globals_data.clear();
            k->globals_links.clear();
            k->constant_links.clear();
            k->has_fast = false;
         }
      }
   }
   if (!hit) {
      if (const char *err = translate(d, s, info, bits, lib, k.get()))
         return err;
      if (cache) {
         blob b;
         blob_init(&b);
         write_code(&b, *k);
         if (!b.out_of_memory)
            disk_cache_put(cache, key, b.data, b.size, nullptr);
         blob_finish(&b);
      }
   }

   const shader_info &i = k->v[KernelCode::any].nir->info;
   std::copy(i.workgroup_size, i.workgroup_size + 3, k->group_size);
   k->subgroup_size = i.api_subgroup_size;
   k->num_subgroups = i.num_subgroups;
   if (const char *err = globals_attach(k.get(), globals))
      return err;
   for (int n = 0; n < 1 + k->has_fast; n++)
      if (const char *err = finish(k.get(), &k->v[n]))
         return err;
   *out = ref(k.get());
   return nullptr;
}

const char *
compile_kernels(Device *d, DeviceBuild *b)
{
   const Spirv &s = *b->spirv;
   pipe_resource *globals = nullptr; /* the kernels keep it */
   const char *err = nullptr;
   for (unsigned i = 0; !err && s.parsed && i < s.info.num_kernels; i++) {
      KernelCode *k = nullptr;
      err = compile_kernel(d, s, s.info.kernels[i], &globals, &k);
      if (!err) {
         b->globals_size = std::max(b->globals_size, k->globals_data.size());
         b->kernels.push_back(Ref<KernelCode>::adopt(k));
      }
   }
   pipe_resource_reference(&globals, nullptr);
   return err;
}
