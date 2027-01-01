/*
 * Copyright 2020 Red Hat.
 * Copyright 2026 NXP
 * SPDX-License-Identifier: MIT
 *
 * Devices: limits, version, extensions. Ported from rusticl core/device.rs and api/device.rs.
 */
#include "core.h"

#include <algorithm>
#include <climits>
#include <cstdlib>

#include "compiler/clc/clc_helpers.h"
#include "compiler/nir/nir_shader_compiler_options.h"
#include "compiler/spirv/spirv.h"
#include "git_sha1.h"
#include "util/os_time.h"
#include "util/u_inlines.h"

static constexpr cl_version V10 = CL_MAKE_VERSION(1, 0, 0);
static constexpr cl_version V11 = CL_MAKE_VERSION(1, 1, 0);
static constexpr cl_version V12 = CL_MAKE_VERSION(1, 2, 0);
static constexpr cl_version V30 = CL_MAKE_VERSION(3, 0, 0);
static constexpr cl_version V31 = CL_MAKE_VERSION(3, 1, 0);

static cl_name_version
name_version(cl_version v, const char *name)
{
   cl_name_version nv = {};
   nv.version = v;
   strncpy(nv.name, name, sizeof(nv.name) - 1);
   return nv;
}

static std::string
dotted(cl_version v)
{
   return std::to_string(CL_VERSION_MAJOR(v)) + "." + std::to_string(CL_VERSION_MINOR(v));
}

static const nir_shader_compiler_options *
nir_options(const Device *d)
{
   return d->screen->nir_options[MESA_SHADER_COMPUTE];
}

_cl_device_id::_cl_device_id(pipe_screen *s, const char *driver_name, bool sw, bool is_pci)
   : Obj(TYPE), screen(s), driver(driver_name), software(sw), pci(is_pci)
{
}

_cl_device_id::~_cl_device_id()
{
   libclc_free(this);
   pipe_resource_reference(&clock, nullptr);
   for (pipe_context *c : pool)
      c->destroy(c);
   if (helper)
      helper->destroy(helper);
}

/* --- limits --------------------------------------------------------------------------------- */

uint64_t
_cl_device_id::max_mem_alloc() const
{
   /* Gallium maps buffers with signed 32-bit offsets. */
   return std::min<uint64_t>(compute().max_mem_alloc_size, INT32_MAX);
}

uint64_t
_cl_device_id::global_mem_size() const
{
   if (!screen->query_memory_info)
      return compute().max_global_size;
   pipe_memory_info info = {};
   screen->query_memory_info(screen, &info);
   uint64_t kb = info.total_device_memory;
   if (!kb || caps().uma)
      kb += info.total_staging_memory;
   return kb * 1024;
}

uint64_t
_cl_device_id::const_max_size() const
{
   /* The conformance test for this limit cannot handle more than 64 MiB. */
   return std::min<uint64_t>({1u << 26, max_mem_alloc(), caps().max_shader_buffer_size});
}

size_t
_cl_device_id::param_max_size() const
{
   return std::min(shader().max_const_buffer0_size, 4096u);
}

size_t
_cl_device_id::max_threads_per_block() const
{
   /* Kernels have a variable work-group size unless they ask for one. */
   const unsigned v = compute().max_variable_threads_per_block;
   return v ? std::min(v, compute().max_threads_per_block) : compute().max_threads_per_block;
}

size_t
_cl_device_id::max_block_size(int i) const
{
   return std::min<size_t>(compute().max_block_size[i], max_threads_per_block());
}

size_t
_cl_device_id::base_align() const
{
   /* The size of the largest built-in type, long16 or int16. Sub-buffers are plain offsets, the
    * hardware needs nothing more.
    */
   return caps().int64 ? 128 : 64;
}

bool
_cl_device_id::has_images() const
{
   return have::images && caps().texture_sampler_independent && caps().image_store_formatted &&
          shader().max_sampler_views >= 8 && shader().max_shader_images >= 8 &&
          caps().max_texture_2d_size >= 2048;
}

bool
_cl_device_id::has_fp64() const
{
   return caps().doubles && (debug().fp64 || compute().fp64_conformant);
}

uint64_t
_cl_device_id::timestamp() const
{
   return screen->get_timestamp ? screen->get_timestamp(screen) : os_time_get_nano();
}

/* Clang has the built-in functions since version 19. meson.build knows the version. */
#ifndef CLC_KERNEL_CLOCK
#define CLC_KERNEL_CLOCK 0
#endif

bool
_cl_device_id::has_kernel_clock() const
{
   return have::kernel_clock && CLC_KERNEL_CLOCK && (!clock_emulated() || has_int64_atomics());
}

pipe_resource *
_cl_device_id::clock_counter()
{
   std::lock_guard<std::mutex> l(clock_m);
   if (!clock) {
      const uint64_t zero = 0;
      pipe_resource *r = pipe_buffer_create(screen, PIPE_BIND_GLOBAL, PIPE_USAGE_DEFAULT, sizeof(zero));
      if (r && device_upload(this, r, &zero, sizeof(zero)))
         pipe_resource_reference(&r, nullptr);
      clock = r;
   }
   return clock;
}

/* Must agree with the extensions and features the device reports. */
clc_optional_features
_cl_device_id::compiler_features() const
{
   clc_optional_features f = {};
   f.int64 = caps().int64;
   f.int64_atomics = has_int64_atomics();
   f.fp16 = shader().fp16;
   f.fp64 = has_fp64();
   f.atomic_fp32_add = has_float_atomic_add();
   f.atomic_fp32_minmax = has_float_atomic_minmax();
   f.atomic_order_seq_cst = f.atomic_scope_device = compute().device_memory_model;
   f.generic_address_space = compute().generic_address_space;
   f.extended_bit_ops = true;
   f.integer_dot_product = true;
   f.images = f.images_mipmap = f.images_mipmap_writes = has_images();
   f.images_depth = image_depth;
   f.images_unorm_int_2_101010 = image_101010;
   f.images_read_write = image_read_write;
   f.images_write_3d = image_3d_writes;

   f.pipes = has_pipes();
   f.program_scope_global_variables = has_program_globals();
   f.device_enqueue = has_device_enqueue();
   f.kernel_clock = has_kernel_clock();
   f.kernel_clock_work_group = f.kernel_clock && clock_emulated();

   const unsigned sg = subgroups();
   f.subgroups = f.subgroups_extended_types = sg;
   f.subgroups_ifp = subgroups_progress();
   f.subgroups_ballot = sg & PIPE_SHADER_SUBGROUP_FEATURE_BALLOT;
   f.subgroups_clustered = sg & PIPE_SHADER_SUBGROUP_FEATURE_CLUSTERED;
   f.subgroups_non_uniform_arithmetic = sg & PIPE_SHADER_SUBGROUP_FEATURE_ARITHMETIC;
   f.subgroups_non_uniform_vote = sg & PIPE_SHADER_SUBGROUP_FEATURE_VOTE;
   f.subgroups_shuffle = sg & PIPE_SHADER_SUBGROUP_FEATURE_SHUFFLE;
   f.subgroups_shuffle_relative = sg & PIPE_SHADER_SUBGROUP_FEATURE_SHUFFLE_RELATIVE;
   constexpr unsigned ROTATE =
      PIPE_SHADER_SUBGROUP_FEATURE_ROTATE | PIPE_SHADER_SUBGROUP_FEATURE_ROTATE_CLUSTERED;
   f.subgroups_rotate = (sg & ROTATE) == ROTATE;
   /* Built from sub-group operations and an exchange in local memory (spirv/vtn_workgroup.cpp). */
   f.work_group_collective_functions = f.work_group_uniform_arithmetic = sg;
   return f;
}

unsigned
_cl_device_id::subgroups() const
{
   const auto &cc = compute();
   const unsigned all = caps().shader_subgroup_supported_features, n = util_bitcount(cc.subgroup_sizes);
   /* With several sizes the compiled kernel knows which one a launch gets. */
   const bool known = n == 1 || (n && caps().shareable_shaders && helper->get_compute_state_subgroup_size);
   return have::subgroups && have::compiler && cc.max_subgroups && known &&
                all & PIPE_SHADER_SUBGROUP_FEATURE_BASIC
             ? all
             : 0;
}

/* --- contexts ------------------------------------------------------------------------------- */

pipe_context *
_cl_device_id::context_get(cl_uint prio)
{
   if (prio == CL_QUEUE_PRIORITY_MED_KHR) {
      std::lock_guard<std::mutex> l(pool_m);
      if (!pool.empty()) {
         pipe_context *c = pool.back();
         pool.pop_back();
         return c;
      }
   }
   unsigned flags = PIPE_CONTEXT_COMPUTE_ONLY | PIPE_CONTEXT_NO_LOD_BIAS;
   if (prio == CL_QUEUE_PRIORITY_HIGH_KHR)
      flags |= PIPE_CONTEXT_HIGH_PRIORITY;
   else if (prio == CL_QUEUE_PRIORITY_LOW_KHR)
      flags |= PIPE_CONTEXT_LOW_PRIORITY;
   return screen->context_create(screen, nullptr, flags);
}

/* The queue has been flushed. A context whose GPU was reset is not used again. */
void
_cl_device_id::context_put(pipe_context *c, cl_uint prio)
{
   const bool reset =
      c->get_device_reset_status && c->get_device_reset_status(c) != PIPE_NO_RESET;
   if (prio == CL_QUEUE_PRIORITY_MED_KHR && debug().reuse_context && !reset) {
      std::lock_guard<std::mutex> l(pool_m);
      pool.push_back(c);
      return;
   }
   pipe_fence_handle *fence = nullptr;
   c->flush(c, &fence, 0);
   if (fence) {
      if (!reset)
         screen->fence_finish(screen, nullptr, fence, OS_TIMEOUT_INFINITE);
      screen->fence_reference(screen, &fence, nullptr);
   }
   c->destroy(c);
}

/* --- setup ---------------------------------------------------------------------------------- */

bool
_cl_device_id::init()
{
   if (!caps().compute || !(shader().supported_irs & (1u << PIPE_SHADER_IR_NIR)) ||
       shader().max_const_buffer0_size < 128) /* room for the arguments of a kernel */
      return false;
   if (!screen->fence_finish || !screen->fence_reference || !screen->resource_create)
      return false;

   helper = context_get(CL_QUEUE_PRIORITY_MED_KHR);
   if (!helper)
      return false;

   embedded = is_embedded();
   if (is_custom())
      dev_type = CL_DEVICE_TYPE_CUSTOM;
   else
      dev_type = software ? CL_DEVICE_TYPE_CPU : CL_DEVICE_TYPE_GPU;
   fill_images();
   return true;
}

void
_cl_device_id::init_reports()
{
   fill_extensions();
   fill_version();
}

/* Below the minimum of a normal device. */
bool
_cl_device_id::is_custom() const
{
   const uint64_t need =
      std::max<uint64_t>(std::min<uint64_t>(1u << 30, global_mem_size() / 4), 32u << 20);
   return max_mem_alloc() < need || param_max_size() < 256 ||
          const_max_size() < (embedded ? 1u << 10 : 64u << 10) ||
          compute().max_local_size < (embedded ? 1u << 10 : 16u << 10);
}

bool
_cl_device_id::is_embedded() const
{
   if (has_images() &&
       (shader().max_texture_samplers < 16 || shader().max_sampler_views < 128 ||
        shader().max_shader_images < 64 || caps().max_texture_2d_size < 16384 ||
        caps().max_texture_array_layers < 2048 || caps().max_texel_buffer_elements < 65536))
      return true;
   return !caps().int64;
}

/* SPIRV-Tools can merge linkonce_odr functions since v2025.1. */
static bool
has_linkonce()
{
   int year, minor;
   return sscanf(clc_spirv_tools_version(), "v%4d.%d", &year, &minor) == 2 &&
          (year > 2025 || (year == 2025 && minor >= 1));
}

std::vector<cl_uint>
_cl_device_id::memory_handles() const
{
   std::vector<cl_uint> v;
   if (has_memory_import())
      v.push_back(CL_EXTERNAL_MEMORY_HANDLE_DMA_BUF_KHR);
   if (has_memory_import() && has_opaque_fd())
      v.push_back(CL_EXTERNAL_MEMORY_HANDLE_OPAQUE_FD_KHR);
   return v;
}

std::vector<cl_uint>
_cl_device_id::semaphore_handles() const
{
   std::vector<cl_uint> v;
   if (has_sync_fd())
      v.push_back(CL_SEMAPHORE_HANDLE_SYNC_FD_KHR);
   if (has_opaque_semaphores())
      v.push_back(CL_SEMAPHORE_HANDLE_OPAQUE_FD_KHR);
   return v;
}

void
_cl_device_id::fill_extensions()
{
   constexpr cl_version V20 = CL_MAKE_VERSION(2, 0, 0);
   constexpr cl_version V101 = CL_MAKE_VERSION(1, 0, 1);
   const clc_optional_features f = compiler_features();
   const bool float_atomics = f.atomic_fp32_add || f.atomic_fp32_minmax;
   const bool linkonce = have::compiler && has_linkonce();
   const struct {
      bool on;
      cl_version v;
      const char *name;
   } list[] = {
      {have::compiler, V10, "cl_khr_byte_addressable_store"},
      {true, V10, "cl_khr_create_command_queue"},
      {true, V10, "cl_khr_extended_versioning"},
      {have::compiler, V10, "cl_khr_global_int32_base_atomics"},
      {have::compiler, V10, "cl_khr_global_int32_extended_atomics"},
      {have::compiler, V10, "cl_khr_local_int32_base_atomics"},
      {have::compiler, V10, "cl_khr_local_int32_extended_atomics"},
      {true, V10, "cl_ext_immutable_memory_objects"},
      {have::compiler, V10, "cl_khr_expect_assume"},
      {have::compiler, V10, "cl_khr_extended_bit_ops"},
      {have::compiler, V10, "cl_khr_il_program"},
      {have::compiler, V20, "cl_khr_integer_dot_product"},
      {have::compiler, V10, "cl_khr_spirv_no_integer_wrap_decoration"},
      {have::compiler, V10, "cl_khr_spirv_queries"},
      {have::compiler, V10, "cl_khr_spirv_extended_debug_info"},
      {have::compiler, V10, "cl_khr_suggested_local_work_size"},
      {linkonce, V10, "cl_khr_spirv_linkonce_odr"},
      {have::compiler && f.fp16, V10, "cl_khr_fp16"},
      {have::compiler && f.fp64, V10, "cl_khr_fp64"},
      {have::compiler && embedded && f.int64, V10, "cles_khr_int64"},
      {have::compiler && f.int64_atomics, V10, "cl_khr_int64_base_atomics"},
      {have::compiler && f.int64_atomics, V10, "cl_khr_int64_extended_atomics"},
      {have::compiler && float_atomics, V10, "cl_ext_float_atomics"},
      {f.images, V10, "cl_khr_mipmap_image"},
      {f.images_mipmap_writes, V10, "cl_khr_mipmap_image_writes"},
      {has_image_from_buffer(), V10, "cl_khr_image2d_from_buffer"},
      {f.images_write_3d, V10, "cl_khr_3d_image_writes"},
      {f.images_depth, V10, "cl_khr_depth_images"},
      {image_srgb_writes, V10, "cl_khr_srgb_image_writes"},
      {f.images_unorm_int_2_101010, V10, "cl_ext_image_unorm_int_2_101010"},
      {f.images, CL_MAKE_VERSION(0, 5, 0), "cl_ext_image_requirements_info"},
      {true, V10, "cl_ext_migrate_memobject"},
      {pci, V10, "cl_khr_pci_bus_info"},
      /* Hints may be ignored. Without context priorities every queue has the default one. */
      {true, V10, "cl_khr_throttle_hints"},
      {true, V10, "cl_khr_priority_hints"},
      {has_uuid(), V10, "cl_khr_device_uuid"},
      {f.work_group_uniform_arithmetic, V10, "cl_khr_work_group_uniform_arithmetic"},
      {f.kernel_clock, V10, "cl_khr_kernel_clock"},
      {f.subgroups_ifp, V10, "cl_khr_subgroups"},
      {f.subgroups_extended_types, V10, "cl_khr_subgroup_extended_types"},
      {f.subgroups_ballot, V10, "cl_khr_subgroup_ballot"},
      {f.subgroups_clustered, V10, "cl_khr_subgroup_clustered_reduce"},
      {f.subgroups_non_uniform_arithmetic, V10, "cl_khr_subgroup_non_uniform_arithmetic"},
      {f.subgroups_non_uniform_vote, V10, "cl_khr_subgroup_non_uniform_vote"},
      {f.subgroups_rotate, V10, "cl_khr_subgroup_rotate"},
      {f.subgroups_shuffle, V10, "cl_khr_subgroup_shuffle"},
      {f.subgroups_shuffle_relative, V10, "cl_khr_subgroup_shuffle_relative"},
      {svm != Svm::none, V10, "cl_arm_shared_virtual_memory"},
      {has_buffer_address(), CL_MAKE_VERSION(1, 0, 2), "cl_ext_buffer_device_address"},
      {have::command_buffer, CL_MAKE_VERSION(0, 9, 8), "cl_khr_command_buffer"},
      {have::command_buffer, CL_MAKE_VERSION(0, 9, 5), "cl_khr_command_buffer_mutable_dispatch"},
      {has_semaphores(), V101, "cl_khr_semaphore"},
      {has_sync_fd(), V101, "cl_khr_external_semaphore"},
      {has_sync_fd(), V101, "cl_khr_external_semaphore_sync_fd"},
      {has_opaque_semaphores(), V10, "cl_khr_external_semaphore_opaque_fd"},
      {has_memory_import() && has_sync_fd(), V101, "cl_khr_external_memory"},
      {has_memory_import() && has_sync_fd(), V10, "cl_khr_external_memory_dma_buf"},
      {has_memory_import() && has_opaque_fd(), V10, "cl_khr_external_memory_opaque_fd"},
      {has_memory_import(), CL_MAKE_VERSION(1, 1, 0), "cl_arm_import_memory"},
      {has_gl_sharing(), V10, "cl_khr_gl_sharing"},
      {has_gl_sharing(), V10, "cl_khr_gl_event"},
      {has_gl_sharing(), V10, "cl_khr_egl_event"},
      {has_gl_sharing() && has_images(), V10, "cl_khr_egl_image"},
      {has_memory_import(), CL_MAKE_VERSION(1, 1, 0), "cl_arm_import_memory_dma_buf"},
   };
   for (auto &e : list) {
      if (!e.on)
         continue;
      extensions.push_back(name_version(e.v, e.name));
      if (!extension_str.empty())
         extension_str += ' ';
      extension_str += e.name;
   }
   if (!have::compiler)
      return;

   const struct {
      bool on;
      cl_version v;
      const char *name;
   } features[] = {
      {true, V20, "__opencl_c_integer_dot_product_input_4x8bit"},
      {true, V20, "__opencl_c_integer_dot_product_input_4x8bit_packed"},
      {f.generic_address_space, V10, "__opencl_c_generic_address_space"},
      {f.atomic_order_seq_cst, V10, "__opencl_c_atomic_order_acq_rel"},
      {f.atomic_order_seq_cst, V10, "__opencl_c_atomic_order_seq_cst"},
      {f.atomic_scope_device, V10, "__opencl_c_atomic_scope_device"},
      {f.fp64, V10, "__opencl_c_fp64"},
      {f.int64, V10, "__opencl_c_int64"},
      {f.subgroups, V10, "__opencl_c_subgroups"},
      {f.work_group_collective_functions, V10, "__opencl_c_work_group_collective_functions"},
      {f.program_scope_global_variables, V10, "__opencl_c_program_scope_global_variables"},
      {f.pipes, V10, "__opencl_c_pipes"},
      {f.device_enqueue, V10, "__opencl_c_device_enqueue"},
      {f.kernel_clock, V10, "__opencl_c_kernel_clock_scope_device"},
      {f.kernel_clock, V10, "__opencl_c_kernel_clock_scope_sub_group"},
      {f.kernel_clock_work_group, V10, "__opencl_c_kernel_clock_scope_work_group"},
      {f.images, V10, "__opencl_c_images"},
      {f.images_read_write, V10, "__opencl_c_read_write_images"},
      {f.images_write_3d, V10, "__opencl_c_3d_image_writes"},
      {f.images_unorm_int_2_101010, V10, "__opencl_c_ext_image_unorm_int_2_101010"},
      {f.atomic_fp32_add, V10, "__opencl_c_ext_fp32_global_atomic_add"},
      {f.atomic_fp32_add, V10, "__opencl_c_ext_fp32_local_atomic_add"},
      {f.atomic_fp32_minmax, V10, "__opencl_c_ext_fp32_global_atomic_min_max"},
      {f.atomic_fp32_minmax, V10, "__opencl_c_ext_fp32_local_atomic_min_max"},
   };
   for (auto &e : features)
      if (e.on)
         clc_features.push_back(name_version(e.v, e.name));

   const struct {
      bool on;
      const char *name;
   } spirv[] = {
      {true, "SPV_KHR_non_semantic_info"},
      {true, "SPV_KHR_bit_instructions"},
      {true, "SPV_KHR_expect_assume"},
      {true, "SPV_KHR_float_controls"},
      {true, "SPV_KHR_integer_dot_product"},
      {true, "SPV_KHR_no_integer_wrap_decoration"},
      {linkonce, "SPV_KHR_linkonce_odr"},
      {f.kernel_clock, "SPV_KHR_shader_clock"},
      {f.work_group_uniform_arithmetic, "SPV_KHR_uniform_group_instructions"},
      {f.subgroups_rotate, "SPV_KHR_subgroup_rotate"},
      {f.atomic_fp32_add, "SPV_EXT_shader_atomic_float_add"},
      {f.atomic_fp32_minmax, "SPV_EXT_shader_atomic_float_min_max"},
   };
   for (auto &e : spirv)
      if (e.on)
         spirv_extensions.push_back(e.name);

   const struct {
      bool on;
      SpvCapability cap;
   } caps[] = {
      {true, SpvCapabilityAddresses},
      {true, SpvCapabilityBitInstructions},
      {true, SpvCapabilityDotProduct},
      {true, SpvCapabilityDotProductInput4x8Bit},
      {true, SpvCapabilityDotProductInput4x8BitPacked},
      {true, SpvCapabilityExpectAssumeKHR},
      {true, SpvCapabilityFloat16Buffer},
      {true, SpvCapabilityInt8},
      {true, SpvCapabilityInt16},
      {true, SpvCapabilityLinkage},
      {true, SpvCapabilityKernel},
      {true, SpvCapabilityUniformDecoration},
      {true, SpvCapabilityVector16},
      {f.generic_address_space, SpvCapabilityGenericPointer},
      {f.work_group_uniform_arithmetic, SpvCapabilityGroupUniformArithmeticKHR},
      {f.pipes, SpvCapabilityPipes},
      {f.device_enqueue, SpvCapabilityDeviceEnqueue},
      {f.kernel_clock, SpvCapabilityShaderClockKHR},
      {f.fp16, SpvCapabilityFloat16},
      {f.fp64, SpvCapabilityFloat64},
      {f.int64, SpvCapabilityInt64},
      {f.int64_atomics, SpvCapabilityInt64Atomics},
      {f.atomic_fp32_add, SpvCapabilityAtomicFloat32AddEXT},
      {f.atomic_fp32_minmax, SpvCapabilityAtomicFloat32MinMaxEXT},
      {f.subgroups, SpvCapabilityGroups},
      {f.subgroups, SpvCapabilitySubgroupDispatch},
      {f.subgroups_ballot, SpvCapabilityGroupNonUniformBallot},
      {f.subgroups_clustered, SpvCapabilityGroupNonUniformClustered},
      {f.subgroups_non_uniform_arithmetic, SpvCapabilityGroupNonUniformArithmetic},
      {f.subgroups_non_uniform_vote, SpvCapabilityGroupNonUniform},
      {f.subgroups_non_uniform_vote, SpvCapabilityGroupNonUniformVote},
      {f.subgroups_rotate, SpvCapabilityGroupNonUniformRotateKHR},
      {f.subgroups_shuffle, SpvCapabilityGroupNonUniformShuffle},
      {f.subgroups_shuffle_relative, SpvCapabilityGroupNonUniformShuffleRelative},
      {f.images, SpvCapabilityImage1D},
      {f.images, SpvCapabilityImageBasic},
      {f.images, SpvCapabilityImageBuffer},
      {f.images, SpvCapabilityLiteralSampler},
      {f.images, SpvCapabilitySampled1D},
      {f.images, SpvCapabilitySampledBuffer},
      {f.images_read_write, SpvCapabilityImageReadWrite},
   };
   for (auto &e : caps)
      if (e.on)
         spirv_caps.push_back(e.cap);
}

void
_cl_device_id::fill_version()
{
   auto has = [&](const char *name) {
      return std::any_of(extensions.begin(), extensions.end(),
                         [&](const cl_name_version &e) { return !strcmp(e.name, name); });
   };

   version = V31;
   if (!has("cl_khr_subgroup_shuffle") || !has("cl_khr_subgroup_shuffle_relative") ||
       !has("cl_khr_subgroup_rotate") || !has("cl_khr_device_uuid"))
      version = V30;
   if (has_images() && embedded) {
      bool layers = true;
      for (cl_channel_type t : {CL_UNORM_INT8, CL_UNORM_INT16, CL_SIGNED_INT8, CL_SIGNED_INT16,
                                CL_SIGNED_INT32, CL_UNSIGNED_INT8, CL_UNSIGNED_INT16,
                                CL_UNSIGNED_INT32, CL_HALF_FLOAT, CL_FLOAT})
         layers &= can_image({CL_RGBA, t}, CL_MEM_OBJECT_IMAGE2D_ARRAY, CL_MEM_WRITE_ONLY);
      if (max_image_3d() < 2048 || !layers)
         version = V12;
   }
   if (has_images() &&
       (caps().max_texture_array_layers < 256 || caps().max_texel_buffer_elements < 2048))
      version = V11;
   if (!has("cl_khr_byte_addressable_store") || !has("cl_khr_global_int32_base_atomics") ||
       !has("cl_khr_global_int32_extended_atomics") || !has("cl_khr_local_int32_base_atomics") ||
       !has("cl_khr_local_int32_extended_atomics"))
      version = V10;
   if (!embedded && (param_max_size() < 1024 || compute().max_local_size < 32 * 1024))
      version = V10;

   for (cl_version v : {V31, V30, V12, V11, V10})
      if (have::compiler && v <= version)
         clc_versions.push_back(name_version(v, "OpenCL C"));
   clc_version = std::min(V12, version);
   version_str = "OpenCL " + dotted(version) + " ";
   clc_version_str = "OpenCL C " + dotted(clc_version) + " ";
}

/* --- clGetDeviceInfo ------------------------------------------------------------------------ */

static cl_int
uuid_info(const Info &out, pipe_screen *s, void (*get)(pipe_screen *, char *), size_t size)
{
   char id[PIPE_UUID_SIZE] = {};
   static_assert(PIPE_UUID_SIZE == CL_UUID_SIZE_KHR && PIPE_LUID_SIZE <= PIPE_UUID_SIZE, "");
   if (get)
      get(s, id);
   return out.array(id, size);
}

cl_int CL_API_CALL
clGetDeviceInfo(cl_device_id d, cl_device_info name, size_t size, void *value, size_t *size_ret)
{
   const Info out{size, value, size_ret};
   if (!valid(d))
      return CL_INVALID_DEVICE;

   const pipe_caps &caps = d->caps();
   const pipe_compute_caps &cc = d->compute();
   const pipe_shader_caps &sc = d->shader();
   const nir_shader_compiler_options *nir = nir_options(d);
   const bool images = d->has_images();

   switch (name) {
   case CL_DEVICE_TYPE:
      return out.put(d->dev_type); /* never CL_DEVICE_TYPE_DEFAULT */
   case CL_DEVICE_VENDOR_ID:
      return out.put<cl_uint>(caps.vendor_id == 0xffffffff ? 0 : caps.vendor_id);
   case CL_DEVICE_MAX_COMPUTE_UNITS:
      return out.put<cl_uint>(cc.max_compute_units);
   case CL_DEVICE_MAX_WORK_ITEM_DIMENSIONS:
      return out.put<cl_uint>(3);
   case CL_DEVICE_MAX_WORK_GROUP_SIZE:
      return out.put<size_t>(d->max_threads_per_block());
   case CL_DEVICE_MAX_WORK_ITEM_SIZES: {
      size_t v[3];
      for (int i = 0; i < 3; i++)
         v[i] = d->max_block_size(i);
      return out.array(v, 3);
   }
   case CL_DEVICE_PREFERRED_VECTOR_WIDTH_CHAR:
   case CL_DEVICE_PREFERRED_VECTOR_WIDTH_SHORT:
   case CL_DEVICE_PREFERRED_VECTOR_WIDTH_INT:
   case CL_DEVICE_PREFERRED_VECTOR_WIDTH_FLOAT:
   case CL_DEVICE_NATIVE_VECTOR_WIDTH_CHAR:
   case CL_DEVICE_NATIVE_VECTOR_WIDTH_SHORT:
   case CL_DEVICE_NATIVE_VECTOR_WIDTH_INT:
   case CL_DEVICE_NATIVE_VECTOR_WIDTH_FLOAT:
      return out.put<cl_uint>(1);
   case CL_DEVICE_PREFERRED_VECTOR_WIDTH_LONG:
   case CL_DEVICE_NATIVE_VECTOR_WIDTH_LONG:
      return out.put<cl_uint>(caps.int64);
   case CL_DEVICE_PREFERRED_VECTOR_WIDTH_DOUBLE:
   case CL_DEVICE_NATIVE_VECTOR_WIDTH_DOUBLE:
      return out.put<cl_uint>(d->has_fp64());
   case CL_DEVICE_PREFERRED_VECTOR_WIDTH_HALF:
   case CL_DEVICE_NATIVE_VECTOR_WIDTH_HALF:
      return out.put<cl_uint>(sc.fp16);
   case CL_DEVICE_MAX_CLOCK_FREQUENCY:
      return out.put<cl_uint>(cc.max_clock_frequency);
   case CL_DEVICE_ADDRESS_BITS:
      return out.put<cl_uint>(cc.address_bits);
   case CL_DEVICE_MAX_MEM_ALLOC_SIZE:
      return out.put<cl_ulong>(d->max_mem_alloc());
   case CL_DEVICE_GLOBAL_MEM_SIZE:
      return out.put<cl_ulong>(d->global_mem_size());
   case CL_DEVICE_GLOBAL_MEM_CACHE_TYPE:
      return out.put<cl_device_mem_cache_type>(CL_NONE);
   case CL_DEVICE_GLOBAL_MEM_CACHE_SIZE:
      return out.put<cl_ulong>(0);
   case CL_DEVICE_GLOBAL_MEM_CACHELINE_SIZE:
      return out.put<cl_uint>(0);
   case CL_DEVICE_LOCAL_MEM_TYPE:
      return out.put<cl_device_local_mem_type>(CL_GLOBAL);
   case CL_DEVICE_LOCAL_MEM_SIZE:
      return out.put<cl_ulong>(cc.max_local_size);
   case CL_DEVICE_MAX_CONSTANT_BUFFER_SIZE:
      return out.put<cl_ulong>(d->const_max_size());
   case CL_DEVICE_MAX_CONSTANT_ARGS:
      return out.put<cl_uint>(sc.max_const_buffers);
   case CL_DEVICE_MAX_PARAMETER_SIZE:
      return out.put<size_t>(d->param_max_size());
   case CL_DEVICE_MEM_BASE_ADDR_ALIGN:
      return out.put<cl_uint>(d->base_align() * 8);
   case CL_DEVICE_MIN_DATA_TYPE_ALIGN_SIZE:
      return out.put<cl_uint>(sizeof(cl_ulong16));

   case CL_DEVICE_IMAGE_SUPPORT:
      return out.flag(images);
   case CL_DEVICE_MAX_READ_IMAGE_ARGS:
      return out.put<cl_uint>(images ? sc.max_sampler_views : 0);
   case CL_DEVICE_MAX_WRITE_IMAGE_ARGS:
      return out.put<cl_uint>(images ? sc.max_shader_images : 0);
   case CL_DEVICE_MAX_READ_WRITE_IMAGE_ARGS:
      return out.put<cl_uint>(d->image_read_write ? sc.max_shader_images : 0);
   case CL_DEVICE_MAX_SAMPLERS:
      return out.put<cl_uint>(sc.max_texture_samplers);
   case CL_DEVICE_IMAGE2D_MAX_WIDTH:
   case CL_DEVICE_IMAGE2D_MAX_HEIGHT:
      return out.put<size_t>(images ? caps.max_texture_2d_size : 0);
   case CL_DEVICE_IMAGE3D_MAX_WIDTH:
   case CL_DEVICE_IMAGE3D_MAX_HEIGHT:
   case CL_DEVICE_IMAGE3D_MAX_DEPTH:
      return out.put<size_t>(images ? d->max_image_3d() : 0);
   case CL_DEVICE_IMAGE_MAX_BUFFER_SIZE:
      return out.put<size_t>(images ? d->max_image_buffer() : 0);
   case CL_DEVICE_IMAGE_MAX_ARRAY_SIZE:
      return out.put<size_t>(images ? caps.max_texture_array_layers : 0);
   case CL_DEVICE_IMAGE_PITCH_ALIGNMENT:
      return out.put<cl_uint>(images ? caps.linear_image_pitch_alignment : 0);
   case CL_DEVICE_IMAGE_BASE_ADDRESS_ALIGNMENT:
      return out.put<cl_uint>(images ? caps.linear_image_base_address_alignment : 0);

   case CL_DEVICE_SINGLE_FP_CONFIG: {
      cl_device_fp_config f = CL_FP_ROUND_TO_NEAREST | CL_FP_INF_NAN;
      if (sc.fp32_denorms)
         f |= CL_FP_DENORM;
      if (nir && nir->float_mul_add32 & nir_float_muladd_support_has_ffma)
         f |= CL_FP_FMA;
      return out.put(f);
   }
   case CL_DEVICE_DOUBLE_FP_CONFIG: {
      cl_device_fp_config f = 0;
      if (d->has_fp64()) {
         f = CL_FP_FMA | CL_FP_ROUND_TO_NEAREST | CL_FP_ROUND_TO_ZERO | CL_FP_ROUND_TO_INF |
             CL_FP_INF_NAN | CL_FP_DENORM;
         if (nir && nir->lower_doubles_options & nir_lower_fp64_full_software)
            f |= CL_FP_SOFT_FLOAT;
      }
      return out.put(f);
   }

   case CL_DEVICE_HOST_UNIFIED_MEMORY:
      return out.flag(caps.uma);
   case CL_DEVICE_PROFILING_TIMER_RESOLUTION:
      return out.put<size_t>(caps.timer_resolution);
   case CL_DEVICE_ENDIAN_LITTLE:
      return out.flag(caps.endianness == PIPE_ENDIAN_LITTLE);
   case CL_DEVICE_AVAILABLE:
   case CL_DEVICE_PREFERRED_INTEROP_USER_SYNC:
      return out.flag(true);
   case CL_DEVICE_ERROR_CORRECTION_SUPPORT:
      return out.flag(false);

   case CL_DEVICE_PIPE_SUPPORT:
      return out.flag(d->has_pipes());
   case CL_DEVICE_MAX_PIPE_ARGS:
      return out.put<cl_uint>(d->has_pipes() ? 16 : 0);
   case CL_DEVICE_PIPE_MAX_ACTIVE_RESERVATIONS:
      return out.put<cl_uint>(d->has_pipes() ? 1 : 0);
   case CL_DEVICE_PIPE_MAX_PACKET_SIZE:
      return out.put<cl_uint>(d->has_pipes() ? PIPE_MAX_PACKET : 0);
   case CL_DEVICE_MAX_GLOBAL_VARIABLE_SIZE:
   case CL_DEVICE_GLOBAL_VARIABLE_PREFERRED_TOTAL_SIZE:
      return out.put<size_t>(d->has_program_globals() ? MAX_GLOBALS_SIZE : 0);
   case CL_DEVICE_DEVICE_ENQUEUE_CAPABILITIES:
      return out.put<cl_device_device_enqueue_capabilities>(
         d->has_device_enqueue() ? CL_DEVICE_QUEUE_SUPPORTED | CL_DEVICE_QUEUE_REPLACEABLE_DEFAULT : 0);
   case CL_DEVICE_QUEUE_ON_DEVICE_PROPERTIES:
      return out.put<cl_command_queue_properties>(
         d->has_device_enqueue()
            ? CL_QUEUE_OUT_OF_ORDER_EXEC_MODE_ENABLE | CL_QUEUE_PROFILING_ENABLE : 0);
   case CL_DEVICE_QUEUE_ON_DEVICE_PREFERRED_SIZE:
      return out.put<cl_uint>(d->has_device_enqueue() ? ENQUEUE_BUFFER_SIZE / 4 : 0);
   case CL_DEVICE_QUEUE_ON_DEVICE_MAX_SIZE:
      return out.put<cl_uint>(d->has_device_enqueue() ? ENQUEUE_BUFFER_SIZE : 0);
   case CL_DEVICE_MAX_ON_DEVICE_QUEUES:
      return out.put<cl_uint>(d->has_device_enqueue() ? 1 : 0);
   case CL_DEVICE_MAX_ON_DEVICE_EVENTS:
      return out.put<cl_uint>(d->has_device_enqueue() ? ENQUEUE_EVENTS : 0);
   case CL_DEVICE_KERNEL_CLOCK_CAPABILITIES_KHR:
      if (!d->has_kernel_clock())
         return CL_INVALID_VALUE;
      return out.put<cl_device_kernel_clock_capabilities_khr>(
         CL_DEVICE_KERNEL_CLOCK_SCOPE_DEVICE_KHR | CL_DEVICE_KERNEL_CLOCK_SCOPE_SUB_GROUP_KHR |
         (d->clock_emulated() ? CL_DEVICE_KERNEL_CLOCK_SCOPE_WORK_GROUP_KHR : 0));

   case CL_DEVICE_SUB_GROUP_INDEPENDENT_FORWARD_PROGRESS:
      return out.flag(d->subgroups_progress());
   case CL_DEVICE_WORK_GROUP_COLLECTIVE_FUNCTIONS_SUPPORT:
      return out.flag(d->subgroups());
   case CL_DEVICE_MAX_NUM_SUB_GROUPS:
      return out.put<cl_uint>(d->subgroups() ? cc.max_subgroups : 0);
   case CL_DEVICE_GENERIC_ADDRESS_SPACE_SUPPORT:
      return out.flag(have::compiler && cc.generic_address_space);
   case CL_DEVICE_COMPILER_AVAILABLE:
      return out.flag(have::compiler && clc_has_compiler());
   case CL_DEVICE_LINKER_AVAILABLE:
   case CL_DEVICE_NON_UNIFORM_WORK_GROUP_SUPPORT:
      return out.flag(have::compiler);
   case CL_DEVICE_EXECUTION_CAPABILITIES:
      return out.put<cl_device_exec_capabilities>(have::compiler ? CL_EXEC_KERNEL : 0);
   case CL_DEVICE_QUEUE_ON_HOST_PROPERTIES:
      return out.put<cl_command_queue_properties>(
         CL_QUEUE_OUT_OF_ORDER_EXEC_MODE_ENABLE |
         (d->has_timestamp() ? CL_QUEUE_PROFILING_ENABLE : 0));
   case CL_DEVICE_ATOMIC_MEMORY_CAPABILITIES:
      return out.put<cl_device_atomic_capabilities>(
         CL_DEVICE_ATOMIC_ORDER_RELAXED | CL_DEVICE_ATOMIC_SCOPE_WORK_GROUP |
         (cc.device_memory_model ? CL_DEVICE_ATOMIC_ORDER_ACQ_REL | CL_DEVICE_ATOMIC_ORDER_SEQ_CST |
                                      CL_DEVICE_ATOMIC_SCOPE_DEVICE
                                 : 0));
   case CL_DEVICE_ATOMIC_FENCE_CAPABILITIES:
      return out.put<cl_device_atomic_capabilities>(
         CL_DEVICE_ATOMIC_ORDER_RELAXED | CL_DEVICE_ATOMIC_ORDER_ACQ_REL |
         CL_DEVICE_ATOMIC_SCOPE_WORK_GROUP |
         (cc.device_memory_model ? CL_DEVICE_ATOMIC_ORDER_SEQ_CST |
                                      CL_DEVICE_ATOMIC_SCOPE_WORK_ITEM |
                                      CL_DEVICE_ATOMIC_SCOPE_DEVICE
                                 : 0));

   case CL_DEVICE_SVM_CAPABILITIES:
   case CL_DEVICE_SVM_CAPABILITIES_ARM:
      return out.put<cl_device_svm_capabilities>(
         (d->svm != Svm::none ? CL_DEVICE_SVM_COARSE_GRAIN_BUFFER : 0) |
         (d->svm_shares_pages() ? CL_DEVICE_SVM_FINE_GRAIN_BUFFER : 0) |
         (d->svm == Svm::system ? CL_DEVICE_SVM_FINE_GRAIN_SYSTEM : 0));

   /* Bit fields of features that are not there. */
   case CL_DEVICE_PARTITION_AFFINITY_DOMAIN:
      return out.put<cl_bitfield>(0);
   case CL_DEVICE_PARTITION_MAX_SUB_DEVICES:
   case CL_DEVICE_PREFERRED_PLATFORM_ATOMIC_ALIGNMENT:
   case CL_DEVICE_PREFERRED_GLOBAL_ATOMIC_ALIGNMENT:
   case CL_DEVICE_PREFERRED_LOCAL_ATOMIC_ALIGNMENT:
      return out.put<cl_uint>(0);
   case CL_DEVICE_PREFERRED_WORK_GROUP_SIZE_MULTIPLE: {
      const unsigned s = cc.subgroup_sizes;
      size_t top = 1;
      while (s >> 1 >= top)
         top <<= 1;
      return out.put<size_t>(s ? top : 1);
   }
   case CL_DEVICE_PRINTF_BUFFER_SIZE:
      return out.put<size_t>(PRINTF_BUFFER_SIZE);

   case CL_DEVICE_PLATFORM:
      return out.put<cl_platform_id>(Platform::get());
   case CL_DEVICE_PARENT_DEVICE:
      return out.put<cl_device_id>(nullptr);
   case CL_DEVICE_PARTITION_PROPERTIES:
      return out.put<cl_device_partition_property>(0);
   case CL_DEVICE_PARTITION_TYPE:
      return out.none();
   case CL_DEVICE_REFERENCE_COUNT:
      return out.put<cl_uint>(1);

   case CL_DEVICE_NAME:
      return out.str(d->screen->get_name(d->screen));
   case CL_DEVICE_VENDOR:
      return out.str(d->screen->get_device_vendor(d->screen));
   case CL_DRIVER_VERSION:
      return out.str(PACKAGE_VERSION MESA_GIT_SHA1);
   case CL_DEVICE_PROFILE:
      return out.str(d->embedded ? "EMBEDDED_PROFILE" : "FULL_PROFILE");
   case CL_DEVICE_VERSION:
      return out.str(d->version_str.c_str());
   case CL_DEVICE_NUMERIC_VERSION:
      return out.put(d->version);
   case CL_DEVICE_OPENCL_C_VERSION:
      return out.str(d->clc_version_str.c_str());
   case CL_DEVICE_OPENCL_C_NUMERIC_VERSION_KHR:
      return out.put(d->clc_version);
   case CL_DEVICE_OPENCL_C_ALL_VERSIONS:
      return out.array(d->clc_versions);
   case CL_DEVICE_OPENCL_C_FEATURES:
      return out.array(d->clc_features);
   case CL_DEVICE_EXTENSIONS:
      return out.str(d->extension_str.c_str());
   case CL_DEVICE_EXTENSIONS_WITH_VERSION:
      return out.array(d->extensions);
   case CL_DEVICE_IL_VERSION:
      return out.str(have::compiler ? "SPIR-V_1.0 SPIR-V_1.1 SPIR-V_1.2 SPIR-V_1.3 SPIR-V_1.4 "
                                      "SPIR-V_1.5 SPIR-V_1.6"
                                    : "");
   case CL_DEVICE_ILS_WITH_VERSION: {
      cl_name_version v[7];
      for (int i = 0; i < 7; i++)
         v[i] = name_version(CL_MAKE_VERSION(1, i, 0), "SPIR-V");
      return out.array(v, have::compiler ? 7 : 0);
   }
   case CL_DEVICE_SPIRV_EXTENDED_INSTRUCTION_SETS: {
      static const char *const sets[] = {"OpenCL.std", "OpenCL.DebugInfo.100",
                                         "NonSemantic.Shader.DebugInfo.100"};
      return out.array(sets, have::compiler ? 3 : 0);
   }
   case CL_DEVICE_SPIRV_EXTENSIONS:
      return out.array(d->spirv_extensions);
   case CL_DEVICE_SPIRV_CAPABILITIES:
      return out.array(d->spirv_caps);
   case CL_DEVICE_BUILT_IN_KERNELS:
      return out.str("");
   case CL_DEVICE_BUILT_IN_KERNELS_WITH_VERSION:
      return out.none();

   case CL_DEVICE_HALF_FP_CONFIG: {
      if (!have::compiler || !sc.fp16)
         return CL_INVALID_VALUE;
      cl_device_fp_config f = CL_FP_ROUND_TO_NEAREST | CL_FP_INF_NAN;
      if (nir && nir->float_mul_add16 & nir_float_muladd_support_has_ffma)
         f |= CL_FP_FMA;
      return out.put(f);
   }
   case CL_DEVICE_SINGLE_FP_ATOMIC_CAPABILITIES_EXT:
   case CL_DEVICE_DOUBLE_FP_ATOMIC_CAPABILITIES_EXT:
   case CL_DEVICE_HALF_FP_ATOMIC_CAPABILITIES_EXT: {
      const bool add = d->has_float_atomic_add(), minmax = d->has_float_atomic_minmax();
      if (!have::compiler || !(add || minmax))
         return CL_INVALID_VALUE;
      cl_device_fp_atomic_capabilities_ext f = 0;
      if (name == CL_DEVICE_SINGLE_FP_ATOMIC_CAPABILITIES_EXT) {
         f = CL_DEVICE_GLOBAL_FP_ATOMIC_LOAD_STORE_EXT | CL_DEVICE_LOCAL_FP_ATOMIC_LOAD_STORE_EXT;
         if (add)
            f |= CL_DEVICE_GLOBAL_FP_ATOMIC_ADD_EXT | CL_DEVICE_LOCAL_FP_ATOMIC_ADD_EXT;
         if (minmax)
            f |= CL_DEVICE_GLOBAL_FP_ATOMIC_MIN_MAX_EXT | CL_DEVICE_LOCAL_FP_ATOMIC_MIN_MAX_EXT;
      }
      return out.put(f);
   }
   case CL_DEVICE_INTEGER_DOT_PRODUCT_CAPABILITIES:
      if (!have::compiler)
         return CL_INVALID_VALUE;
      return out.put<cl_device_integer_dot_product_capabilities>(
         CL_DEVICE_INTEGER_DOT_PRODUCT_INPUT_4x8BIT_PACKED |
         CL_DEVICE_INTEGER_DOT_PRODUCT_INPUT_4x8BIT);
   case CL_DEVICE_INTEGER_DOT_PRODUCT_ACCELERATION_PROPERTIES_8BIT:
   case CL_DEVICE_INTEGER_DOT_PRODUCT_ACCELERATION_PROPERTIES_4x8BIT_PACKED: {
      if (!have::compiler)
         return CL_INVALID_VALUE;
      cl_device_integer_dot_product_acceleration_properties p = {};
      /* Vectors have to be packed first. */
      if (nir && (name == CL_DEVICE_INTEGER_DOT_PRODUCT_ACCELERATION_PROPERTIES_4x8BIT_PACKED ||
                  nir->has_pack_32_4x8)) {
         p.signed_accelerated = nir->has_sdot_4x8;
         p.unsigned_accelerated = nir->has_udot_4x8;
         p.mixed_signedness_accelerated = nir->has_sudot_4x8;
         p.accumulating_saturating_signed_accelerated = nir->has_sdot_4x8_sat;
         p.accumulating_saturating_unsigned_accelerated = nir->has_udot_4x8_sat;
         p.accumulating_saturating_mixed_signedness_accelerated = nir->has_sudot_4x8_sat;
      }
      return out.put(p);
   }
   case CL_DEVICE_LATEST_CONFORMANCE_VERSION_PASSED: {
      const char *v =
         d->screen->get_cl_cts_version ? d->screen->get_cl_cts_version(d->screen) : nullptr;
      return out.str(v ? v : "v0000-01-01-00"); /* the conformance tests accept this */
   }

   case CL_DEVICE_PCI_BUS_INFO_KHR: {
      if (!d->pci)
         return CL_INVALID_VALUE;
      cl_device_pci_bus_info_khr info = {caps.pci_group, caps.pci_bus, caps.pci_device,
                                         caps.pci_function};
      return out.put(info);
   }
   case CL_DEVICE_COMMAND_BUFFER_CAPABILITIES_KHR:
      return out.put<cl_device_command_buffer_capabilities_khr>(
         CL_COMMAND_BUFFER_CAPABILITY_KERNEL_PRINTF_KHR |
         CL_COMMAND_BUFFER_CAPABILITY_SIMULTANEOUS_USE_KHR);
   case CL_DEVICE_MUTABLE_DISPATCH_CAPABILITIES_KHR:
      return out.put<cl_mutable_dispatch_fields_khr>(
         CL_MUTABLE_DISPATCH_GLOBAL_OFFSET_KHR | CL_MUTABLE_DISPATCH_GLOBAL_SIZE_KHR |
         CL_MUTABLE_DISPATCH_LOCAL_SIZE_KHR | CL_MUTABLE_DISPATCH_ARGUMENTS_KHR |
         CL_MUTABLE_DISPATCH_EXEC_INFO_KHR);
   case CL_DEVICE_COMMAND_BUFFER_SUPPORTED_QUEUE_PROPERTIES_KHR:
      return out.put<cl_command_queue_properties>(CL_QUEUE_PROFILING_ENABLE |
                                                  CL_QUEUE_OUT_OF_ORDER_EXEC_MODE_ENABLE);
   case CL_DEVICE_COMMAND_BUFFER_REQUIRED_QUEUE_PROPERTIES_KHR:
      return out.put<cl_command_queue_properties>(0);
   case CL_DEVICE_SEMAPHORE_TYPES_KHR:
      if (!d->has_semaphores())
         return CL_INVALID_VALUE;
      return out.put<cl_semaphore_type_khr>(CL_SEMAPHORE_TYPE_BINARY_KHR);
   case CL_DEVICE_SEMAPHORE_IMPORT_HANDLE_TYPES_KHR:
   case CL_DEVICE_SEMAPHORE_EXPORT_HANDLE_TYPES_KHR:
      if (!d->has_sync_fd())
         return CL_INVALID_VALUE;
      return out.array(d->semaphore_handles());
   case CL_DEVICE_EXTERNAL_MEMORY_IMPORT_HANDLE_TYPES_KHR:
   case CL_DEVICE_EXTERNAL_MEMORY_IMPORT_ASSUME_LINEAR_IMAGES_HANDLE_TYPES_KHR:
      if (!d->has_memory_import())
         return CL_INVALID_VALUE;
      return out.array(d->memory_handles());
   case CL_DEVICE_UUID_KHR:
      return uuid_info(out, d->screen, d->screen->get_device_uuid, CL_UUID_SIZE_KHR);
   case CL_DRIVER_UUID_KHR:
      return uuid_info(out, d->screen, d->screen->get_driver_uuid, CL_UUID_SIZE_KHR);
   case CL_DEVICE_LUID_KHR:
      return uuid_info(out, d->screen, d->screen->get_device_luid, CL_LUID_SIZE_KHR);
   case CL_DEVICE_LUID_VALID_KHR:
      return out.flag(d->screen->get_device_luid);
   case CL_DEVICE_NODE_MASK_KHR:
      return out.put<cl_uint>(
         d->screen->get_device_node_mask ? d->screen->get_device_node_mask(d->screen) : 0);
   default:
      return CL_INVALID_VALUE;
   }
}

cl_int CL_API_CALL
clRetainDevice(cl_device_id d)
{
   return valid(d) ? CL_SUCCESS : CL_INVALID_DEVICE;
}

cl_int CL_API_CALL
clReleaseDevice(cl_device_id d)
{
   return valid(d) ? CL_SUCCESS : CL_INVALID_DEVICE;
}

cl_int CL_API_CALL
clCreateSubDevices(cl_device_id d, const cl_device_partition_property *, cl_uint, cl_device_id *,
                   cl_uint *)
{
   return valid(d) ? CL_INVALID_VALUE : CL_INVALID_DEVICE;
}

cl_int CL_API_CALL
clGetHostTimer(cl_device_id d, cl_ulong *host)
{
   if (!valid(d))
      return CL_INVALID_DEVICE;
   if (!host)
      return CL_INVALID_VALUE;
   if (!d->has_timestamp())
      return CL_INVALID_OPERATION;
   *host = d->timestamp();
   return CL_SUCCESS;
}

/* One clock serves both sides, so they agree. */
cl_int CL_API_CALL
clGetDeviceAndHostTimer(cl_device_id d, cl_ulong *device, cl_ulong *host)
{
   if (valid(d) && !device)
      return CL_INVALID_VALUE;
   const cl_int err = clGetHostTimer(d, host);
   if (!err)
      *device = *host;
   return err;
}
