/*
 * Copyright 2020 Red Hat.
 * SPDX-License-Identifier: MIT
 *
 * Kernels: objects, arguments, launches. Ported from rusticl core/kernel.rs, api/kernel.rs and the
 * state tracking of core/queue.rs.
 */
#include "kernel.h"

#include <algorithm>
#include <cstdio>

#include "util/bitscan.h"
#include "util/os_time.h"
#include "util/u_inlines.h"
#include "util/u_printf.h"
#include "util/u_upload_mgr.h"

/* --- compiled code -------------------------------------------------------------------------- */

void
KernelCode::destroy(KernelCode *k)
{
   for (Variant &v : k->v) {
      if (v.cso) {
         std::lock_guard<std::mutex> l(k->device->helper_m);
         pipe_context *p = k->device->helper;
         p->delete_compute_state(p, v.cso);
      }
      pipe_resource_reference(&v.constants, nullptr);
      variant_free(&v);
   }
   pipe_resource_reference(&k->globals, nullptr);
   delete k;
}

const char *
upload_linked(Device *d, pipe_resource *r, std::vector<char> data,
              const std::vector<PointerLink> &links, pipe_resource *globals, pipe_resource *constants,
              unsigned address_bits)
{
   for (const PointerLink &l : links) {
      pipe_resource *to = l.in_constants ? constants : globals;
      const uint64_t base =
         to && d->has_buffer_address() ? d->screen->resource_get_address(d->screen, to) : 0;
      const unsigned n = address_bits / 8;
      if (!base || l.at + n > data.size())
         return "a pointer in the initial values has no address";
      uint64_t v = 0;
      memcpy(&v, &data[l.at], n);
      v += base + l.target;
      memcpy(&data[l.at], &v, n);
   }
   return device_upload(d, r, data.data(), data.size()) ? "upload of initial values failed" : nullptr;
}

const char *
globals_attach(KernelCode *k, pipe_resource **shared)
{
   if (k->globals_data.empty())
      return nullptr;
   Device *d = k->device;
   if (!*shared) {
      pipe_resource *r = pipe_buffer_create(d->screen, PIPE_BIND_GLOBAL, PIPE_USAGE_DEFAULT,
                                            k->globals_data.size());
      const char *err = !r ? "no memory for program-scope variables"
                           : upload_linked(d, r, k->globals_data, k->globals_links, r, nullptr,
                                           k->v[KernelCode::any].address_bits);
      if (err) {
         pipe_resource_reference(&r, nullptr);
         return err;
      }
      *shared = r;
   }
   pipe_resource_reference(&k->globals, *shared);
   return nullptr;
}

/* Drivers compile in the background. Asking them waits for that, so builds do not ask. */
bool
KernelCode::learn_info()
{
   std::lock_guard<std::mutex> l(m);
   if (info_known)
      return true;
   for (int i = 0; i < 1 + has_fast; i++) {
      std::lock_guard<std::mutex> hl(device->helper_m);
      pipe_context *p = device->helper;
      void *cso = v[i].cso ? v[i].cso : variant_cso(p, v[i]);
      if (!cso)
         return false;
      pipe_compute_state_object_info o = {};
      p->get_compute_state_info(p, cso, &o);
      if (!v[i].cso)
         p->delete_compute_state(p, cso);
      if (!i) {
         info = o;
         continue;
      }
      info.max_threads = std::min(info.max_threads, o.max_threads);
      info.simd_sizes &= o.simd_sizes;
      info.private_memory = std::max(info.private_memory, o.private_memory);
      info.preferred_simd_size = std::max(info.preferred_simd_size, o.preferred_simd_size);
   }
   for (const Slot &s : v[any].slots)
      enqueues |= s.kind == Slot::enqueue_buffer;
   info_known = true;
   return true;
}

/* --- objects -------------------------------------------------------------------------------- */

/* While a program has kernels it cannot be built again. */
_cl_kernel::_cl_kernel(Program *p) : Obj(TYPE), program(p), missing(0)
{
   p->kernels++;
}

void
_cl_kernel::destroy(_cl_kernel *k)
{
   k->type = ObjType::dead;
   for (ArgValue &v : k->values)
      Mem::weak_unref(v.mem);
   k->program->kernels--;
   delete k;
}

const KernelCode *
_cl_kernel::any_code() const
{
   for (const Ref<KernelCode> &c : code)
      if (c)
         return c.get();
   return nullptr;
}

const KernelCode *
_cl_kernel::code_for(const Device *d) const
{
   const int i = program->index(d);
   return i < 0 ? nullptr : code[i].get();
}

void
_cl_kernel::set(unsigned i, const ArgValue &v)
{
   ArgValue &old = values[i];
   missing -= old.kind == ArgValue::unset;
   Mem::weak_ref(v.mem);
   Mem::weak_unref(old.mem);
   old = v;
}

static bool
same_signature(const KernelCode &a, const KernelCode &b)
{
   return a.args.size() == b.args.size() &&
          std::equal(a.args.begin(), a.args.end(), b.args.begin(),
                     [](const KernelArg &x, const KernelArg &y) {
                        return x.kind == y.kind && x.size == y.size &&
                               x.type_qualifier == y.type_qualifier &&
                               x.access_qualifier == y.access_qualifier;
                     });
}

/* The program's m must be held. */
static cl_int
create_kernel(Program *p, const std::string &name, cl_kernel *out)
{
   auto k = Ref<Kernel>::adopt(new Kernel(p));
   k->name = name;
   for (const DeviceBuild &b : p->builds) {
      Ref<KernelCode> c;
      if (b.status == CL_BUILD_SUCCESS)
         for (const Ref<KernelCode> &o : b.kernels)
            if (o->name == name)
               c = o;
      if (c && k->any_code() && !same_signature(*c, *k->any_code()))
         return CL_INVALID_KERNEL_DEFINITION;
      if (c && !c->learn_info())
         return CL_OUT_OF_RESOURCES;
      k->code.push_back(std::move(c));
      k->uniform.push_back(b.uniform_groups);
   }
   if (!k->any_code())
      return CL_INVALID_KERNEL_NAME;

   const std::vector<KernelArg> &args = k->args();
   k->values.resize(args.size());
   k->missing = args.size();
   size_t n = 0;
   for (size_t i = 0; i < args.size(); i++)
      if (args[i].kind == ArgKind::constant) {
         k->values[i].at = n;
         n += args[i].size;
      }
   k->data.resize(n);
   *out = ref(k.get());
   return CL_SUCCESS;
}

static cl_kernel
kernel_result(cl_int err, cl_kernel k, cl_int *ret)
{
   if (ret)
      *ret = err;
   return err ? nullptr : k;
}

cl_kernel CL_API_CALL
clCreateKernel(cl_program p, const char *name, cl_int *ret)
{
   if (!valid(p))
      return kernel_result(CL_INVALID_PROGRAM, nullptr, ret);
   if (!name)
      return kernel_result(CL_INVALID_VALUE, nullptr, ret);
   std::lock_guard<std::mutex> l(p->m);
   if (p->kernel_names().empty())
      return kernel_result(CL_INVALID_PROGRAM_EXECUTABLE, nullptr, ret);
   cl_kernel k = nullptr;
   const cl_int err = create_kernel(p, name, &k);
   return kernel_result(err, k, ret);
}

cl_int CL_API_CALL
clCreateKernelsInProgram(cl_program p, cl_uint n, cl_kernel *out, cl_uint *count)
{
   if (!valid(p))
      return CL_INVALID_PROGRAM;
   std::lock_guard<std::mutex> l(p->m);
   const std::vector<std::string> names = p->kernel_names();
   if (names.empty())
      return CL_INVALID_PROGRAM_EXECUTABLE;
   if (out && n < names.size())
      return CL_INVALID_VALUE;
   std::vector<cl_kernel> made;
   for (const std::string &name : names) {
      cl_kernel k = nullptr;
      const cl_int err = create_kernel(p, name, &k);
      if (err == CL_INVALID_KERNEL_DEFINITION)
         continue; /* differs between the devices */
      if (err) {
         for (cl_kernel o : made)
            unref(o);
         return err;
      }
      made.push_back(k);
   }
   if (count)
      *count = made.size();
   for (size_t i = 0; i < made.size(); i++) {
      if (out)
         out[i] = made[i];
      else
         unref(made[i]);
   }
   return CL_SUCCESS;
}

cl_int CL_API_CALL
clRetainKernel(cl_kernel k)
{
   return valid(k) ? api_retain(k) : CL_INVALID_KERNEL;
}

cl_int CL_API_CALL
clReleaseKernel(cl_kernel k)
{
   cl_uint left;
   if (!valid(k))
      return CL_INVALID_KERNEL;
   if (cl_int err = api_release(k, &left))
      return err;
   if (!left)
      unref(k);
   return CL_SUCCESS;
}

cl_kernel CL_API_CALL
clCloneKernel(cl_kernel k, cl_int *ret)
{
   if (!valid(k))
      return kernel_result(CL_INVALID_KERNEL, nullptr, ret);
   auto *c = new Kernel(k->program.get());
   c->name = k->name;
   c->code = k->code;
   c->uniform = k->uniform;
   c->values = k->values;
   c->data = k->data;
   c->missing = k->missing;
   c->svm_pointers = k->svm_pointers;
   c->device_pointers = k->device_pointers;
   for (const ArgValue &v : c->values)
      Mem::weak_ref(v.mem);
   return kernel_result(CL_SUCCESS, c, ret);
}

/* --- arguments ------------------------------------------------------------------------------ */

cl_int CL_API_CALL
clSetKernelArg(cl_kernel k, cl_uint i, size_t size, const void *value)
{
   if (!valid(k))
      return CL_INVALID_KERNEL;
   if (i >= k->values.size())
      return CL_INVALID_ARG_INDEX;
   const KernelArg &arg = k->args()[i];

   ArgValue v;
   v.at = k->values[i].at;
   v.size = size;
   switch (arg.kind) {
   case ArgKind::constant:
      if (size != arg.size)
         return CL_INVALID_ARG_SIZE;
      if (!value)
         return CL_INVALID_ARG_VALUE;
      if (arg.type_name == "queue_t") {
         cl_command_queue q;
         static_assert(sizeof(q) == 8);
         memcpy(&q, value, sizeof(q));
         if (!valid_device_queue(q))
            return CL_INVALID_DEVICE_QUEUE;
      }
      memcpy(&k->data[v.at], value, size);
      v.kind = ArgValue::constant;
      break;
   case ArgKind::local:
      if (!size)
         return CL_INVALID_ARG_SIZE;
      if (value)
         return CL_INVALID_ARG_VALUE;
      v.kind = ArgValue::local;
      break;
   case ArgKind::global:
   case ArgKind::constmem: {
      if (size != sizeof(cl_mem))
         return CL_INVALID_ARG_SIZE;
      cl_mem b = nullptr;
      if (value)
         memcpy(&b, value, sizeof(b));
      if (!b) {
         v.kind = ArgValue::null;
         break;
      }
      const bool pipe = arg.type_qualifier & CLC_KERNEL_ARG_TYPE_PIPE;
      if (!valid(b) || b->mem_type != (pipe ? CL_MEM_OBJECT_PIPE : CL_MEM_OBJECT_BUFFER) ||
          b->ctx.get() != k->program->ctx.get())
         return CL_INVALID_MEM_OBJECT;
      if (arg.kind == ArgKind::global && b->flags & CL_MEM_IMMUTABLE_EXT)
         return CL_INVALID_ARG_VALUE;
      v.kind = ArgValue::buffer;
      v.mem = b;
      break;
   }
   case ArgKind::texture:
   case ArgKind::image:
   case ArgKind::rw_image: {
      if (size != sizeof(cl_mem))
         return CL_INVALID_ARG_SIZE;
      cl_mem b = nullptr;
      if (value)
         memcpy(&b, value, sizeof(b));
      if (!valid_image(b) || b->ctx.get() != k->program->ctx.get())
         return CL_INVALID_MEM_OBJECT;
      const cl_mem_flags no = arg.kind == ArgKind::texture ? CL_MEM_WRITE_ONLY
                              : arg.kind == ArgKind::image ? CL_MEM_READ_ONLY | CL_MEM_IMMUTABLE_EXT
                                                           : CL_MEM_IMMUTABLE_EXT;
      if (b->flags & no)
         return CL_INVALID_ARG_VALUE;
      v.kind = ArgValue::image;
      v.mem = b;
      break;
   }
   case ArgKind::sampler: {
      if (size != sizeof(cl_sampler))
         return CL_INVALID_ARG_SIZE;
      cl_sampler s = nullptr;
      if (value)
         memcpy(&s, value, sizeof(s));
      if (!valid(s) || s->ctx.get() != k->program->ctx.get())
         return CL_INVALID_SAMPLER;
      v.kind = ArgValue::sampler;
      v.mode = s->mode; /* the application may release it now */
      break;
   }
   }
   k->set(i, v);
   return CL_SUCCESS;
}

static bool
has_svm(const Kernel *k)
{
   for (const Device *d : k->program->devices)
      if (d->svm != Svm::none)
         return true;
   return false;
}

static cl_int
set_pointer(cl_kernel k, cl_uint i, uint64_t pointer)
{
   ArgValue v;
   v.at = k->values[i].at;
   v.kind = pointer ? ArgValue::pointer : ArgValue::null;
   v.size = pointer;
   k->set(i, v);
   return CL_SUCCESS;
}

cl_int CL_API_CALL
clSetKernelArgSVMPointer(cl_kernel k, cl_uint i, const void *value)
{
   if (!valid(k))
      return CL_INVALID_KERNEL;
   if (!has_svm(k))
      return CL_INVALID_OPERATION;
   if (i >= k->values.size())
      return CL_INVALID_ARG_INDEX;
   const KernelArg &arg = k->args()[i];
   if (arg.kind != ArgKind::global && arg.kind != ArgKind::constmem)
      return CL_INVALID_ARG_INDEX;
   if (arg.type_qualifier & CLC_KERNEL_ARG_TYPE_PIPE)
      return CL_INVALID_ARG_VALUE;
   return set_pointer(k, i, reinterpret_cast<uintptr_t>(value));
}

cl_int CL_API_CALL
clSetKernelArgDevicePointerEXT(cl_kernel k, cl_uint i, cl_mem_device_address_ext value)
{
   if (!valid(k))
      return CL_INVALID_KERNEL;
   for (const Device *d : k->program->ctx->devices)
      if (!d->has_buffer_address())
         return CL_INVALID_OPERATION;
   if (i >= k->values.size() || k->args()[i].kind != ArgKind::global)
      return CL_INVALID_ARG_INDEX;
   if (k->args()[i].type_qualifier & CLC_KERNEL_ARG_TYPE_PIPE)
      return CL_INVALID_ARG_VALUE;
   return set_pointer(k, i, value);
}

cl_int CL_API_CALL
clSetKernelExecInfo(cl_kernel k, cl_kernel_exec_info name, size_t size, const void *value)
{
   if (!valid(k))
      return CL_INVALID_KERNEL;
   static_assert(sizeof(cl_mem_device_address_ext) == 8);
   switch (name) {
   case CL_KERNEL_EXEC_INFO_SVM_PTRS:
   case CL_KERNEL_EXEC_INFO_SVM_PTRS_ARM: {
      if (!has_svm(k))
         return CL_INVALID_OPERATION;
      if (!size != !value || size % sizeof(void *))
         return CL_INVALID_VALUE;
      const auto *p = static_cast<const char *>(value);
      k->svm_pointers.clear();
      for (size_t i = 0; i < size; i += sizeof(void *)) {
         uintptr_t v;
         memcpy(&v, p + i, sizeof(v));
         k->svm_pointers.push_back(v);
      }
      return CL_SUCCESS;
   }
   case CL_KERNEL_EXEC_INFO_DEVICE_PTRS_EXT: {
      bool any = false;
      for (const Device *d : k->program->devices)
         any |= d->has_buffer_address();
      if (!any)
         return CL_INVALID_OPERATION;
      if (!size != !value || size % 8)
         return CL_INVALID_VALUE;
      k->device_pointers.resize(size / 8);
      if (size)
         memcpy(k->device_pointers.data(), value, size);
      return CL_SUCCESS;
   }
   case CL_KERNEL_EXEC_INFO_SVM_FINE_GRAIN_SYSTEM:
   case CL_KERNEL_EXEC_INFO_SVM_FINE_GRAIN_SYSTEM_ARM: {
      cl_bool on;
      if (size != sizeof(on) || !value)
         return CL_INVALID_VALUE;
      memcpy(&on, value, sizeof(on));
      bool any = false;
      for (const Device *d : k->program->devices)
         any |= d->svm == Svm::system;
      return on && !any ? CL_INVALID_OPERATION : CL_SUCCESS;
   }
   default:
      return CL_INVALID_VALUE;
   }
}

/* --- queries -------------------------------------------------------------------------------- */

cl_int CL_API_CALL
clGetKernelInfo(cl_kernel k, cl_kernel_info name, size_t size, void *value, size_t *size_ret)
{
   const Info out{size, value, size_ret};
   if (!valid(k))
      return CL_INVALID_KERNEL;
   switch (name) {
   case CL_KERNEL_FUNCTION_NAME:
      return out.str(k->name.c_str());
   case CL_KERNEL_NUM_ARGS:
      return out.put<cl_uint>(k->values.size());
   case CL_KERNEL_REFERENCE_COUNT:
      return out.put<cl_uint>(k->api_refs);
   case CL_KERNEL_CONTEXT:
      return out.put<cl_context>(k->program->ctx.get());
   case CL_KERNEL_PROGRAM:
      return out.put<cl_program>(k->program.get());
   case CL_KERNEL_ATTRIBUTES:
      return out.str(k->any_code()->attributes.c_str());
   default:
      return CL_INVALID_VALUE;
   }
}

cl_int CL_API_CALL
clGetKernelArgInfo(cl_kernel k, cl_uint i, cl_kernel_arg_info name, size_t size, void *value,
                   size_t *size_ret)
{
   const Info out{size, value, size_ret};
   if (!valid(k))
      return CL_INVALID_KERNEL;
   if (i >= k->values.size())
      return CL_INVALID_ARG_INDEX;
   const KernelArg &a = k->args()[i];
   switch (name) {
   case CL_KERNEL_ARG_ADDRESS_QUALIFIER:
      switch (a.kind) {
      case ArgKind::constant:
      case ArgKind::sampler:
         return out.put<cl_kernel_arg_address_qualifier>(CL_KERNEL_ARG_ADDRESS_PRIVATE);
      case ArgKind::constmem:
         return out.put<cl_kernel_arg_address_qualifier>(CL_KERNEL_ARG_ADDRESS_CONSTANT);
      case ArgKind::local:
         return out.put<cl_kernel_arg_address_qualifier>(CL_KERNEL_ARG_ADDRESS_LOCAL);
      default:
         return out.put<cl_kernel_arg_address_qualifier>(CL_KERNEL_ARG_ADDRESS_GLOBAL);
      }
   case CL_KERNEL_ARG_ACCESS_QUALIFIER: {
      static const cl_kernel_arg_access_qualifier q[] = {
         CL_KERNEL_ARG_ACCESS_NONE, CL_KERNEL_ARG_ACCESS_READ_ONLY,
         CL_KERNEL_ARG_ACCESS_WRITE_ONLY, CL_KERNEL_ARG_ACCESS_READ_WRITE};
      static_assert(CLC_KERNEL_ARG_ACCESS_READ == 1 && CLC_KERNEL_ARG_ACCESS_WRITE == 2, "");
      return out.put(q[a.access_qualifier & 3]);
   }
   case CL_KERNEL_ARG_TYPE_QUALIFIER: {
      cl_kernel_arg_type_qualifier q = CL_KERNEL_ARG_TYPE_NONE;
      if (a.type_qualifier & CLC_KERNEL_ARG_TYPE_CONST)
         q |= CL_KERNEL_ARG_TYPE_CONST;
      if (a.type_qualifier & CLC_KERNEL_ARG_TYPE_RESTRICT)
         q |= CL_KERNEL_ARG_TYPE_RESTRICT;
      if (a.type_qualifier & CLC_KERNEL_ARG_TYPE_VOLATILE)
         q |= CL_KERNEL_ARG_TYPE_VOLATILE;
      if (a.type_qualifier & CLC_KERNEL_ARG_TYPE_PIPE)
         q |= CL_KERNEL_ARG_TYPE_PIPE;
      return out.put(q);
   }
   case CL_KERNEL_ARG_TYPE_NAME:
      return a.type_name.empty() ? CL_KERNEL_ARG_INFO_NOT_AVAILABLE : out.str(a.type_name.c_str());
   case CL_KERNEL_ARG_NAME:
      return a.name.empty() ? CL_KERNEL_ARG_INFO_NOT_AVAILABLE : out.str(a.name.c_str());
   default:
      return CL_INVALID_VALUE;
   }
}

cl_int CL_API_CALL
clGetKernelWorkGroupInfo(cl_kernel k, cl_device_id d, cl_kernel_work_group_info name, size_t size,
                         void *value, size_t *size_ret)
{
   const Info out{size, value, size_ret};
   if (!valid(k))
      return CL_INVALID_KERNEL;
   if (!d && k->code.size() == 1)
      d = k->program->devices[0];
   if (!valid(d))
      return CL_INVALID_DEVICE;
   const KernelCode *c = k->code_for(d);
   if (!c)
      return CL_INVALID_DEVICE;
   switch (name) {
   case CL_KERNEL_WORK_GROUP_SIZE:
      return out.put<size_t>(c->info.max_threads);
   case CL_KERNEL_COMPILE_WORK_GROUP_SIZE:
      return out.array(c->group_size, 3);
   case CL_KERNEL_PREFERRED_WORK_GROUP_SIZE_MULTIPLE:
      return out.put<size_t>(c->info.preferred_simd_size);
   case CL_KERNEL_LOCAL_MEM_SIZE: {
      cl_ulong n = c->v[KernelCode::any].shared_size;
      for (const ArgValue &v : k->values)
         if (v.kind == ArgValue::local)
            n += v.size;
      return out.put(n);
   }
   case CL_KERNEL_PRIVATE_MEM_SIZE:
#ifdef CL_KERNEL_SPILL_MEM_SIZE_INTEL
   case CL_KERNEL_SPILL_MEM_SIZE_INTEL:
#endif
      return out.put<cl_ulong>(c->info.private_memory);
   case CL_KERNEL_GLOBAL_WORK_SIZE: {
      if (!(d->dev_type & CL_DEVICE_TYPE_CUSTOM))
         return CL_INVALID_VALUE;
      const size_t none[3] = {SIZE_MAX, SIZE_MAX, SIZE_MAX}; /* no limit */
      return out.array(none, 3);
   }
   default:
      return CL_INVALID_VALUE;
   }
}

/* How many work-items a sub-group has in a group of this size. */
static size_t
subgroup_size(const KernelCode *c, const size_t block[3])
{
   if (util_bitcount(c->info.simd_sizes) <= 1)
      return c->info.simd_sizes;
   const uint32_t b[3] = {(uint32_t)block[0], (uint32_t)block[1], (uint32_t)block[2]};
   std::lock_guard<std::mutex> l(c->device->helper_m);
   pipe_context *p = c->device->helper;
   return p->get_compute_state_subgroup_size(p, c->v[KernelCode::any].cso, b);
}

static size_t
subgroup_count(const KernelCode *c, const size_t block[3])
{
   const size_t size = subgroup_size(c, block);
   return size ? DIV_ROUND_UP(block[0] * block[1] * block[2], size) : 0;
}

cl_int CL_API_CALL
clGetKernelSubGroupInfo(cl_kernel k, cl_device_id d, cl_kernel_sub_group_info name, size_t in_size,
                        const void *in, size_t size, void *value, size_t *size_ret)
{
   const Info out{size, value, size_ret};
   if (!valid(k))
      return CL_INVALID_KERNEL;
   if (!d && k->code.size() == 1)
      d = k->program->devices[0];
   if (!valid(d))
      return CL_INVALID_DEVICE;
   const KernelCode *c = k->code_for(d);
   if (!c)
      return CL_INVALID_DEVICE;
   if (!d->subgroups())
      return CL_INVALID_OPERATION;

   size_t block[3] = {1, 1, 1};
   const size_t dims = in_size / sizeof(size_t);
   const bool given = in && dims && dims <= 3 && in_size % sizeof(size_t) == 0;
   if (given)
      memcpy(block, in, in_size);
   const size_t max = c->info.max_threads;
   switch (name) {
   case CL_KERNEL_MAX_SUB_GROUP_SIZE_FOR_NDRANGE:
      return given ? out.put(subgroup_size(c, block)) : CL_INVALID_VALUE;
   case CL_KERNEL_SUB_GROUP_COUNT_FOR_NDRANGE:
      return given ? out.put(subgroup_count(c, block)) : CL_INVALID_VALUE;
   case CL_KERNEL_LOCAL_SIZE_FOR_SUB_GROUP_COUNT: {
      if (!given || dims != 1 || (value && (size % sizeof(size_t) || size > 3 * sizeof(size_t))))
         return CL_INVALID_VALUE;
      size_t found[3] = {};
      for (unsigned left = c->info.simd_sizes; left && !found[0];) {
         const size_t simd = (size_t)1 << util_logbase2(left); /* the widest first */
         left &= ~simd;
         const size_t group[3] = {block[0] <= max / simd ? simd * block[0] : 0, 1, 1};
         if (group[0] && subgroup_count(c, group) == block[0])
            std::copy(group, group + 3, found);
      }
      return out.array(found, value ? size / sizeof(size_t) : 3);
   }
   case CL_KERNEL_MAX_NUM_SUB_GROUPS: {
      const unsigned least = c->info.simd_sizes & -c->info.simd_sizes;
      return out.put<size_t>(least ? std::min<size_t>(max / least, d->compute().max_subgroups) : 0);
   }
   case CL_KERNEL_COMPILE_NUM_SUB_GROUPS:
      return out.put<size_t>(c->num_subgroups);
   default:
      return CL_INVALID_VALUE;
   }
}

cl_int CL_API_CALL
clGetKernelSubGroupInfoKHR(cl_kernel k, cl_device_id d, cl_kernel_sub_group_info name, size_t in_size,
                           const void *in, size_t size, void *value, size_t *size_ret)
{
   return clGetKernelSubGroupInfo(k, d, name, in_size, in, size, value, size_ret);
}

/* --- work-group sizes ----------------------------------------------------------------------- */

static size_t
gcd(size_t a, size_t b)
{
   while (b)
      a = std::exchange(b, a % b);
   return a;
}

/* All three ways return how much of each dimension goes into the group on top of what is there. */
static size_t
by_gcd(size_t grid, size_t limit)
{
   return gcd(limit, grid);
}

static size_t
by_power(size_t grid, size_t limit)
{
   return (size_t)1 << std::min<unsigned>(util_logbase2_64(limit), __builtin_ctzll(grid));
}

static size_t
by_divisor(size_t grid, size_t limit)
{
   for (size_t t = std::min(grid, limit); t > 1; t--)
      if (!(grid % t))
         return t;
   return 1;
}

void
suggest_local_size(const KernelCode &k, unsigned dim, const size_t global[3], uint32_t block[3])
{
   block[0] = block[1] = block[2] = 1;
   if (k.group_size[0]) {
      for (unsigned i = 0; i < 3; i++)
         block[i] = k.group_size[i];
      return;
   }

   const size_t max = std::max(k.info.max_threads, 1u);
   const size_t simd = std::clamp<size_t>(k.info.preferred_simd_size, 1, max);
   size_t threads = max / simd * simd;
   size_t grid[3] = {global[0], global[1], global[2]}, room[3];
   for (unsigned i = 0; i < 3; i++)
      room[i] = k.device->max_block_size(i);

   /* First one whole sub-group. */
   unsigned pot = 0, need = util_logbase2(simd);
   for (unsigned i = 0; i < dim; i++)
      pot += __builtin_ctzll(grid[i]);
   if (pot >= need) {
      for (unsigned i = 0; i < dim; i++) {
         const unsigned n = std::min((unsigned)__builtin_ctzll(grid[i]), need);
         need -= n;
         grid[i] >>= n;
         block[i] = 1u << n;
      }
   }
   for (unsigned i = 0; i < dim; i++) {
      threads = std::max<size_t>(threads / block[i], 1);
      room[i] = std::max<size_t>(room[i] / block[i], 1);
   }

   /* Then the way that fills the sub-groups best, and of those the largest group. */
   const uint32_t start[3] = {block[0], block[1], block[2]};
   size_t best = 0, best_slots = 1;
   for (auto way : {by_gcd, by_power, by_divisor}) {
      uint32_t b[3] = {start[0], start[1], start[2]};
      size_t left = threads, n = 1;
      for (unsigned i = 0; i < dim; i++) {
         const size_t f = way(grid[i], std::min(left, room[i]));
         b[i] *= f;
         left /= f;
         n *= b[i];
      }
      const size_t slots = DIV_ROUND_UP(n, simd) * simd;
      /* n / slots, without rounding */
      if (n * best_slots > best * slots || (n * best_slots == best * slots && n >= best)) {
         best = n;
         best_slots = slots;
         std::copy(b, b + 3, block);
      }
   }
}

/* --- launch --------------------------------------------------------------------------------- */

bool
Compute::bind(Queue *q, const KernelCode &k, int variant)
{
   if (bound.get() == &k && bound_variant == variant)
      return true;
   pipe_context *p = q->pipe;
   const Variant &v = k.variant(variant);
   void *cso = v.cso;
   if (!cso && !(cso = variant_cso(p, v)))
      return false;
   p->bind_compute_state(p, cso);
   if (own_cso)
      p->delete_compute_state(p, own_cso);
   own_cso = v.cso ? nullptr : cso;
   bound = Ref<KernelCode>(const_cast<KernelCode *>(&k)); /* after the new one is bound */
   bound_variant = variant;
   if (local_for != &k)
      local_for = nullptr; /* its address may come back */
   return true;
}

void *
Compute::sampler(pipe_context *p, const SamplerMode &m)
{
   for (auto &s : sampler_states)
      if (s.first == m)
         return s.second;
   void *state = image_sampler(p, m);
   if (state)
      sampler_states.emplace_back(m, state);
   return state;
}

void
Compute::bind_images(pipe_context *p)
{
   if (!views.empty())
      p->set_sampler_views(p, MESA_SHADER_COMPUTE, 0, views.size(), 0, views.data());
   if (!images.empty())
      p->set_shader_images(p, MESA_SHADER_COMPUTE, 0, images.size(), 0, images.data());
   if (!samplers.empty()) {
      p->bind_sampler_states(p, MESA_SHADER_COMPUTE, 0, samplers.size(), samplers.data());
      bound_samplers = std::max<unsigned>(bound_samplers, samplers.size());
   }
}

void
Compute::drop_images(pipe_context *p, bool bound)
{
   if (bound && !views.empty())
      p->set_sampler_views(p, MESA_SHADER_COMPUTE, 0, 0, views.size(), nullptr);
   if (bound && !images.empty())
      p->set_shader_images(p, MESA_SHADER_COMPUTE, 0, 0, images.size(), nullptr);
   for (pipe_sampler_view *v : views)
      pipe_sampler_view_release(v);
   views.clear();
   images.clear();
}

void
Compute::release(Queue *q)
{
   pipe_context *p = q->pipe;
   if (bound_samplers) {
      std::vector<void *> none(bound_samplers);
      p->bind_sampler_states(p, MESA_SHADER_COMPUTE, 0, none.size(), none.data());
      bound_samplers = 0;
   }
   for (auto &s : sampler_states)
      p->delete_sampler_state(p, s.second);
   sampler_states.clear();
   if (has_input)
      p->set_constant_buffer(p, MESA_SHADER_COMPUTE, 0, nullptr);
   if (bound) {
      p->bind_compute_state(p, nullptr);
      if (own_cso)
         p->delete_compute_state(p, own_cso);
      own_cso = nullptr;
      bound = {};
   }
   pipe_resource_reference(&printf, nullptr);
   pipe_resource_reference(&enqueue, nullptr);
}

Compute::Tree::~Tree()
{
   for (pipe_resource *&r : reach)
      pipe_resource_reference(&r, nullptr);
}

static bool
set_input(Queue *q, const std::vector<char> &data)
{
   pipe_context *p = q->pipe;
   pipe_constant_buffer cb = {};
   cb.buffer_size = data.size();
   if (!q->device->caps().prefer_real_buffer_in_constbuf0) {
      cb.user_buffer = data.data();
      p->set_constant_buffer(p, MESA_SHADER_COMPUTE, 0, &cb);
      return true;
   }
   pipe_resource *done = nullptr;
   u_upload_data(p->stream_uploader, 0, data.size(), sizeof(cl_ulong16), data.data(),
                 &cb.buffer_offset, &cb.buffer, &done);
   u_upload_unmap(p->stream_uploader);
   if (!cb.buffer)
      return false;
   p->set_constant_buffer(p, MESA_SHADER_COMPUTE, 0, &cb);
   pipe_resource_release(p, done);
   return true;
}

/* A launch as the application asked for it. Used where it is while clEnqueueNDRangeKernel runs. A
 * copy has its own arguments, because the application may change the kernel once the call is over.
 */
struct Launch {
   const KernelCode *code;
   const ArgValue *args;
   size_t num_args;
   const char *data;
   size_t data_size;
   unsigned dim;
   size_t offset[3], global[3];
   uint32_t local[3]; /* 0: we choose */

   Ref<KernelCode> own_code;
   std::vector<ArgValue> own_args;
   std::vector<char> own_data;
   std::vector<uint64_t> pointers; /* from clSetKernelExecInfo */
   std::vector<Ref<KernelCode>> siblings; /* of a kernel that starts others: all it can start */

   Launch() = default;
   Launch(const Launch &o)
      : code(o.code), num_args(o.num_args), data_size(o.data_size), dim(o.dim),
        own_code(const_cast<KernelCode *>(o.code)), own_args(o.args, o.args + o.num_args),
        own_data(o.data, o.data + o.data_size), pointers(o.pointers), siblings(o.siblings)
   {
      std::copy(o.offset, o.offset + 3, offset);
      std::copy(o.global, o.global + 3, global);
      std::copy(o.local, o.local + 3, local);
      args = own_args.data();
      data = own_data.data();
   }
   Launch &operator=(const Launch &) = delete;

   cl_int operator()(Queue *q) const;

private:
   cl_int fill(Queue *q, const Variant &v, const uint32_t block[3], const size_t groups[3],
               uint32_t *shared, int *group_offset) const;
   cl_int fill_images(Queue *q, const Variant &v) const;
   cl_int fill_pointers(Queue *q) const;
   cl_int print(Queue *q, const Variant &v) const;
   cl_int run_children(Queue *q) const;
   cl_int run_child(Queue *q, const uint32_t *record, uint64_t address, bool *enqueues) const;
};

template <typename T>
static void
store(char *at, const T *v, unsigned bits)
{
   for (int i = 0; i < 3; i++) {
      if (bits == 64) {
         const uint64_t x = v[i];
         memcpy(at + i * 8, &x, 8);
      } else {
         const uint32_t x = v[i];
         memcpy(at + i * 4, &x, 4);
      }
   }
}

/* Writes the input block. Everything has a fixed place, so nothing depends on the order. */
cl_int
Launch::fill(Queue *q, const Variant &v, const uint32_t block[3], const size_t groups[3],
             uint32_t *shared, int *group_offset) const
{
   Compute &c = *q->compute;
   const unsigned bits = v.address_bits;
   c.input.assign(v.input_size, 0);
   c.res.clear();
   c.handles.clear();

   /* The driver adds the address of the resource to what is there. */
   auto address = [&](char *at, pipe_resource *r, uint64_t offset) {
      memcpy(at, &offset, bits / 8);
      c.res.push_back(r);
      c.handles.push_back(reinterpret_cast<uint32_t *>(at));
   };

   uint64_t mem = v.shared_size;
   for (const Slot &s : v.slots) {
      char *at = c.input.data() + s.offset;
      switch (s.kind) {
      case Slot::arg: {
         const ArgValue &a = args[s.index];
         switch (a.kind) {
         case ArgValue::constant:
            memcpy(at, data + a.at, a.size);
            break;
         case ArgValue::buffer: {
            const bool write = code->args[s.index].kind != ArgKind::constmem;
            pipe_resource *r = a.mem->mem->use(q, a.mem->offset, a.mem->size, write, true);
            if (!r)
               return CL_OUT_OF_RESOURCES;
            address(at, r, a.mem->offset);
            break;
         }
         case ArgValue::pointer: {
            const uint64_t pointer = a.size;
            memcpy(at, &pointer, bits / 8);
            break;
         }
         case ArgValue::local: {
            const uint64_t align = util_next_power_of_two(std::min<size_t>(a.size, 0x80));
            mem = align64(mem, align);
            if (a.size > UINT32_MAX || mem + a.size > q->device->compute().max_local_size)
               return CL_OUT_OF_RESOURCES;
            memcpy(at, &mem, bits / 8);
            mem += a.size;
            break;
         }
         default: /* NULL is 0 */
            break;
         }
         break;
      }
      case Slot::constants:
         address(at, v.constants, 0);
         break;
      case Slot::printf_buffer:
         address(at, c.printf, 0);
         break;
      case Slot::globals:
         if (code->globals)
            address(at, code->globals, 0);
         break;
      case Slot::enqueue_buffer:
         address(at, c.enqueue, 0);
         break;
      case Slot::clock: {
         pipe_resource *r = q->device->clock_counter();
         if (!r)
            return CL_OUT_OF_RESOURCES;
         address(at, r, 0);
         break;
      }
      case Slot::global_offset:
         store(at, offset, bits);
         break;
      case Slot::global_size:
         store(at, global, bits);
         break;
      case Slot::group_offset:
         *group_offset = s.offset;
         break;
      case Slot::num_groups:
         store(at, groups, 32);
         break;
      case Slot::enqueued_local:
         store(at, block, 32);
         break;
      case Slot::work_dim:
         *at = dim;
         break;
      case Slot::image_info: {
         /* SPIR-V counts from the first value of OpenCL. */
         const ImageInfo &im = *args[s.index].mem->image;
         const uint16_t info[3] = {
            static_cast<uint16_t>(im.format.image_channel_data_type - CL_SNORM_INT8),
            static_cast<uint16_t>(im.format.image_channel_order - CL_R),
            static_cast<uint16_t>(im.levels)};
         memcpy(at, info, sizeof(info));
         break;
      }
      }
   }
   *shared = mem - v.shared_size; /* the driver adds what the code itself has */
   return CL_SUCCESS;
}

/* Makes the views and brings the content of the images to this device. */
cl_int
Launch::fill_images(Queue *q, const Variant &v) const
{
   Compute &c = *q->compute;
   pipe_context *p = q->pipe;
   for (uint16_t arg : v.textures) {
      Mem *b = args[arg].mem;
      pipe_resource *r = image_use(q, b, false);
      pipe_sampler_view *view = r ? image_sampler_view(p, b, r) : nullptr;
      if (!view)
         return CL_OUT_OF_RESOURCES;
      c.views.push_back(view);
   }
   for (const ImageUse &u : v.images) {
      Mem *b = args[u.arg].mem;
      pipe_resource *r = image_use(q, b, true);
      if (!r)
         return CL_OUT_OF_RESOURCES;
      c.images.emplace_back();
      image_view(b, r, code->args[u.arg].kind == ArgKind::rw_image, u.level, &c.images.back());
   }
   c.samplers.clear();
   for (const SamplerUse &u : v.samplers) {
      void *s = c.sampler(p, u.arg == SamplerUse::inlined ? u.mode : args[u.arg].mode);
      if (!s)
         return CL_OUT_OF_RESOURCES;
      c.samplers.push_back(s);
   }
   return CL_SUCCESS;
}

/* Memory that the kernel can reach without an address from fill(). What an unused argument names
 * counts too: other memory may point into it.
 */
cl_int
Launch::fill_pointers(Queue *q) const
{
   std::vector<pipe_resource *> &all = q->compute->indirect;
   all.clear();
   if (q->compute->tree)
      all = q->compute->tree->reach;
   if (!q->context->pointers.load(std::memory_order_acquire))
      return CL_SUCCESS;
   auto add = [&](Storage *s) {
      pipe_resource *r = s->use(q, 0, s->res[q->context->device_index(q->device)]->width0, true, true);
      if (r && std::find(all.begin(), all.end(), r) == all.end())
         all.push_back(r);
      return r != nullptr;
   };
   auto reach = [&](uint64_t pointer) {
      const Ref<Storage> s = q->context->find_pointer(q->device, pointer);
      return !s || add(s.get()); /* memory we do not know is the application's */
   };
   for (size_t i = 0; i < num_args; i++) {
      const ArgValue &a = args[i];
      if (a.kind == ArgValue::pointer ? !reach(a.size)
                                      : a.kind == ArgValue::buffer && a.mem->mem->by_pointer() &&
                                           !add(a.mem->mem.get()))
         return CL_OUT_OF_RESOURCES;
   }
   for (uint64_t p : pointers)
      if (!reach(p))
         return CL_OUT_OF_RESOURCES;
   return CL_SUCCESS;
}

static char *
map_printf(pipe_context *p, pipe_resource *r, unsigned usage, pipe_transfer **t)
{
   pipe_box box = {};
   box.width = PRINTF_BUFFER_SIZE;
   box.height = box.depth = 1;
   return static_cast<char *>(p->buffer_map(p, r, 0, usage, &box, t));
}

/* Waits for the kernel and prints what it wrote. A record that had no room leaves a gap at the end, and u_printf stops at
 * a zero. So the memory is zero before each launch, or a record of an earlier one would come out again.
 */
cl_int
Launch::print(Queue *q, const Variant &v) const
{
   pipe_context *p = q->pipe;
   pipe_transfer *t = nullptr;
   char *buf = map_printf(p, q->compute->printf, PIPE_MAP_READ | PIPE_MAP_WRITE, &t);
   if (!buf)
      return CL_OUT_OF_RESOURCES;
   /* The kernel also counts the records that had no room. */
   uint32_t n;
   memcpy(&n, buf, 4);
   n = std::min<uint32_t>(std::max(n, 4u), PRINTF_BUFFER_SIZE);
   u_printf(stdout, buf + 4, n - 4, v.printf, v.printf_count);
   memset(buf, 0, n);
   p->buffer_unmap(p, t);
   return CL_SUCCESS;
}

/* --- kernels that start kernels ------------------------------------------------------------- */

/* A kernel cannot start work itself. It leaves records in a buffer (vtn_enqueue.cpp describes them)
 * and we launch the kernels they name when it is done. A child puts its own records into the same
 * buffer. They run before the next record of its parent, so whoever waits for a child also waits
 * for all that the child has started.
 */
static constexpr uint32_t RECORDS_END = ENQUEUE_BUFFER_SIZE - ENQUEUE_EVENTS * 16;
static constexpr uint32_t RECORDS_START = 16;
static constexpr unsigned RECORD_WORDS = 16; /* without sizes of local arguments and the block */

static bool
prepare_records(Queue *q)
{
   Compute &c = *q->compute;
   pipe_context *p = q->pipe;
   pipe_screen *s = q->device->screen;
   if (!c.enqueue)
      c.enqueue = pipe_buffer_create(s, PIPE_BIND_GLOBAL, PIPE_USAGE_STAGING, ENQUEUE_BUFFER_SIZE);
   if (c.enqueue && !c.enqueue_address)
      c.enqueue_address = s->resource_get_address(s, c.enqueue);
   if (!c.enqueue_address)
      return false;
   /* The next free byte, the end, the next event. */
   const uint32_t head[4] = {RECORDS_START, RECORDS_END, 1, 0};
   static const char none[ENQUEUE_EVENTS * 16] = {};
   p->buffer_subdata(p, c.enqueue, PIPE_MAP_WRITE, 0, sizeof(head), head);
   p->buffer_subdata(p, c.enqueue, PIPE_MAP_WRITE, RECORDS_END, sizeof(none), none);
   return true;
}

static uint32_t
name_hash(const std::string &name)
{
   uint32_t h = 2166136261u; /* FNV-1a */
   for (unsigned char c : name)
      h = (h ^ c) * 16777619u;
   return h;
}

static bool
read_words(pipe_context *p, pipe_resource *r, uint32_t at, uint32_t n, uint32_t *out)
{
   pipe_box box = {};
   box.x = at;
   box.width = n * 4;
   box.height = box.depth = 1;
   pipe_transfer *t = nullptr;
   const void *m = p->buffer_map(p, r, 0, PIPE_MAP_READ, &box, &t);
   if (!m)
      return false;
   memcpy(out, m, n * 4);
   p->buffer_unmap(p, t);
   return true;
}

static cl_int
check_grid(const Device *d, size_t global, size_t offset)
{
   const uint64_t max = UINT64_MAX >> (64 - d->compute().address_bits);
   if (global > max)
      return CL_INVALID_GLOBAL_WORK_SIZE;
   return offset > max - global ? CL_INVALID_GLOBAL_OFFSET : CL_SUCCESS;
}

/* address: of the record in the memory of the device. */
cl_int
Launch::run_child(Queue *q, const uint32_t *r, uint64_t address, bool *enqueues) const
{
   KernelCode *k = nullptr;
   for (const Ref<KernelCode> &s : siblings)
      if (name_hash(s->name) == r[2])
         k = s.get();
   const uint32_t locals = r[14];
   if (!k || locals > r[0] / 4 - RECORD_WORDS || k->args.size() != 1 + (size_t)locals)
      return CL_INVALID_KERNEL;
   if (!k->learn_info())
      return CL_OUT_OF_RESOURCES;
   *enqueues = k->enqueues;

   std::vector<ArgValue> values(1 + locals);
   values[0].kind = ArgValue::pointer;
   values[0].size = address + align((RECORD_WORDS + locals) * 4, 8); /* the block */
   for (uint32_t i = 0; i < locals; i++) {
      values[1 + i].kind = ArgValue::local;
      values[1 + i].size = r[RECORD_WORDS + i];
   }

   Launch l;
   l.code = k;
   l.args = values.data();
   l.num_args = values.size();
   l.data = nullptr;
   l.data_size = 0;
   l.dim = std::clamp(r[4], 1u, 3u);
   uint64_t threads = 1;
   for (unsigned i = 0; i < 3; i++) {
      const bool used = i < l.dim;
      l.offset[i] = used ? r[5 + i] : 0;
      l.global[i] = used ? r[8 + i] : 1;
      l.local[i] = !r[11] ? 0 : used ? r[11 + i] : 1;
      if (cl_int err = check_grid(q->device, l.global[i], l.offset[i]))
         return err;
      if (r[11] && (!l.local[i] || l.local[i] > q->device->max_block_size(i)))
         return CL_INVALID_WORK_ITEM_SIZE;
      threads *= l.local[i];
   }
   if (threads > k->info.max_threads)
      return CL_INVALID_WORK_GROUP_SIZE;
   return l(q);
}

cl_int
Launch::run_children(Queue *q) const
{
   Compute &c = *q->compute;
   pipe_context *p = q->pipe;
   pipe_screen *s = q->device->screen;
   struct Records {
      std::vector<uint32_t> words;
      size_t next;
      uint32_t at; /* in the buffer */
      uint32_t event;
      uint64_t start; /* of the kernel that left them */
   };
   std::vector<Records> stack;
   uint32_t seen = RECORDS_START;
   /* Waits for the kernels so far. */
   auto collect = [&](uint32_t event, uint64_t start) {
      uint32_t used;
      if (!read_words(p, c.enqueue, 0, 1, &used))
         return false;
      used = std::min(used, RECORDS_END) & ~3u;
      if (used <= seen)
         return true;
      Records r = {std::vector<uint32_t>((used - seen) / 4), 0, seen, event, start};
      if (!read_words(p, c.enqueue, seen, r.words.size(), r.words.data()))
         return false;
      seen = used;
      stack.push_back(std::move(r));
      return true;
   };
   if (!collect(0, 0))
      return CL_OUT_OF_RESOURCES;
   if (stack.empty())
      return CL_SUCCESS;

   Compute::Tree tree;
   for (const auto *list : {&c.res, &c.indirect})
      for (pipe_resource *r : *list) {
         tree.reach.push_back(nullptr);
         pipe_resource_reference(&tree.reach.back(), r);
      }
   struct InTree {
      Compute &c;
      InTree(Compute &c, Compute::Tree *t) : c(c) { c.tree = t; }
      ~InTree() { c.tree = nullptr; }
   } in_tree(c, &tree);

   struct Times {
      uint64_t run, all; /* with everything that it has started */
   };
   std::vector<Times> times(ENQUEUE_EVENTS);
   auto finish = [&] {
      q->batch(); /* so that there is something to wait for */
      return q->finish_ctx();
   };
   auto note = [&](uint32_t event, uint64_t start, bool run) {
      const uint64_t t = std::max<uint64_t>(os_time_get_nano() - start, 1);
      times[event] = {run ? t : times[event].run, t};
      p->buffer_subdata(p, c.enqueue, PIPE_MAP_WRITE, RECORDS_END + event * sizeof(Times),
                        sizeof(Times), &times[event]);
   };
   while (!stack.empty()) {
      Records &top = stack.back();
      const uint32_t *r = top.words.data() + top.next;
      const size_t left = top.words.size() - top.next;
      if (left < RECORD_WORDS || r[0] % 4 || r[0] / 4 < RECORD_WORDS || r[0] / 4 > left) {
         const uint32_t event = top.event;
         const uint64_t start = top.start;
         stack.pop_back();
         if (event) {
            if (cl_int err = finish())
               return err;
            note(event, start, false);
         }
         continue;
      }
      const uint64_t address = c.enqueue_address + top.at + top.next * 4;
      top.next += r[0] / 4;

      if (r[1] == 3) { /* the times of an event go to memory of the application */
         const uint64_t to = r[5] | (uint64_t)r[6] << 32;
         for (pipe_resource *m : tree.reach) {
            const uint64_t a = s->resource_get_address(s, m);
            if (!r[4] || r[4] >= ENQUEUE_EVENTS || !a || to < a || to - a + sizeof(Times) > m->width0)
               continue;
            p->buffer_subdata(p, m, PIPE_MAP_WRITE, to - a, sizeof(Times), &times[r[4]]);
            break;
         }
         continue;
      }

      const uint32_t event = r[3] >> 8 < ENQUEUE_EVENTS ? r[3] >> 8 : 0;
      if (event) /* what came before does not count */
         if (cl_int err = finish())
            return err;
      const uint64_t start = os_time_get_nano();
      bool enqueues = false;
      if (r[1] == 1)
         if (cl_int err = run_child(q, r, address, &enqueues))
            return err;
      if (event) {
         if (cl_int err = finish())
            return err;
         note(event, start, true);
      }
      if (enqueues && !collect(event, start))
         return CL_OUT_OF_RESOURCES;
   }
   return CL_SUCCESS;
}

/* The application decides how many grids one command needs, up to billions. Most drivers keep what
 * they need for each until the flush and the GPU is done, so not more than two batches are open.
 */
cl_int
Compute::piece(Queue *q)
{
   constexpr unsigned BATCH = 1024;
   if (++grids % BATCH)
      return CL_SUCCESS;
   Ref<Batch> before = q->last;
   q->batch();
   q->flush_ctx();
   return before && before->wait() < 0 ? CL_OUT_OF_RESOURCES : CL_SUCCESS;
}

/* ctx_m is held. */
cl_int
Launch::operator()(Queue *q) const
{
   if (!global[0] || !global[1] || !global[2])
      return CL_SUCCESS;

   if (!q->compute)
      q->compute = new Compute;
   Compute &c = *q->compute;
   pipe_context *p = q->pipe;
   if (!c.tree)
      c.grids = 0;

   uint32_t block[3] = {local[0], local[1], local[2]};
   if (!block[0]) {
      if (c.bound.get() != code || c.local_for != code || c.local_dim != dim ||
          !std::equal(global, global + 3, c.local_grid)) {
         suggest_local_size(*code, dim, global, c.local);
         c.local_for = code;
         c.local_dim = dim;
         std::copy(global, global + 3, c.local_grid);
      }
      std::copy(c.local, c.local + 3, block);
   }

   /* Whole groups, and what is left for a smaller one at the end. */
   const uint32_t *hw = q->device->compute().max_grid_size;
   size_t whole[3], rest[3], groups[3];
   uint32_t step[3]; /* the most groups of one grid */
   /* v3d counts batches of 16 work items in 32 bits, and that for a whole grid. */
   uint64_t left = (UINT32_MAX - 1) / DIV_ROUND_UP(uint64_t(block[0]) * block[1] * block[2], 16);
   bool fast = code->has_fast;
   for (int i = 0; i < 3; i++) {
      whole[i] = global[i] / block[i];
      rest[i] = global[i] % block[i];
      groups[i] = whole[i] + (rest[i] != 0);
      step[i] = std::max<uint64_t>(std::min<uint64_t>({hw[i], whole[i], left}), 1);
      left /= step[i];
      fast &= !offset[i] && !rest[i] && whole[i] <= step[i];
   }
   const uint32_t *hint = code->group_hint;
   if (hint[0])
      fast &= std::equal(hint, hint + 3, block);
   const int which = fast ? KernelCode::fast : KernelCode::any;
   const Variant &v = code->variant(which);

   if (v.printf_count) {
      if (!c.printf) {
         c.printf = pipe_buffer_create(q->device->screen, PIPE_BIND_GLOBAL, PIPE_USAGE_STAGING,
                                       PRINTF_BUFFER_SIZE);
         pipe_transfer *t = nullptr;
         char *buf = c.printf ? map_printf(p, c.printf, PIPE_MAP_WRITE, &t) : nullptr;
         if (!buf) {
            pipe_resource_reference(&c.printf, nullptr);
            return CL_OUT_OF_RESOURCES;
         }
         memset(buf, 0, PRINTF_BUFFER_SIZE);
         p->buffer_unmap(p, t);
      }
      const uint32_t used = 4; /* the counter itself */
      p->buffer_subdata(p, c.printf, PIPE_MAP_WRITE, 0, 4, &used);
   }

   const bool first = code->enqueues && !c.tree;
   if (first && !prepare_records(q))
      return CL_OUT_OF_RESOURCES;

   uint32_t shared = 0;
   int group_offset = -1;
   if (cl_int err = fill(q, v, block, groups, &shared, &group_offset))
      return err;
   cl_int err = fill_pointers(q);
   if (!err)
      err = fill_images(q, v);
   if (!err && !c.bind(q, *code, which))
      err = CL_OUT_OF_HOST_MEMORY;
   if (err) {
      c.drop_images(p, false);
      return err;
   }

   const unsigned n = c.res.size();
   unsigned barrier = 0;
   if (n || !c.indirect.empty())
      barrier = PIPE_BARRIER_MAPPED_BUFFER | PIPE_BARRIER_SHADER_BUFFER | PIPE_BARRIER_UPDATE_BUFFER;
   if (n) {
      p->set_global_binding(p, 0, n, c.res.data(), c.handles.data());
   }
   if (!c.views.empty())
      barrier |= PIPE_BARRIER_TEXTURE | PIPE_BARRIER_UPDATE_TEXTURE;
   if (!c.images.empty()) {
      /* The next user may sample, map or copy it, or have it as a buffer. */
      barrier |= PIPE_BARRIER_IMAGE | PIPE_BARRIER_TEXTURE | PIPE_BARRIER_UPDATE_TEXTURE;
      for (const pipe_image_view &i : c.images)
         if (i.resource->target == PIPE_BUFFER)
            barrier |= PIPE_BARRIER_MAPPED_BUFFER | PIPE_BARRIER_SHADER_BUFFER |
                       PIPE_BARRIER_UPDATE_BUFFER;
   }
   c.bind_images(p);
   if (barrier)
      p->memory_barrier(p, barrier);

   pipe_grid_info info = {};
   info.work_dim = dim;
   info.variable_shared_mem = shared;
   info.num_globals = c.indirect.size();
   info.globals = c.indirect.data();
   bool sent = false;
   /* In each dimension first the whole groups, in steps the hardware can do, then the rest. */
   auto each = [&](int i, auto &&next) {
      for (size_t at = 0; at < groups[i] && !err;) {
         const bool small = at == whole[i];
         info.block[i] = small ? rest[i] : block[i];
         info.grid[i] = small ? 1 : std::min<size_t>(step[i], whole[i] - at);
         next(at);
         at += info.grid[i];
      }
   };
   each(2, [&](size_t z) {
      each(1, [&](size_t y) {
         each(0, [&](size_t x) {
            if (group_offset >= 0) {
               const size_t first[3] = {x, y, z};
               store(c.input.data() + group_offset, first, v.address_bits);
            }
            if (!c.input.empty() && (!sent || group_offset >= 0)) {
               if (!set_input(q, c.input)) {
                  err = CL_OUT_OF_RESOURCES;
                  return;
               }
               c.has_input = sent = true;
            }
            p->launch_grid(p, &info);
            err = c.piece(q);
         });
      });
   });

   if (barrier)
      p->memory_barrier(p, barrier);
   if (n)
      p->set_global_binding(p, 0, n, nullptr, nullptr);
   c.drop_images(p, true);
   if (!err && v.printf_count)
      err = print(q, v);
   if (!err && first)
      err = run_children(q);
   return err;
}

/* What a launch and the question for a good work-group size have in common. */
static cl_int
check_launch(cl_command_queue q, cl_kernel k, cl_uint dim, const KernelCode **code)
{
   if (q->context.get() != k->program->ctx.get())
      return CL_INVALID_CONTEXT;
   if (!(*code = k->code_for(q->device)))
      return CL_INVALID_PROGRAM_EXECUTABLE;
   if (k->missing)
      return CL_INVALID_KERNEL_ARGS;
   return dim < 1 || dim > 3 ? CL_INVALID_WORK_DIMENSION : CL_SUCCESS;
}

static cl_int
launch(cl_command_queue q, cl_command_type type, cl_kernel k, cl_uint dim, const size_t *offset,
       const size_t *global, const size_t *local, cl_uint nw, const cl_event *wait, cl_event *ev)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   if (!valid(k))
      return CL_INVALID_KERNEL;
   if (cl_int err = wait_list_check(q, nw, wait))
      return err;
   Launch l;
   if (cl_int err = check_launch(q, k, dim, &l.code))
      return err;

   const Device *d = q->device;
   const size_t *need = l.code->group_size;
   const bool uniform = need[0] || k->uniform[k->program->index(d)];
   bool nothing = false;
   uint64_t threads = 1;
   l.dim = dim;
   for (unsigned i = 0; i < 3; i++) {
      const bool used = i < dim;
      l.offset[i] = used && offset ? offset[i] : 0;
      l.global[i] = used ? (global ? global[i] : 0) : 1;
      l.local[i] = 0;
      nothing |= !l.global[i];
      if (local) {
         const size_t n = used ? local[i] : 1;
         if (!n)
            return CL_INVALID_WORK_GROUP_SIZE;
         if (n > d->max_block_size(i))
            return CL_INVALID_WORK_ITEM_SIZE;
         if (need[0] && n != need[i])
            return CL_INVALID_WORK_GROUP_SIZE;
         l.local[i] = n;
         threads *= n;
      }
      const size_t group = need[0] ? need[i] : l.local[i];
      if (uniform && group && l.global[i] % group)
         return CL_INVALID_WORK_GROUP_SIZE;
      if (cl_int err = check_grid(d, l.global[i], l.offset[i]))
         return err;
   }
   if (local && threads > l.code->info.max_threads)
      return CL_INVALID_WORK_GROUP_SIZE;

   l.args = k->values.data();
   l.num_args = k->values.size();
   l.data = k->data.data();
   l.data_size = k->data.size();
   if (!k->svm_pointers.empty() || !k->device_pointers.empty()) {
      l.pointers = k->svm_pointers;
      l.pointers.insert(l.pointers.end(), k->device_pointers.begin(), k->device_pointers.end());
   }

   if (l.code->enqueues) {
      std::lock_guard<std::mutex> g(k->program->m);
      l.siblings = k->program->builds[k->program->index(d)].kernels;
   }

   /* The arguments must live until the launch is recorded. */
   Mem *few[16];
   std::vector<Mem *> many;
   Mem **mems = few;
   if (l.num_args > ARRAY_SIZE(few)) {
      many.resize(l.num_args);
      mems = many.data();
   }
   size_t n = 0;
   cl_int err = CL_SUCCESS;
   for (const ArgValue &a : k->values) {
      if (!a.mem)
         continue;
      if (!Mem::try_ref(a.mem)) {
         err = CL_INVALID_KERNEL_ARGS; /* released since it was set */
         break;
      }
      mems[n++] = a.mem;
      if (a.kind == ArgValue::image && !(a.mem->image->devices & (1u << a.mem->ctx->device_index(d)))) {
         err = CL_IMAGE_FORMAT_NOT_SUPPORTED;
         break;
      }
   }
   /* Text is printed and other kernels start when the kernel is done. The caller does not wait. */
   const bool waits = !nothing && (l.code->v[KernelCode::any].printf_count || l.code->enqueues);
   if (!err)
      err = enqueue(q, type, {nw, wait}, ev, false, waits ? CMD_WORKER : 0, {mems, n}, l);
   while (n)
      unref(mems[--n]);
   return err;
}

cl_int CL_API_CALL
clEnqueueNDRangeKernel(cl_command_queue q, cl_kernel k, cl_uint dim, const size_t *offset,
                       const size_t *global, const size_t *local, cl_uint nw, const cl_event *wait,
                       cl_event *ev)
{
   return launch(q, CL_COMMAND_NDRANGE_KERNEL, k, dim, offset, global, local, nw, wait, ev);
}

cl_int CL_API_CALL
clEnqueueTask(cl_command_queue q, cl_kernel k, cl_uint nw, const cl_event *wait, cl_event *ev)
{
   const size_t one = 1;
   return launch(q, CL_COMMAND_TASK, k, 1, nullptr, &one, &one, nw, wait, ev);
}

cl_int CL_API_CALL
clGetKernelSuggestedLocalWorkSize(cl_command_queue q, cl_kernel k, cl_uint dim,
                                  const size_t *offset, const size_t *global, size_t *out)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   if (!valid(k))
      return CL_INVALID_KERNEL;
   const KernelCode *c;
   if (cl_int err = check_launch(q, k, dim, &c))
      return err;
   if (!global)
      return CL_INVALID_GLOBAL_WORK_SIZE;
   if (!out)
      return CL_INVALID_VALUE;
   size_t grid[3] = {1, 1, 1};
   for (unsigned i = 0; i < dim; i++) {
      grid[i] = global[i];
      if (!grid[i])
         return CL_INVALID_GLOBAL_WORK_SIZE;
      if (cl_int err = check_grid(q->device, grid[i], offset ? offset[i] : 0))
         return err;
   }
   uint32_t block[3];
   suggest_local_size(*c, dim, grid, block);
   std::copy(block, block + dim, out);
   return CL_SUCCESS;
}
