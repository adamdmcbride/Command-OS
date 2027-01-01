/*
 * Copyright 2020 Red Hat.
 * SPDX-License-Identifier: MIT
 *
 * Buffers. Ported from the buffer parts of rusticl core/memory.rs, core/context.rs and
 * api/memory.rs.
 */
#include "memory.h"

#include <algorithm>
#include <cstdlib>

#include "util/os_time.h"
#include "util/u_inlines.h"

/* From Intel's headers. Some programs set it although no Mesa driver needs it: ignored. */
#ifndef CL_MEM_ALLOW_UNRESTRICTED_SIZE_INTEL
#define CL_MEM_ALLOW_UNRESTRICTED_SIZE_INTEL (1 << 23)
#endif

/* --- storage -------------------------------------------------------------------------------- */

void
Storage::destroy(Storage *s)
{
   if (!s->addresses.empty())
      s->ctx->address_remove(s);
   if (s->host != application)
      svm_release(s);
   for (pipe_resource *&r : s->res)
      pipe_resource_reference(&r, nullptr);
   delete s;
}

bool
Storage::try_ref()
{
   uint32_t n = refs.load(std::memory_order_relaxed);
   while (n)
      if (refs.compare_exchange_weak(n, n + 1, std::memory_order_acquire))
         return true;
   return false;
}

/* Calls fn with the content, from a device that has it: this queue's if possible. */
template <typename F>
bool
Storage::read_valid(Queue *q, F fn)
{
   const int own = ctx->device_index(q->device);
   if (valid & (1u << own)) {
      Transfer t(q->pipe, res[own], 0, res[own]->width0, PIPE_MAP_READ);
      if (t.ptr)
         fn(t.ptr);
      return t.ptr;
   }
   int from = -1;
   for (size_t k = 0; k < res.size(); k++)
      if (valid & (1u << k) && (from < 0 || ctx->devices[k]->caps().uma))
         from = k;
   Device *d = ctx->devices[from];
   std::lock_guard<std::mutex> hl(d->helper_m);
   Transfer t(d->helper, res[from], 0, res[from]->width0, PIPE_MAP_READ);
   if (t.ptr)
      fn(t.ptr);
   return t.ptr;
}

pipe_resource *
Storage::use(Queue *q, size_t off, size_t n, bool write, bool keep)
{
   const int i = ctx->device_index(q->device);
   pipe_resource *to = res[i];
   if (shared)
      return to;

   const uint32_t bit = 1u << i;
   std::lock_guard<std::mutex> l(m);
   if (!(valid & bit) && !(write && !keep && !off && n == to->width0)) {
      auto upload = [&](const char *data) {
         q->pipe->buffer_subdata(q->pipe, to, PIPE_MAP_WRITE, 0, to->width0, data);
      };
      if (valid & HOST)
         upload(host_ptr);
      else if (!read_valid(q, upload))
         return nullptr;
      valid |= bit;
   }
   if (write)
      valid = user & bit ? user | HOST : bit;
   return to;
}

cl_int
Storage::to_host(Queue *q, bool read, bool write)
{
   if (shared)
      return CL_SUCCESS;
   std::lock_guard<std::mutex> l(m);
   if (read && !(valid & HOST) &&
       !read_valid(q, [&](const char *data) { memcpy(host_ptr, data, svm_size); }))
      return CL_OUT_OF_RESOURCES;
   valid = HOST | user | (write ? 0 : valid);
   return CL_SUCCESS;
}

cl_int
device_upload(Device *d, pipe_resource *res, const void *data, size_t n)
{
   std::lock_guard<std::mutex> l(d->helper_m);
   pipe_context *p = d->helper;
   p->buffer_subdata(p, res, PIPE_MAP_WRITE, 0, n, data);
   return helper_finish(d);
}

cl_int
helper_finish(Device *d)
{
   pipe_context *p = d->helper;
   pipe_fence_handle *fence = nullptr;
   p->flush(p, &fence, 0);
   bool ok = fence && !(p->get_device_reset_status &&
                        p->get_device_reset_status(p) != PIPE_NO_RESET);
   if (ok)
      ok = d->screen->fence_finish(d->screen, nullptr, fence, OS_TIMEOUT_INFINITE);
   if (fence)
      d->screen->fence_reference(d->screen, &fence, nullptr);
   return ok ? CL_SUCCESS : CL_OUT_OF_RESOURCES;
}

static cl_int
create_storage(Context *c, cl_mem_flags flags, size_t size, void *host_ptr, const External &from,
               Ref<Storage> *out)
{
   if (size > UINT32_MAX)
      return CL_OUT_OF_HOST_MEMORY;

   auto s = Ref<Storage>::adopt(new Storage);
   s->ctx = c;
   for (size_t i = 0; i < c->devices.size(); i++) {
      Device *d = c->devices[i];
      pipe_resource tmpl = {};
      tmpl.target = PIPE_BUFFER;
      tmpl.format = PIPE_FORMAT_R8_UNORM;
      tmpl.width0 = size;
      tmpl.height0 = tmpl.depth0 = tmpl.array_size = 1;
      tmpl.bind = PIPE_BIND_GLOBAL;
      if (from.address && d->has_buffer_address())
         tmpl.flags = PIPE_RESOURCE_FLAG_FIXED_ADDRESS;

      pipe_resource *r = from.on ? from.import(d, tmpl) : nullptr;
      if (!from.on && flags & CL_MEM_USE_HOST_PTR && d->has_user_memory()) {
         r = d->screen->resource_from_user_memory(d->screen, &tmpl, host_ptr);
         if (r)
            s->user |= 1u << i;
      }
      if (!r && !from.on) {
         if (flags & CL_MEM_ALLOC_HOST_PTR) {
            tmpl.usage = PIPE_USAGE_STAGING;
            tmpl.flags |= PIPE_RESOURCE_FLAG_MAP_PERSISTENT | PIPE_RESOURCE_FLAG_MAP_COHERENT;
            tmpl.bind |= PIPE_BIND_LINEAR;
         } else if (flags & CL_MEM_IMMUTABLE_EXT) {
            tmpl.usage = PIPE_USAGE_IMMUTABLE;
         }
         r = d->screen->resource_create(d->screen, &tmpl);
      }
      if (!r)
         return CL_OUT_OF_RESOURCES;
      s->res.push_back(r);
      if (host_ptr && !(s->user & (1u << i)))
         if (cl_int err = device_upload(d, r, host_ptr, size))
            return err;
   }

   const uint32_t all = (1u << s->res.size()) - 1;
   s->valid = all;
   if (flags & CL_MEM_USE_HOST_PTR) {
      s->host_ptr = static_cast<char *>(host_ptr);
      s->valid |= Storage::HOST;
   }
   s->imported = from.on;
   s->shared = s->res.size() == 1 || s->user == all || from.on;
   if (from.address) {
      for (size_t i = 0; i < c->devices.size(); i++) {
         pipe_screen *p = c->devices[i]->screen;
         const bool has = c->devices[i]->has_buffer_address();
         s->addresses.push_back(has ? p->resource_get_address(p, s->res[i]) : 0);
      }
      c->address_add(s.get());
   }
   *out = std::move(s);
   return CL_SUCCESS;
}

/* --- buffers -------------------------------------------------------------------------------- */

void
_cl_mem::destroy(_cl_mem *b)
{
   /* First the callbacks: the memory they are about may be used again from here on. */
   for (auto d = b->dtors.rbegin(); d != b->dtors.rend(); ++d)
      d->fn(b, d->data);
   for (Mapping &map : b->maps)
      if (map.shadow)
         free(map.ptr);
   b->type = ObjType::dead;
   b->mem = {};
   b->parent = {};
   b->ctx = {};
   weak_unref(b);
}

void
_cl_mem::weak_ref(_cl_mem *b)
{
   if (b)
      b->weak.fetch_add(1, std::memory_order_relaxed);
}

void
_cl_mem::weak_unref(_cl_mem *b)
{
   if (b && b->weak.fetch_sub(1, std::memory_order_acq_rel) == 1)
      delete b;
}

bool
_cl_mem::try_ref(_cl_mem *b)
{
   uint32_t n = b->refs.load(std::memory_order_relaxed);
   while (n)
      if (b->refs.compare_exchange_weak(n, n + 1, std::memory_order_acquire,
                                        std::memory_order_relaxed))
         return true;
   return false;
}

cl_int
_cl_mem::read(Queue *q, size_t off, void *dst, size_t n)
{
   if (!n)
      return CL_SUCCESS;
   off += offset;
   pipe_resource *r = mem->use(q, off, n, false);
   if (!r)
      return CL_OUT_OF_RESOURCES;
   Transfer t(q->pipe, r, off, n, PIPE_MAP_READ);
   if (!t.ptr)
      return CL_OUT_OF_RESOURCES;
   memmove(dst, t.ptr, n);
   return CL_SUCCESS;
}

cl_int
_cl_mem::write(Queue *q, size_t off, const void *src, size_t n)
{
   if (!n)
      return CL_SUCCESS;
   off += offset;
   pipe_resource *r = mem->use(q, off, n, true);
   if (!r)
      return CL_OUT_OF_RESOURCES;
   q->pipe->buffer_subdata(q->pipe, r, PIPE_MAP_WRITE, off, n, src);
   return CL_SUCCESS;
}

cl_int
_cl_mem::migrate(Queue *q, bool host)
{
   if (!host || direct_on(q->device))
      return (mem->texture ? mem->use_texture(q, false) : mem->use(q, offset, size, false))
                ? CL_SUCCESS
                : CL_MEM_OBJECT_ALLOCATION_FAILURE;
   if (!mem->texture)
      return read(q, 0, host_ptr(), size);
   Mapping all = {};
   all.ptr = host_ptr();
   all.row = image->row;
   all.slice = image->slice;
   std::copy(image->size, image->size + 3, all.part.region);
   return sync_map(q, all, false);
}

/* What the application gets from a map command: its own memory for CL_MEM_USE_HOST_PTR,
 * otherwise a copy that map and unmap keep in step.
 */
char *
_cl_mem::map_add(const Mapping &n)
{
   std::lock_guard<std::mutex> l(m);
   if (n.ptr) {
      for (Mapping &map : maps) {
         if (map.ptr == n.ptr) {
            map.count++;
            map.size = std::max(map.size, n.size);
            for (int i = 0; i < 3; i++)
               map.part.region[i] = std::max(map.part.region[i], n.part.region[i]);
            map.writes |= n.writes;
            return map.ptr;
         }
      }
      maps.push_back(n);
      maps.back().count = 1;
      return n.ptr;
   }
   void *p;
   if (posix_memalign(&p, sizeof(cl_ulong16), n.size))
      return nullptr;
   maps.push_back(n);
   maps.back().ptr = static_cast<char *>(p);
   maps.back().count = 1;
   maps.back().shadow = true;
   return static_cast<char *>(p);
}

bool
_cl_mem::map_remove(char *ptr, Mapping *last)
{
   std::lock_guard<std::mutex> l(m);
   for (size_t i = 0; i < maps.size(); i++) {
      if (maps[i].ptr != ptr || !maps[i].count)
         continue;
      maps[i].count--;
      *last = maps[i];
      if (!last->count && !last->shadow)
         maps.erase(maps.begin() + i);
      return true;
   }
   return false;
}

void
_cl_mem::map_free(char *ptr)
{
   std::lock_guard<std::mutex> l(m);
   for (size_t i = 0; i < maps.size(); i++) {
      if (maps[i].ptr == ptr && maps[i].shadow) {
         free(ptr);
         maps.erase(maps.begin() + i);
         return;
      }
   }
}

/* --- creation ------------------------------------------------------------------------------- */

static bool
several(cl_mem_flags f)
{
   return f & (f - 1);
}

cl_int
check_create_flags(cl_mem_flags f, bool sub)
{
   if (several(f & ACCESS) || several(f & HOST_ACCESS) ||
       several(f & (CL_MEM_ALLOC_HOST_PTR | CL_MEM_USE_HOST_PTR)) ||
       several(f & (CL_MEM_COPY_HOST_PTR | CL_MEM_USE_HOST_PTR)))
      return CL_INVALID_VALUE;
   if (f & CL_MEM_IMMUTABLE_EXT) {
      if (f & (DEVICE_WRITES | CL_MEM_HOST_WRITE_ONLY))
         return CL_INVALID_VALUE;
      if (!sub && !(f & (CL_MEM_COPY_HOST_PTR | CL_MEM_USE_HOST_PTR)))
         return CL_INVALID_VALUE; /* nothing could ever fill it */
   }
   if (f & ~(ACCESS | HOST_ACCESS | HOST_PTR | CL_MEM_KERNEL_READ_AND_WRITE |
             CL_MEM_IMMUTABLE_EXT | CL_MEM_ALLOW_UNRESTRICTED_SIZE_INTEL))
      return CL_INVALID_VALUE;
   return CL_SUCCESS;
}

cl_mem CL_API_CALL
clCreateBufferWithProperties(cl_context c, const cl_mem_properties *props, cl_mem_flags flags,
                             size_t size, void *host_ptr, cl_int *ret)
{
   if (!valid(c))
      return mem_fail(CL_INVALID_CONTEXT, ret);
   if (cl_int err = check_create_flags(flags, false))
      return mem_fail(err, ret);
   if (!size || size > c->max_mem_alloc())
      return mem_fail(CL_INVALID_BUFFER_SIZE, ret);
   if (!host_ptr != !(flags & (CL_MEM_USE_HOST_PTR | CL_MEM_COPY_HOST_PTR)))
      return mem_fail(CL_INVALID_HOST_PTR, ret);
   External from;
   if (cl_int err = from.parse(c, props, flags, host_ptr, false))
      return mem_fail(err, ret);
   return create_buffer(c, flags, size, host_ptr, from, ret);
}

cl_mem
create_buffer(Context *c, cl_mem_flags flags, size_t size, void *host_ptr, External &from, cl_int *ret)
{
   if (size > c->max_mem_alloc())
      return mem_fail(CL_INVALID_BUFFER_SIZE, ret);
   if (from.on) {
      const int64_t whole = from.fd_size();
      if (whole >= 0 && !in_range(from.offset, size, whole))
         return mem_fail(CL_INVALID_BUFFER_SIZE, ret);
   }

   /* The buffer is the SVM memory itself, if all devices can use that. */
   SvmPlace svm;
   if (flags & CL_MEM_USE_HOST_PTR && (svm = c->find_svm(host_ptr))) {
      if (!in_range(svm.offset, size, svm.mem->svm_size))
         return mem_fail(CL_INVALID_BUFFER_SIZE, ret);
      for (const Device *d : c->devices)
         if (d->svm == Svm::none)
            svm = {};
   }

   Ref<Storage> s = svm.mem;
   if (!s)
      if (cl_int err = create_storage(c, flags, from.offset + size, host_ptr, from, &s))
         return mem_fail(err, ret);
   auto *b = new (std::nothrow) Mem;
   if (!b)
      return mem_fail(CL_OUT_OF_HOST_MEMORY, ret);
   b->ctx = Ref<Context>(c);
   b->flags = flags;
   b->size = size;
   b->keep = s->user != 0;
   b->mem = std::move(s);
   b->offset = b->base = svm.offset + from.offset;
   b->address = from.address;
   b->properties = std::move(from.list);
   from.taken();
   if (ret)
      *ret = CL_SUCCESS;
   return b;
}

/* A pipe is a buffer: number and size of packets, where to read, where to write, the packets. */
cl_mem CL_API_CALL
clCreatePipe(cl_context c, cl_mem_flags flags, cl_uint packet, cl_uint max,
             const cl_pipe_properties *props, cl_int *ret)
{
   if (!valid(c))
      return mem_fail(CL_INVALID_CONTEXT, ret);
   bool any = false;
   for (const Device *d : c->devices)
      any |= d->has_pipes();
   if (!any)
      return mem_fail(CL_INVALID_OPERATION, ret);
   constexpr cl_mem_flags can = CL_MEM_READ_WRITE | CL_MEM_HOST_NO_ACCESS;
   if (flags & ~can || (props && *props))
      return mem_fail(CL_INVALID_VALUE, ret);
   /* The places count to twice the number of packets in 32 bits, and no allocation is above 2 GiB. */
   const uint64_t size = PIPE_HEADER + (uint64_t)packet * max;
   if (!packet || packet > PIPE_MAX_PACKET || !max || size > c->max_mem_alloc())
      return mem_fail(CL_INVALID_PIPE_SIZE, ret);

   Ref<Storage> s;
   const cl_uint head[PIPE_HEADER / 4] = {max, packet};
   if (cl_int err = create_storage(c, 0, size, nullptr, {}, &s))
      return mem_fail(err, ret);
   for (size_t i = 0; i < c->devices.size(); i++)
      if (cl_int err = device_upload(c->devices[i], s->res[i], head, sizeof(head)))
         return mem_fail(err, ret);
   auto *b = new (std::nothrow) Mem;
   if (!b)
      return mem_fail(CL_OUT_OF_HOST_MEMORY, ret);
   b->ctx = Ref<Context>(c);
   b->mem_type = CL_MEM_OBJECT_PIPE;
   b->flags = flags ? flags : can;
   b->size = size;
   b->mem = std::move(s);
   b->pipe_packet = packet;
   b->pipe_max = max;
   if (ret)
      *ret = CL_SUCCESS;
   return b;
}

cl_int CL_API_CALL
clGetPipeInfo(cl_mem b, cl_pipe_info name, size_t size, void *value, size_t *size_ret)
{
   const Info out{size, value, size_ret};
   if (!valid(b) || b->mem_type != CL_MEM_OBJECT_PIPE)
      return CL_INVALID_MEM_OBJECT;
   switch (name) {
   case CL_PIPE_PACKET_SIZE:
      return out.put(b->pipe_packet);
   case CL_PIPE_MAX_PACKETS:
      return out.put(b->pipe_max);
   case CL_PIPE_PROPERTIES:
      return out.none();
   default:
      return CL_INVALID_VALUE;
   }
}

cl_mem CL_API_CALL
clCreateBuffer(cl_context c, cl_mem_flags flags, size_t size, void *host_ptr, cl_int *ret)
{
   return clCreateBufferWithProperties(c, nullptr, flags, size, host_ptr, ret);
}

cl_mem CL_API_CALL
clCreateSubBuffer(cl_mem b, cl_mem_flags flags, cl_buffer_create_type type, const void *info,
                  cl_int *ret)
{
   if (!valid_buffer(b) || b->parent)
      return mem_fail(CL_INVALID_MEM_OBJECT, ret);
   if (!flags_fit_parent(b->flags, flags))
      return mem_fail(CL_INVALID_VALUE, ret);
   flags = inherit_flags(b->flags, flags);
   if (cl_int err = check_create_flags(flags, true))
      return mem_fail(err, ret);
   if (type != CL_BUFFER_CREATE_TYPE_REGION || !info)
      return mem_fail(CL_INVALID_VALUE, ret);
   const auto *r = static_cast<const cl_buffer_region *>(info);
   if (!r->size)
      return mem_fail(CL_INVALID_BUFFER_SIZE, ret);
   if (!in_range(r->origin, r->size, b->size))
      return mem_fail(CL_INVALID_VALUE, ret);
   bool aligned = false;
   for (const Device *d : b->ctx->devices)
      aligned |= r->origin % d->base_align() == 0;
   if (!aligned)
      return mem_fail(CL_MISALIGNED_SUB_BUFFER_OFFSET, ret);

   auto *s = new (std::nothrow) Mem;
   if (!s)
      return mem_fail(CL_OUT_OF_HOST_MEMORY, ret);
   s->ctx = b->ctx;
   s->flags = flags;
   s->size = r->size;
   s->base = b->base;
   s->offset = b->offset + r->origin;
   s->parent = Ref<Mem>(b);
   s->mem = b->mem;
   if (ret)
      *ret = CL_SUCCESS;
   return s;
}

cl_int CL_API_CALL
clRetainMemObject(cl_mem b)
{
   return valid(b) ? api_retain(b) : CL_INVALID_MEM_OBJECT;
}

cl_int CL_API_CALL
clReleaseMemObject(cl_mem b)
{
   cl_uint left;
   if (!valid(b))
      return CL_INVALID_MEM_OBJECT;
   if (cl_int err = api_release(b, &left))
      return err;
   if (!left)
      unref(b);
   return CL_SUCCESS;
}

cl_int CL_API_CALL
clSetMemObjectDestructorCallback(cl_mem b, void(CL_CALLBACK *fn)(cl_mem, void *), void *data)
{
   if (!valid(b))
      return CL_INVALID_MEM_OBJECT;
   if (!fn)
      return CL_INVALID_VALUE;
   std::lock_guard<std::mutex> l(b->m);
   b->dtors.push_back({fn, data});
   b->keep = true;
   return CL_SUCCESS;
}

cl_int CL_API_CALL
clGetMemObjectInfo(cl_mem b, cl_mem_info name, size_t size, void *value, size_t *size_ret)
{
   const Info out{size, value, size_ret};
   if (!valid(b))
      return CL_INVALID_MEM_OBJECT;
   switch (name) {
   case CL_MEM_TYPE:
      return out.put(b->mem_type);
   case CL_MEM_FLAGS:
      return out.put(b->flags);
   case CL_MEM_SIZE:
      return out.put(b->size);
   case CL_MEM_HOST_PTR:
      return out.put<void *>(b->host_ptr());
   case CL_MEM_MAP_COUNT: {
      cl_uint n = 0;
      std::lock_guard<std::mutex> l(b->m);
      for (const Mapping &map : b->maps)
         n += map.count;
      return out.put(n);
   }
   case CL_MEM_REFERENCE_COUNT:
      return out.put<cl_uint>(b->api_refs);
   case CL_MEM_CONTEXT:
      return out.put<cl_context>(b->ctx.get());
   case CL_MEM_ASSOCIATED_MEMOBJECT:
      return out.put<cl_mem>(b->parent.get());
   case CL_MEM_OFFSET:
      return out.put<size_t>(b->image ? 0 : b->offset - b->base);
   case CL_MEM_USES_SVM_POINTER:
   case CL_MEM_USES_SVM_POINTER_ARM:
      return out.flag(b->flags & CL_MEM_USE_HOST_PTR && b->ctx->find_svm(b->host_ptr()));
   case CL_MEM_DEVICE_ADDRESS_EXT: {
      if (!b->address)
         return CL_INVALID_OPERATION;
      /* One for each device of the context, 0 if it has none. */
      std::vector<cl_mem_device_address_ext> a = b->mem->addresses;
      if (a.empty()) /* SVM: the same everywhere */
         a.assign(b->ctx->devices.size(), reinterpret_cast<uintptr_t>(b->host_ptr()));
      return out.array(a);
   }
   case CL_MEM_PROPERTIES:
      return out.array(b->properties);
   default:
      return CL_INVALID_VALUE;
   }
}

/* --- read, write, copy, fill ---------------------------------------------------------------- */

cl_int CL_API_CALL
clEnqueueReadBuffer(cl_command_queue q, cl_mem b, cl_bool block, size_t off, size_t n, void *ptr,
                    cl_uint nw, const cl_event *wait, cl_event *ev)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   if (!valid_buffer(b))
      return CL_INVALID_MEM_OBJECT;
   if (!is_bool(block))
      return CL_INVALID_VALUE;
   if (cl_int err = wait_list_check(q, nw, wait))
      return err;
   if (!in_range(off, n, b->size) || !ptr)
      return CL_INVALID_VALUE;
   if (cl_int err = check_on_queue(q, b))
      return err;
   if (cl_int err = check_host_access(b, false))
      return err;
   return enqueue(q, CL_COMMAND_READ_BUFFER, {nw, wait}, ev, block, CMD_HOST, {b},
                  [=](Queue *on) { return b->read(on, off, ptr, n); });
}

cl_int CL_API_CALL
clEnqueueWriteBuffer(cl_command_queue q, cl_mem b, cl_bool block, size_t off, size_t n,
                     const void *ptr, cl_uint nw, const cl_event *wait, cl_event *ev)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   if (!valid_buffer(b))
      return CL_INVALID_MEM_OBJECT;
   if (!is_bool(block))
      return CL_INVALID_VALUE;
   if (cl_int err = wait_list_check(q, nw, wait))
      return err;
   if (!in_range(off, n, b->size) || !ptr)
      return CL_INVALID_VALUE;
   if (cl_int err = check_on_queue(q, b))
      return err;
   if (cl_int err = check_host_access(b, true))
      return err;
   return enqueue(q, CL_COMMAND_WRITE_BUFFER, {nw, wait}, ev, block, CMD_HOST, {b},
                  [=](Queue *on) { return b->write(on, off, ptr, n); });
}

cl_int CL_API_CALL
clEnqueueCopyBuffer(cl_command_queue q, cl_mem src, cl_mem dst, size_t src_off, size_t dst_off,
                    size_t n, cl_uint nw, const cl_event *wait, cl_event *ev)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   if (!valid_buffer(src) || !valid_buffer(dst))
      return CL_INVALID_MEM_OBJECT;
   if (cl_int err = wait_list_check(q, nw, wait))
      return err;
   if (cl_int err = check_on_queue(q, src))
      return err;
   if (cl_int err = check_on_queue(q, dst))
      return err;
   if (dst->flags & CL_MEM_IMMUTABLE_EXT)
      return CL_INVALID_OPERATION;
   if (!in_range(src_off, n, src->size) || !in_range(dst_off, n, dst->size))
      return CL_INVALID_VALUE;
   if (src->mem.get() == dst->mem.get()) {
      const size_t s = src_off + src->offset, d = dst_off + dst->offset;
      if (s < d + n && d < s + n)
         return CL_MEM_COPY_OVERLAP;
   }
   return enqueue(q, CL_COMMAND_COPY_BUFFER, {nw, wait}, ev, false, 0, {src, dst},
                  [=](Queue *on) -> cl_int {
                     if (!n)
                        return CL_SUCCESS;
                     const size_t so = src_off + src->offset, to = dst_off + dst->offset;
                     pipe_resource *s = src->mem->use(on, so, n, false);
                     pipe_resource *d = dst->mem->use(on, to, n, true);
                     if (!s || !d)
                        return CL_OUT_OF_RESOURCES;
                     copy_range(on, d, to, s, so, n);
                     return CL_SUCCESS;
                  });
}

cl_int CL_API_CALL
clEnqueueFillBuffer(cl_command_queue q, cl_mem b, const void *pattern, size_t psize, size_t off,
                    size_t n, cl_uint nw, const cl_event *wait, cl_event *ev)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   if (!valid_buffer(b))
      return CL_INVALID_MEM_OBJECT;
   if (cl_int err = wait_list_check(q, nw, wait))
      return err;
   if (b->flags & CL_MEM_IMMUTABLE_EXT)
      return CL_INVALID_OPERATION;
   if (!in_range(off, n, b->size))
      return CL_INVALID_VALUE;
   if (!pattern || !psize || psize & (psize - 1) || psize > 128 || off % psize || n % psize)
      return CL_INVALID_VALUE;
   if (cl_int err = check_on_queue(q, b))
      return err;

   const Fill fill(q, pattern, psize, off + b->offset, n);
   return enqueue(q, CL_COMMAND_FILL_BUFFER, {nw, wait}, ev, false, fill.flags(), {b},
                  [=](Queue *on) -> cl_int {
                     const size_t at = off + b->offset;
                     return n ? fill.run(on, b->mem->use(on, at, n, true), at, n) : CL_SUCCESS;
                  });
}

/* --- rectangles ----------------------------------------------------------------------------- */

/* Fills in the pitches that are 0. loose is the rule of the specification for host reads and
 * writes: a slice pitch is only wrong if it is too small and no multiple of the row pitch.
 */
static bool
rect_init(Rect *r, const size_t *origin, const Vec3 &region, size_t row, size_t slice, bool loose)
{
   if (row && row < region[0])
      return false;
   row = row ? row : region[0];
   size_t min_slice;
   if (!mul(region[1], row, &min_slice))
      return false;
   if (slice) {
      const bool small = slice < min_slice, odd = slice % row;
      if (loose ? small && odd : small || odd)
         return false;
   }
   *r = {{{origin[0], origin[1], origin[2]}}, row, slice ? slice : min_slice};
   return true;
}

/* One past the last byte of the region. */
static bool
rect_end(const Rect &r, const Vec3 &region, size_t *end)
{
   size_t x, y, z;
   return add(r.origin[0], region[0], &x) && add(r.origin[1], region[1] - 1, &y) &&
          add(r.origin[2], region[2] - 1, &z) && mul(y, r.row, &y) && mul(z, r.slice, &z) &&
          add(x, y, &x) && add(x, z, end);
}

static cl_int
host_rect(cl_command_queue q, cl_mem b, cl_bool block, const size_t *buf_origin,
          const size_t *host_origin, const size_t *reg, size_t buf_row, size_t buf_slice,
          size_t host_row, size_t host_slice, char *ptr, cl_uint nw, const cl_event *wait,
          cl_event *ev, bool write)
{
   if (!is_bool(block))
      return CL_INVALID_VALUE;
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   if (!valid_buffer(b))
      return CL_INVALID_MEM_OBJECT;
   if (cl_int err = wait_list_check(q, nw, wait))
      return err;
   if (cl_int err = check_host_access(b, write))
      return err;
   if (!buf_origin || !host_origin || !reg || !ptr || !reg[0] || !reg[1] || !reg[2])
      return CL_INVALID_VALUE;

   const Vec3 region = {{reg[0], reg[1], reg[2]}};
   Rect buf, host;
   size_t end;
   if (!rect_init(&buf, buf_origin, region, buf_row, buf_slice, true) ||
       !rect_init(&host, host_origin, region, host_row, host_slice, true) ||
       !rect_end(buf, region, &end) || end > b->size)
      return CL_INVALID_VALUE;
   if (cl_int err = check_on_queue(q, b))
      return err;

   return enqueue(q, write ? CL_COMMAND_WRITE_BUFFER_RECT : CL_COMMAND_READ_BUFFER_RECT,
                  {nw, wait}, ev, block, CMD_HOST, {b}, [=](Queue *on) -> cl_int {
                     const size_t start = buf.at(0, 0), n = end - start;
                     const size_t at = b->offset + start;
                     /* Between the rows the old content must stay, so never a whole write. */
                     if (write && !b->mem->use(on, 0, 0, false))
                        return CL_OUT_OF_RESOURCES;
                     pipe_resource *r = b->mem->use(on, at, n, write);
                     if (!r)
                        return CL_OUT_OF_RESOURCES;
                     /* Without a discard flag the bytes between the rows stay as they are. */
                     Transfer t(on->pipe, r, at, n, write ? PIPE_MAP_WRITE : PIPE_MAP_READ);
                     if (!t.ptr)
                        return CL_OUT_OF_RESOURCES;
                     char *base = t.ptr - start;
                     for_rows(region, buf, host, [&](size_t i, size_t j, size_t len) {
                        if (write)
                           memcpy(base + i, ptr + j, len);
                        else
                           memcpy(ptr + j, base + i, len);
                     });
                     return CL_SUCCESS;
                  });
}

cl_int CL_API_CALL
clEnqueueReadBufferRect(cl_command_queue q, cl_mem b, cl_bool block, const size_t *buf_origin,
                        const size_t *host_origin, const size_t *region, size_t buf_row,
                        size_t buf_slice, size_t host_row, size_t host_slice, void *ptr,
                        cl_uint nw, const cl_event *wait, cl_event *ev)
{
   return host_rect(q, b, block, buf_origin, host_origin, region, buf_row, buf_slice, host_row,
                    host_slice, static_cast<char *>(ptr), nw, wait, ev, false);
}

cl_int CL_API_CALL
clEnqueueWriteBufferRect(cl_command_queue q, cl_mem b, cl_bool block, const size_t *buf_origin,
                         const size_t *host_origin, const size_t *region, size_t buf_row,
                         size_t buf_slice, size_t host_row, size_t host_slice, const void *ptr,
                         cl_uint nw, const cl_event *wait, cl_event *ev)
{
   return host_rect(q, b, block, buf_origin, host_origin, region, buf_row, buf_slice, host_row,
                    host_slice, static_cast<char *>(const_cast<void *>(ptr)), nw, wait, ev, true);
}

/* "Checking for Memory Copy Overlap" in the appendix of the specification, with the offsets of
 * sub-buffers added.
 */
static bool
rects_overlap(const Rect &s, size_t s_off, const Rect &d, size_t d_off, const Vec3 &r)
{
   const size_t row = s.row, slice = s.slice;
   const size_t block = (r[2] - 1) * slice + (r[1] - 1) * row + r[0];
   const size_t s0 = s.at(0, 0) + s_off, d0 = d.origin[2] * slice + d.origin[1] * row +
                                              d.origin[0] + d_off;
   if (d0 + block <= s0 || s0 + block <= d0)
      return false;

   const auto in_gap = [](size_t a, size_t b, size_t len, size_t pitch) {
      return (b >= a + len && b + len <= a + pitch) || (a >= b + len && a + len <= b + pitch);
   };
   if (in_gap((s.origin[0] + s_off) % row, (d.origin[0] + d_off) % row, r[0], row))
      return false;
   if (in_gap((s.origin[1] * row + s.origin[0] + s_off) % slice,
              (d.origin[1] * row + d.origin[0] + d_off) % slice, (r[1] - 1) * row + r[0], slice))
      return false;
   return true;
}

cl_int CL_API_CALL
clEnqueueCopyBufferRect(cl_command_queue q, cl_mem src, cl_mem dst, const size_t *src_origin,
                        const size_t *dst_origin, const size_t *reg, size_t src_row,
                        size_t src_slice, size_t dst_row, size_t dst_slice, cl_uint nw,
                        const cl_event *wait, cl_event *ev)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   if (!valid_buffer(src) || !valid_buffer(dst))
      return CL_INVALID_MEM_OBJECT;
   if (cl_int err = wait_list_check(q, nw, wait))
      return err;
   if (!src_origin || !dst_origin || !reg || !reg[0] || !reg[1] || !reg[2])
      return CL_INVALID_VALUE;
   if (dst->flags & CL_MEM_IMMUTABLE_EXT)
      return CL_INVALID_OPERATION;

   const Vec3 region = {{reg[0], reg[1], reg[2]}};
   Rect s, d;
   size_t s_end, d_end;
   if (!rect_init(&s, src_origin, region, src_row, src_slice, false) ||
       !rect_init(&d, dst_origin, region, dst_row, dst_slice, false))
      return CL_INVALID_VALUE;
   if (src == dst && s.slice != d.slice && s.row != d.row)
      return CL_INVALID_VALUE;
   if (!rect_end(s, region, &s_end) || s_end > src->size || !rect_end(d, region, &d_end) ||
       d_end > dst->size)
      return CL_INVALID_VALUE;
   if (src->mem.get() == dst->mem.get() && rects_overlap(s, src->offset, d, dst->offset, region))
      return CL_MEM_COPY_OVERLAP;
   if (cl_int err = check_on_queue(q, src))
      return err;
   if (cl_int err = check_on_queue(q, dst))
      return err;

   return enqueue(q, CL_COMMAND_COPY_BUFFER_RECT, {nw, wait}, ev, false, 0, {src, dst},
                  [=](Queue *on) -> cl_int {
                     const size_t s0 = s.at(0, 0), d0 = d.at(0, 0);
                     pipe_resource *from =
                        src->mem->use(on, src->offset + s0, s_end - s0, false);
                     /* Between the rows the old content must stay, so never a whole write. */
                     if (!dst->mem->use(on, 0, 0, false))
                        return CL_OUT_OF_RESOURCES;
                     pipe_resource *to = dst->mem->use(on, dst->offset + d0, d_end - d0, true);
                     if (!from || !to)
                        return CL_OUT_OF_RESOURCES;
                     for_rows(region, s, d, [&](size_t i, size_t j, size_t len) {
                        copy_range(on, to, dst->offset + j, from, src->offset + i, len);
                     });
                     return CL_SUCCESS;
                  });
}

/* --- map ------------------------------------------------------------------------------------- */

void *CL_API_CALL
clEnqueueMapBuffer(cl_command_queue q, cl_mem b, cl_bool block, cl_map_flags flags, size_t off,
                   size_t n, cl_uint nw, const cl_event *wait, cl_event *ev, cl_int *ret)
{
   char *ptr = nullptr;
   cl_int err = CL_SUCCESS;
   if (!valid(q))
      err = CL_INVALID_COMMAND_QUEUE;
   else if (!valid_buffer(b))
      err = CL_INVALID_MEM_OBJECT;
   else if (!is_bool(block))
      err = CL_INVALID_VALUE;
   else if ((err = wait_list_check(q, nw, wait)))
      ;
   else if ((err = check_map_flags(b, flags)))
      ;
   else if (!n || !in_range(off, n, b->size))
      err = CL_INVALID_VALUE;
   else if ((err = check_on_queue(q, b)))
      ;
   else {
      Mapping map = {};
      map.ptr = b->host_ptr() ? b->host_ptr() + off : nullptr;
      map.offset = off;
      map.size = n;
      map.writes = flags != CL_MAP_READ;
      ptr = b->map_add(map);
      if (!ptr)
         err = CL_MAP_FAILURE;
   }
   if (ptr) {
      const bool load = flags != CL_MAP_WRITE_INVALIDATE_REGION;
      char *const to = ptr;
      err = enqueue(q, CL_COMMAND_MAP_BUFFER, {nw, wait}, ev, block, load ? CMD_HOST : 0, {b},
                    [=](Queue *on) -> cl_int {
                       if (!load)
                          return CL_SUCCESS;
                       /* The device works in the application's memory: nothing to copy. */
                       if (b->direct_on(on->device))
                          return b->mem->use(on, b->offset + off, n, false) ? CL_SUCCESS
                                                                            : CL_OUT_OF_RESOURCES;
                       return b->read(on, off, to, n);
                    });
      if (err) {
         Mapping last;
         if (b->map_remove(ptr, &last) && !last.count)
            b->map_free(ptr);
         ptr = nullptr;
      }
   }
   if (ret)
      *ret = err;
   return ptr;
}

cl_int CL_API_CALL
clEnqueueUnmapMemObject(cl_command_queue q, cl_mem b, void *mapped, cl_uint nw,
                        const cl_event *wait, cl_event *ev)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   if (!valid(b))
      return CL_INVALID_MEM_OBJECT;
   if (cl_int err = wait_list_check(q, nw, wait))
      return err;
   if (b->ctx.get() != q->context.get())
      return CL_INVALID_CONTEXT;
   Mapping map;
   if (!b->map_remove(static_cast<char *>(mapped), &map))
      return CL_INVALID_VALUE;

   const bool store = !map.count && map.writes;
   const bool direct = b->direct_on(q->device);
   return enqueue(q, CL_COMMAND_UNMAP_MEM_OBJECT, {nw, wait}, ev, false,
                  store && !direct ? CMD_HOST : 0, {b},
                  [=](Queue *on) -> cl_int {
                     cl_int err = CL_SUCCESS;
                     if (store && direct) /* only tell the other devices */
                        err = b->mem->use(on, b->offset + map.offset, map.size, true)
                                 ? CL_SUCCESS
                                 : CL_OUT_OF_RESOURCES;
                     else if (store)
                        err = b->image ? b->sync_map(on, map, true)
                                       : b->write(on, map.offset, map.ptr, map.size);
                     if (!map.count && map.shadow)
                        b->map_free(map.ptr);
                     return err;
                  });
}

static cl_int
migrate(cl_command_type type, cl_mem_migration_flags known, cl_command_queue q, cl_uint n,
        const cl_mem *list, cl_mem_migration_flags flags, cl_uint nw, const cl_event *wait,
        cl_event *ev)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   if (cl_int err = wait_list_check(q, nw, wait))
      return err;
   if (!n || !list)
      return CL_INVALID_VALUE;
   for (cl_uint i = 0; i < n; i++)
      if (!valid(list[i]))
         return CL_INVALID_MEM_OBJECT;
   for (cl_uint i = 0; i < n; i++)
      if (list[i]->ctx.get() != q->context.get())
         return CL_INVALID_CONTEXT;
   if (flags & ~known)
      return CL_INVALID_VALUE;
   /* To a device: only a second one with its own memory needs a copy. To the host: what a map would
    * bring to the application's memory. Everything else is where both can use it.
    */
   const bool host = flags & CL_MIGRATE_MEM_OBJECT_HOST;
   std::vector<Ref<Mem>> move;
   if (!(flags & CL_MIGRATE_MEM_OBJECT_CONTENT_UNDEFINED))
      for (cl_uint i = 0; i < n; i++)
         if (list[i]->mem && (host ? !!list[i]->mem->host_ptr : !list[i]->mem->shared))
            move.push_back(Ref<Mem>(list[i]));
   return enqueue(q, type, {nw, wait}, ev, false, host && !move.empty() ? CMD_HOST : 0, {},
                  [move, host](Queue *on) -> cl_int {
                     for (const Ref<Mem> &b : move)
                        if (cl_int err = b->migrate(on, host))
                           return err;
                     return CL_SUCCESS;
                  });
}

cl_int CL_API_CALL
clEnqueueMigrateMemObjects(cl_command_queue q, cl_uint n, const cl_mem *list,
                           cl_mem_migration_flags flags, cl_uint nw, const cl_event *wait,
                           cl_event *ev)
{
   return migrate(CL_COMMAND_MIGRATE_MEM_OBJECTS,
                  CL_MIGRATE_MEM_OBJECT_HOST | CL_MIGRATE_MEM_OBJECT_CONTENT_UNDEFINED, q, n, list,
                  flags, nw, wait, ev);
}

cl_int CL_API_CALL
clEnqueueMigrateMemObjectEXT(cl_command_queue q, cl_uint n, const cl_mem *list,
                             cl_mem_migration_flags_ext flags, cl_uint nw, const cl_event *wait,
                             cl_event *ev)
{
   return migrate(CL_COMMAND_MIGRATE_MEM_OBJECT_EXT, CL_MIGRATE_MEM_OBJECT_HOST_EXT, q, n, list,
                  flags, nw, wait, ev);
}
