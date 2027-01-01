/*
 * Copyright © 2020 Intel Corporation
 * SPDX-License-Identifier: MIT
 *
 * libclc as NIR: from inside of this library or from a file, and from the disk cache if it was there
 * before.
 */
#include "nir.h"
#include "nir_builder.h"
#include "nir_clc_helpers.h"
#include "nir_serialize.h"
#include "nir_spirv.h"
#include "spirv_info.h"
#include "util/mesa-blake3.h"

#ifdef DYNAMIC_LIBCLC_PATH
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef HAVE_STATIC_LIBCLC_ZSTD
#include <zstd.h>
#endif
#ifdef HAVE_STATIC_LIBCLC_SPIRV
#include "spirv-mesa3d-.spv.h"
#endif
#ifdef HAVE_STATIC_LIBCLC_SPIRV64
#include "spirv64-mesa3d-.spv.h"
#endif

/* SPIR-V in memory. Inside of this library it can be packed. */
struct words {
   const void *data;
   size_t size;
   bool from_file;
};

static struct words
from_inside(unsigned bits)
{
#ifdef HAVE_STATIC_LIBCLC_SPIRV
   if (bits == 32)
      return (struct words){libclc_spirv_mesa3d_spv, sizeof(libclc_spirv_mesa3d_spv)};
#endif
#ifdef HAVE_STATIC_LIBCLC_SPIRV64
   if (bits == 64)
      return (struct words){libclc_spirv64_mesa3d_spv, sizeof(libclc_spirv64_mesa3d_spv)};
#endif
   return (struct words){0};
}

static struct words
from_file(unsigned bits)
{
#ifdef DYNAMIC_LIBCLC_PATH
   static const char *const paths[][2] = {
      {DYNAMIC_LIBCLC_PATH "spirv-mesa3d-.spv", DYNAMIC_LIBCLC_PATH "spirv32-unknown-unknown/libclc.spv"},
      {DYNAMIC_LIBCLC_PATH "spirv64-mesa3d-.spv", DYNAMIC_LIBCLC_PATH "spirv64-unknown-unknown/libclc.spv"},
   };
   for (unsigned i = 0; i < 2; i++) {
      const int fd = open(paths[bits == 64][i], O_RDONLY | O_CLOEXEC);
      if (fd < 0)
         continue;
      struct stat s;
      void *map = MAP_FAILED;
      if (!fstat(fd, &s) && s.st_size > 0 && s.st_size % 4 == 0)
         map = mmap(NULL, s.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
      close(fd);
      if (map != MAP_FAILED)
         return (struct words){map, s.st_size, true};
      fprintf(stderr, "%s cannot be read as SPIR-V\n", paths[bits == 64][i]);
   }
#endif
   return (struct words){0};
}

static struct words
find(unsigned bits)
{
   assert(bits == 32 || bits == 64);
   const struct words w = from_inside(bits);
   return w.data ? w : from_file(bits);
}

static void
let_go(struct words w)
{
#ifdef DYNAMIC_LIBCLC_PATH
   if (w.from_file)
      munmap((void *)w.data, w.size);
#endif
}

bool
nir_can_find_libclc(unsigned bits)
{
   const struct words w = find(bits);
   let_go(w);
   return w.data;
}

static nir_shader *
translate(struct words w, const struct spirv_to_nir_options *options, const nir_shader_compiler_options *nir_options)
{
   void *unpacked = NULL;
#ifdef HAVE_STATIC_LIBCLC_ZSTD
   if (!w.from_file) {
      /* The array has some bytes behind the frame. */
      const size_t frame = ZSTD_findFrameCompressedSize(w.data, w.size);
      const unsigned long long size = ZSTD_getFrameContentSize(w.data, w.size);
      if (ZSTD_isError(frame) || size >= ZSTD_CONTENTSIZE_ERROR || !(unpacked = malloc(size)) ||
          ZSTD_decompress(unpacked, size, w.data, frame) != size) {
         fprintf(stderr, "libclc cannot be unpacked\n");
         free(unpacked);
         return NULL;
      }
      w.data = unpacked;
      w.size = size;
   }
#endif
   struct spirv_to_nir_options library = *options;
   library.create_library = true;
   nir_shader *nir = spirv_to_nir(w.data, w.size / 4, NULL, MESA_SHADER_KERNEL, NULL, &library, nir_options);
   free(unpacked);
   return nir;
}

/* libclc has no generic pointers for a number of functions, frexp for instance. What works on global
 * memory works on generic memory, so make a copy of those. A function with two pointers gets its copy
 * in steps: the loop meets the copies too.
 */
static bool
add_generic_variants(nir_shader *shader)
{
   bool progress = false;
   nir_foreach_function(func, shader) {
      const char *space = func->name ? strstr(func->name, "U3AS1") : NULL;
      if (!space || !func->impl || strstr(func->name, "async_work_group_strided_copy"))
         continue;
      char *name = ralloc_strdup(shader, func->name);
      name[space - func->name + 4] = '4';
      if (nir_shader_get_function_for_name(shader, name))
         continue;

      nir_function *copy = nir_function_create(shader, name);
      copy->num_params = func->num_params;
      copy->params = ralloc_array(shader, nir_parameter, func->num_params);
      typed_memcpy(copy->params, func->params, func->num_params);
      nir_function_set_impl(copy, nir_function_impl_clone(shader, func->impl));
      nir_foreach_block(block, copy->impl) {
         nir_foreach_instr(instr, block) {
            if (instr->type == nir_instr_type_deref) {
               nir_deref_instr *deref = nir_instr_as_deref(instr);
               if (deref->modes == nir_var_mem_global) {
                  assert(deref->deref_type != nir_deref_type_var);
                  deref->modes = nir_var_mem_generic;
               }
            }
         }
      }
      nir_progress(true, copy->impl, nir_metadata_none);
      progress = true;
   }
   nir_foreach_function_impl(impl, shader) {
      if (impl->valid_metadata & nir_metadata_not_properly_reset)
         nir_no_progress(impl);
   }
   return progress;
}

static bool
mark_exact(UNUSED nir_builder *b, nir_alu_instr *alu, UNUSED void *data)
{
   alu->fp_math_ctrl |= nir_op_valid_fp_math_ctrl(alu->op, nir_fp_exact);
   return true;
}

/* nir_inline_libclc() takes the functions as they are, so they must have no initializers and no early
 * returns. And libclc reaches the precision of OpenCL only if nobody rearranges its arithmetic, which
 * its SPIR-V does not say. The kernel's own arithmetic is not touched by this.
 */
static void
prepare(nir_shader *nir, bool optimize)
{
   nir->info.internal = true;
   NIR_PASS(_, nir, nir_lower_variable_initializers, nir_var_function_temp);
   NIR_PASS(_, nir, nir_lower_returns);
   NIR_PASS(_, nir, add_generic_variants);
   NIR_PASS(_, nir, nir_shader_alu_pass, mark_exact, nir_metadata_all, NULL);

   /* Only what is right for every driver. A higher limit for selects gains less than 5 %. */
   const nir_opt_peephole_select_options select = {.limit = 0};
   for (bool progress = optimize; progress;) {
      progress = false;
      NIR_PASS(progress, nir, nir_opt_copy_prop_vars);
      NIR_PASS(progress, nir, nir_lower_var_copies);
      NIR_PASS(progress, nir, nir_lower_vars_to_ssa);
      NIR_PASS(progress, nir, nir_opt_copy_prop);
      NIR_PASS(progress, nir, nir_opt_remove_phis);
      NIR_PASS(progress, nir, nir_opt_dce);
      NIR_PASS(progress, nir, nir_opt_if, false);
      NIR_PASS(progress, nir, nir_opt_dead_cf);
      NIR_PASS(progress, nir, nir_opt_cse);
      NIR_PASS(progress, nir, nir_opt_peephole_select, &select);
      NIR_PASS(progress, nir, nir_opt_algebraic);
      NIR_PASS(progress, nir, nir_opt_constant_folding);
      NIR_PASS(progress, nir, nir_opt_undef);
      NIR_PASS(progress, nir, nir_opt_deref);
   }
   if (optimize)
      nir_sweep(nir);
}

/* What is inside of this library is as old as the library, whose build the cache knows already. The
 * options of the driver belong to its cache too.
 */
static void
compute_key(struct disk_cache *cache, struct words w, const struct spirv_to_nir_options *o, bool optimize, cache_key key)
{
   struct {
      char name[16];
      uint32_t optimize, float_controls, formats[4];
      blake3_hash file, capabilities;
   } id = {"libclc", optimize, o->float_controls_execution_mode,
           {o->global_addr_format, o->constant_addr_format, o->shared_addr_format, o->temp_addr_format}};
   if (o->capabilities)
      _mesa_blake3_compute(o->capabilities, sizeof(*o->capabilities), id.capabilities);
   if (w.from_file)
      _mesa_blake3_compute(w.data, w.size, id.file);
   disk_cache_compute_key(cache, &id, sizeof(id), key);
}

nir_shader *
nir_load_libclc_shader(unsigned bits, struct disk_cache *cache, const struct spirv_to_nir_options *spirv_options,
                       const nir_shader_compiler_options *nir_options, bool optimize)
{
   assert(bits == nir_address_format_bit_size(spirv_options->global_addr_format));
   const struct words w = find(bits);
   if (!w.data)
      return NULL;

   nir_shader *nir = NULL;
   cache_key key;
   if (cache) {
      compute_key(cache, w, spirv_options, optimize, key);
      size_t size;
      void *kept = disk_cache_get(cache, key, &size);
      if (kept) {
         struct blob_reader blob;
         blob_reader_init(&blob, kept, size);
         nir = nir_deserialize(NULL, nir_options, &blob);
         free(kept);
      }
   }
   if (!nir && (nir = translate(w, spirv_options, nir_options))) {
      nir_validate_shader(nir, "after libclc was read");
      prepare(nir, optimize);
      if (cache) {
         struct blob blob;
         blob_init(&blob);
         nir_serialize(&blob, nir, false);
         if (!blob.out_of_memory)
            disk_cache_put(cache, key, blob.data, blob.size, NULL);
         blob_finish(&blob);
      }
   }
   let_go(w);
   return nir;
}
