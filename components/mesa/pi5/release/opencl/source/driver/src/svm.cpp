/*
 * Copyright 2020 Red Hat.
 * SPDX-License-Identifier: MIT
 *
 * Shared virtual memory and device addresses: pointers instead of memory objects. Ported from
 * rusticl core/context.rs, core/platform.rs and the SVM parts of api/memory.rs.
 *
 * An SVM pointer is the same number for the processor and all devices. There are three ways:
 *  - system: the device can use all memory of the process;
 *  - placed: the kernel driver chooses the address of a buffer (V3D). The processor's side is mapped
 *    at that address, and is the buffer itself if the driver can export it;
 *  - managed: we choose the address for both.
 */
#include "memory.h"

#include <cstdlib>
#include <sys/mman.h>
#include <unistd.h>

#include "frontend/winsys_handle.h"
#include "util/u_inlines.h"
#include "util/u_math.h"
#include "util/vma.h"

/* Without it (Linux before 4.17, other systems) the address is a hint, and we look at the result. */
#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0
#endif

/* Of the processor: 16 KiB on some systems (the Raspberry Pi 5's own kernel). GPUs use 4 KiB. */
static size_t
page_size()
{
   static const size_t size = std::max<long>(sysconf(_SC_PAGESIZE), 0x1000);
   return size;
}

/* --- devices -------------------------------------------------------------------------------- */

/* The addresses that managed devices leave to us. */
static struct {
   std::mutex m;
   util_vma_heap heap;
} vm;

void
svm_setup(const std::vector<Device *> &devices)
{
   if (sizeof(void *) != 8)
      return;
   std::vector<Device *> managed;
   uint64_t min = 0, max = UINT64_MAX;
   for (Device *d : devices) {
      const pipe_screen *s = d->screen;
      d->svm = Svm::none;
      if (d->caps().system_svm) {
         d->svm = Svm::system;
      } else if (s->resource_assign_vma && s->alloc_vm && s->free_vm) {
         if (!d->caps().min_vma || !d->caps().max_vma)
            continue;
         managed.push_back(d);
         min = std::max<uint64_t>(min, d->caps().min_vma);
         max = std::min<uint64_t>(max, d->caps().max_vma);
      } else if (s->resource_get_address && d->compute().svm_device_placed) {
         d->svm = Svm::placed;
      }
   }
   if (managed.empty())
      return;

   /* An eighth of what there is, in the range that starts at its own size. */
   const uint64_t size = util_next_power_of_two64(max / 8);
   if (!size || min > size)
      return;
   std::vector<pipe_vm_allocation *> got;
   for (Device *d : managed) {
      pipe_vm_allocation *a = d->screen->alloc_vm(d->screen, size, size);
      if (!a) {
         for (size_t i = 0; i < got.size(); i++)
            managed[i]->screen->free_vm(managed[i]->screen, got[i]);
         return;
      }
      got.push_back(a); /* for as long as the process lives, like the devices */
   }
   util_vma_heap_init(&vm.heap, size, size);
   for (Device *d : managed)
      d->svm = Svm::managed;
}

/* --- allocations ---------------------------------------------------------------------------- */

static pipe_resource *
create_buffer(Device *d, size_t size, unsigned flags, void *user)
{
   pipe_resource t = {};
   t.target = PIPE_BUFFER;
   t.format = PIPE_FORMAT_R8_UNORM;
   t.width0 = size;
   t.height0 = t.depth0 = t.array_size = 1;
   t.bind = PIPE_BIND_GLOBAL;
   t.flags = flags;
   return user ? d->screen->resource_from_user_memory(d->screen, &t, user)
               : d->screen->resource_create(d->screen, &t);
}

static void *
map_at(uint64_t address, size_t size, int flags, int fd)
{
   void *want = reinterpret_cast<void *>(address);
   void *p = mmap(want, size, PROT_READ | PROT_WRITE, flags | MAP_FIXED_NOREPLACE, fd, 0);
   if (p == want)
      return p;
   if (p != MAP_FAILED)
      munmap(p, size);
   return nullptr;
}

static void *
map_private(uint64_t address, size_t size)
{
   return map_at(address, size, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1);
}

/* The pages of the buffer itself. */
static void *
map_buffer(Device *d, pipe_resource *r, uint64_t address, size_t size)
{
   if (!d->svm_shares_pages())
      return nullptr;
   winsys_handle h = {};
   h.type = WINSYS_HANDLE_TYPE_FD;
   if (!d->screen->resource_get_handle(d->screen, nullptr, r, &h,
                                       PIPE_HANDLE_USAGE_FRAMEBUFFER_WRITE |
                                          PIPE_HANDLE_USAGE_SHADER_WRITE))
      return nullptr;
   const int fd = h.handle;
   if (fd < 0)
      return nullptr;
   void *p = h.offset ? nullptr : map_at(address, size, MAP_SHARED, fd);
   close(fd);
   return p;
}

/* A buffer whose address is also free in this process. */
static bool
place(Storage *s, Device *d, int index, size_t align)
{
   /* One at a time, or two threads could spoil each other's next address. */
   static std::mutex m;
   std::lock_guard<std::mutex> l(m);
   /* Rejected buffers live until the end, or the driver would give us the same address again. */
   std::vector<pipe_resource *> rejected;
   for (int i = 0; i < 8 && !s->host_ptr; i++) {
      pipe_resource *r = create_buffer(d, s->svm_size, 0, nullptr);
      const uint64_t address = r ? d->screen->resource_get_address(d->screen, r) : 0;
      if (!address) {
         pipe_resource_reference(&r, nullptr);
         break;
      }
      void *p = nullptr;
      if (address % align == 0) {
         p = map_buffer(d, r, address, s->map_size);
         if (p)
            s->user |= 1u << index;
         else
            p = map_private(address, s->map_size);
      }
      if (p) {
         s->host_ptr = static_cast<char *>(p);
         s->res[index] = r;
      } else {
         rejected.push_back(r);
         /* Drivers often go on where the last buffer ends. Let that be a good place. */
         const size_t end = (address + align64(s->svm_size, 0x1000)) % align;
         if (end && align - end <= 1 << 20)
            if (pipe_resource *fill = create_buffer(d, align - end, 0, nullptr))
               rejected.push_back(fill);
      }
   }
   for (pipe_resource *r : rejected)
      pipe_resource_reference(&r, nullptr);
   return s->host_ptr;
}

static Ref<Storage>
allocate(Context *c, size_t size, size_t align, bool fine)
{
   auto s = Ref<Storage>::adopt(new Storage);
   s->ctx = c;
   s->res.resize(c->devices.size());
   s->svm_size = size;
   s->map_size = align64(size, page_size());

   int placed = -1;
   bool managed = false;
   for (size_t i = 0; i < c->devices.size(); i++) {
      managed |= c->devices[i]->svm == Svm::managed;
      if (c->devices[i]->svm == Svm::placed) {
         if (placed >= 0)
            return {}; /* two devices do not choose the same address */
         placed = i;
      }
   }
   if (placed >= 0 && managed)
      return {};

   if (placed >= 0) {
      s->host = Storage::mapped;
      if (!place(s.get(), c->devices[placed], placed, align))
         return {};
   } else if (managed) {
      uint64_t address;
      {
         std::lock_guard<std::mutex> l(vm.m);
         address = util_vma_heap_alloc(&vm.heap, s->map_size, align);
      }
      if (!address)
         return {};
      s->host = Storage::managed;
      s->address = address;
      s->host_ptr = static_cast<char *>(map_private(address, s->map_size));
      if (!s->host_ptr)
         return {};
   } else {
      void *p;
      if (posix_memalign(&p, align, s->map_size))
         return {};
      s->host = Storage::heap;
      s->host_ptr = static_cast<char *>(p);
   }

   uint32_t all = 0;
   for (size_t i = 0; i < c->devices.size(); i++) {
      Device *d = c->devices[i];
      if (d->svm == Svm::none)
         continue;
      all |= 1u << i;
      if (d->svm == Svm::system) {
         s->res[i] = create_buffer(d, size, 0, s->host_ptr);
         s->user |= 1u << i;
      } else if (d->svm == Svm::managed) {
         s->res[i] = create_buffer(d, size, PIPE_RESOURCE_FLAG_FRONTEND_VM, nullptr);
         if (s->res[i] && !d->screen->resource_assign_vma(d->screen, s->res[i], s->address))
            return {};
      }
      if (!s->res[i])
         return {};
   }
   s->shared = s->user == all;
   if (fine && !s->shared)
      return {};
   /* Nothing is in it yet. What the application writes without a map still reaches the devices. */
   s->valid = Storage::HOST | s->user;
   return s;
}

/* Gives back what allocate() took. The resources go first. */
void
svm_release(Storage *s)
{
   if (s->host == Storage::managed)
      for (pipe_resource *r : s->res)
         if (r && r->flags & PIPE_RESOURCE_FLAG_FRONTEND_VM)
            r->screen->resource_assign_vma(r->screen, r, 0);
   for (pipe_resource *&r : s->res)
      pipe_resource_reference(&r, nullptr);
   if (s->host == Storage::heap)
      free(s->host_ptr);
   else if (s->host_ptr)
      munmap(s->host_ptr, s->map_size);
   if (s->host == Storage::managed) {
      std::lock_guard<std::mutex> l(vm.m);
      util_vma_heap_free(&vm.heap, s->address, s->map_size);
   }
}

_cl_context::~_cl_context() = default;

SvmPlace
_cl_context::find_svm(const void *ptr)
{
   if (!pointers.load(std::memory_order_acquire))
      return {};
   std::lock_guard<std::mutex> l(pointer_m);
   auto i = svm.upper_bound(reinterpret_cast<uintptr_t>(ptr));
   if (i == svm.begin())
      return {};
   --i;
   const size_t offset = reinterpret_cast<uintptr_t>(ptr) - i->first;
   if (offset >= i->second->svm_size)
      return {};
   return {i->second, offset};
}

/* --- device addresses ----------------------------------------------------------------------- */

void
_cl_context::address_add(Storage *s)
{
   std::lock_guard<std::mutex> l(pointer_m);
   addressed.push_back(s);
   pointers++;
}

void
_cl_context::address_remove(Storage *s)
{
   std::lock_guard<std::mutex> l(pointer_m);
   addressed.erase(std::find(addressed.begin(), addressed.end(), s));
   pointers--;
}

/* The memory a kernel reaches through this pointer, if we know it. */
Ref<Storage>
_cl_context::find_pointer(const Device *d, uint64_t pointer)
{
   if (SvmPlace p = find_svm(reinterpret_cast<const void *>(pointer)))
      return p.mem;
   const int i = device_index(d);
   std::lock_guard<std::mutex> l(pointer_m);
   for (Storage *s : addressed) {
      const uint64_t a = s->device_address(i);
      if (a && pointer - a < s->res[i]->width0 && s->try_ref())
         return Ref<Storage>::adopt(s);
   }
   return {};
}

/* --- clSVMAlloc, clSVMFree ------------------------------------------------------------------ */

void *CL_API_CALL
clSVMAlloc(cl_context c, cl_svm_mem_flags flags, size_t size, cl_uint align)
{
   if (!valid(c))
      return nullptr;
   const cl_mem_flags access = flags & ACCESS;
   if (access & (access - 1) ||
       flags & ~(ACCESS | CL_MEM_SVM_FINE_GRAIN_BUFFER | CL_MEM_SVM_ATOMICS))
      return nullptr;
   const bool fine = flags & CL_MEM_SVM_FINE_GRAIN_BUFFER;
   if (flags & CL_MEM_SVM_ATOMICS)
      return nullptr; /* no device has them */
   bool any = false;
   for (const Device *d : c->devices)
      any |= d->svm != Svm::none && (!fine || d->svm_shares_pages());
   if (!any || !size || size > c->max_mem_alloc() || size > UINT32_MAX)
      return nullptr;
   if (!align)
      align = sizeof(cl_ulong16);
   if (align & (align - 1))
      return nullptr;

   Ref<Storage> s = allocate(c, size, std::max<size_t>(align, page_size()), fine);
   if (!s)
      return nullptr;
   void *p = s->host_ptr;
   std::lock_guard<std::mutex> l(c->pointer_m);
   c->svm.emplace(reinterpret_cast<uintptr_t>(p), std::move(s));
   c->pointers++;
   return p;
}

void CL_API_CALL
clSVMFree(cl_context c, void *p)
{
   if (!valid(c) || !p)
      return;
   Ref<Storage> s; /* goes after the lock */
   std::lock_guard<std::mutex> l(c->pointer_m);
   auto i = c->svm.find(reinterpret_cast<uintptr_t>(p));
   if (i == c->svm.end())
      return;
   s = std::move(i->second);
   c->svm.erase(i);
   c->pointers--;
}

/* --- commands ------------------------------------------------------------------------------- */

static cl_int
check_queue(cl_command_queue q, cl_uint nw, const cl_event *wait)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   if (cl_int err = wait_list_check(q, nw, wait))
      return err;
   return q->device->svm == Svm::none ? CL_INVALID_OPERATION : CL_SUCCESS;
}

/* Where the range is. Memory we do not know belongs to the application. */
static cl_int
find_range(Queue *q, const void *p, size_t n, SvmPlace *out)
{
   *out = q->context->find_svm(p);
   return *out && !in_range(out->offset, n, out->mem->svm_size) ? CL_INVALID_VALUE : CL_SUCCESS;
}

using FreeFn = void(CL_CALLBACK *)(cl_command_queue, cl_uint, void *[], void *);

static cl_int
svm_free(cl_command_type type, cl_command_queue q, cl_uint n, void *list[], FreeFn fn, void *data,
         cl_uint nw, const cl_event *wait, cl_event *ev)
{
   if (cl_int err = check_queue(q, nw, wait))
      return err;
   if (!n != !list)
      return CL_INVALID_VALUE;
   const std::vector<void *> all(list, list + n); /* the application may reuse its list */
   return enqueue(q, type, {nw, wait}, ev, false, CMD_HOST, {}, [=](Queue *on) -> cl_int {
      if (cl_int err = on->finish_ctx())
         return err;
      std::vector<void *> mine = all;
      if (fn)
         fn(on, n, n ? mine.data() : nullptr, data);
      else
         for (void *p : mine)
            clSVMFree(on->context.get(), p);
      return CL_SUCCESS;
   });
}

static cl_int
svm_memcpy(cl_command_type type, cl_command_queue q, cl_bool block, void *dst, const void *src,
           size_t n, cl_uint nw, const cl_event *wait, cl_event *ev)
{
   if (cl_int err = check_queue(q, nw, wait))
      return err;
   if (!is_bool(block) || !dst || !src)
      return CL_INVALID_VALUE;
   const uintptr_t d = reinterpret_cast<uintptr_t>(dst), s = reinterpret_cast<uintptr_t>(src);
   if (d <= s ? s - d < n : d - s < n)
      return CL_MEM_COPY_OVERLAP;
   SvmPlace to, from;
   cl_int err = find_range(q, dst, n, &to);
   if (!err)
      err = find_range(q, src, n, &from);
   if (err)
      return err;
   const bool gpu = to && from;
   return enqueue(q, type, {nw, wait}, ev, block, gpu ? 0 : CMD_HOST, {}, [=](Queue *on) -> cl_int {
      if (!n)
         return CL_SUCCESS;
      pipe_resource *rf = nullptr, *rt = nullptr;
      if ((from && !(rf = from.mem->use(on, from.offset, n, false))) ||
          (to && !(rt = to.mem->use(on, to.offset, n, true))))
         return CL_OUT_OF_RESOURCES;
      if (gpu) {
         copy_range(on, rt, to.offset, rf, from.offset, n);
      } else if (to) {
         on->pipe->buffer_subdata(on->pipe, rt, PIPE_MAP_WRITE, to.offset, n, src);
      } else if (from) {
         Transfer t(on->pipe, rf, from.offset, n, PIPE_MAP_READ);
         if (!t.ptr)
            return CL_OUT_OF_RESOURCES;
         memcpy(dst, t.ptr, n);
      } else {
         /* A kernel may be writing there. */
         if (cl_int e = on->finish_ctx())
            return e;
         memcpy(dst, src, n);
      }
      return CL_SUCCESS;
   });
}

static cl_int
svm_fill(cl_command_type type, cl_command_queue q, void *ptr, const void *pattern, size_t psize,
         size_t n, cl_uint nw, const cl_event *wait, cl_event *ev)
{
   if (cl_int err = check_queue(q, nw, wait))
      return err;
   if (!ptr || !pattern || !psize || psize & (psize - 1) || psize > 128 || n % psize ||
       reinterpret_cast<uintptr_t>(ptr) % psize)
      return CL_INVALID_VALUE;
   SvmPlace to;
   if (cl_int err = find_range(q, ptr, n, &to))
      return err;
   const Fill fill(q, pattern, psize, to ? to.offset : 1, n);
   return enqueue(q, type, {nw, wait}, ev, false, to ? fill.flags() : CMD_HOST, {},
                  [=](Queue *on) -> cl_int {
                     if (!n)
                        return CL_SUCCESS;
                     if (to)
                        return fill.run(on, to.mem->use(on, to.offset, n, true), to.offset, n);
                     if (cl_int e = on->finish_ctx())
                        return e;
                     fill.write(static_cast<char *>(ptr), n);
                     return CL_SUCCESS;
                  });
}

static cl_int
svm_map(cl_command_type type, cl_command_queue q, cl_bool block, cl_map_flags flags, void *ptr,
        size_t n, cl_uint nw, const cl_event *wait, cl_event *ev)
{
   if (cl_int err = check_queue(q, nw, wait))
      return err;
   if (!is_bool(block) || !ptr || !n)
      return CL_INVALID_VALUE;
   if (cl_int err = check_map_bits(flags))
      return err;
   SvmPlace at;
   if (cl_int err = find_range(q, ptr, n, &at))
      return err;
   /* The devices' own pages need no copy. The event comes after the work before it. */
   const bool copy = at && !at.mem->shared;
   return enqueue(q, type, {nw, wait}, ev, block, copy ? CMD_HOST : 0, {}, [=](Queue *on) -> cl_int {
      if (!copy)
         return CL_SUCCESS;
      const bool all = n == at.mem->svm_size && flags & CL_MAP_WRITE_INVALIDATE_REGION;
      return at.mem->to_host(on, !all, flags & (CL_MAP_WRITE | CL_MAP_WRITE_INVALIDATE_REGION));
   });
}

/* The next use on a device brings the content there. */
static cl_int
svm_unmap(cl_command_type type, cl_command_queue q, void *ptr, cl_uint nw, const cl_event *wait,
          cl_event *ev)
{
   if (cl_int err = check_queue(q, nw, wait))
      return err;
   if (!ptr)
      return CL_INVALID_VALUE;
   return enqueue(q, type, {nw, wait}, ev, false, 0, {}, [](Queue *) { return CL_SUCCESS; });
}

cl_int CL_API_CALL
clEnqueueSVMFree(cl_command_queue q, cl_uint n, void *list[], FreeFn fn, void *data, cl_uint nw,
                 const cl_event *wait, cl_event *ev)
{
   return svm_free(CL_COMMAND_SVM_FREE, q, n, list, fn, data, nw, wait, ev);
}

cl_int CL_API_CALL
clEnqueueSVMFreeARM(cl_command_queue q, cl_uint n, void *list[], FreeFn fn, void *data, cl_uint nw,
                    const cl_event *wait, cl_event *ev)
{
   return svm_free(CL_COMMAND_SVM_FREE_ARM, q, n, list, fn, data, nw, wait, ev);
}

cl_int CL_API_CALL
clEnqueueSVMMemcpy(cl_command_queue q, cl_bool block, void *dst, const void *src, size_t n,
                   cl_uint nw, const cl_event *wait, cl_event *ev)
{
   return svm_memcpy(CL_COMMAND_SVM_MEMCPY, q, block, dst, src, n, nw, wait, ev);
}

cl_int CL_API_CALL
clEnqueueSVMMemcpyARM(cl_command_queue q, cl_bool block, void *dst, const void *src, size_t n,
                      cl_uint nw, const cl_event *wait, cl_event *ev)
{
   return svm_memcpy(CL_COMMAND_SVM_MEMCPY_ARM, q, block, dst, src, n, nw, wait, ev);
}

cl_int CL_API_CALL
clEnqueueSVMMemFill(cl_command_queue q, void *ptr, const void *pattern, size_t psize, size_t n,
                    cl_uint nw, const cl_event *wait, cl_event *ev)
{
   return svm_fill(CL_COMMAND_SVM_MEMFILL, q, ptr, pattern, psize, n, nw, wait, ev);
}

cl_int CL_API_CALL
clEnqueueSVMMemFillARM(cl_command_queue q, void *ptr, const void *pattern, size_t psize, size_t n,
                       cl_uint nw, const cl_event *wait, cl_event *ev)
{
   return svm_fill(CL_COMMAND_SVM_MEMFILL_ARM, q, ptr, pattern, psize, n, nw, wait, ev);
}

cl_int CL_API_CALL
clEnqueueSVMMap(cl_command_queue q, cl_bool block, cl_map_flags flags, void *ptr, size_t n,
                cl_uint nw, const cl_event *wait, cl_event *ev)
{
   return svm_map(CL_COMMAND_SVM_MAP, q, block, flags, ptr, n, nw, wait, ev);
}

cl_int CL_API_CALL
clEnqueueSVMMapARM(cl_command_queue q, cl_bool block, cl_map_flags flags, void *ptr, size_t n,
                   cl_uint nw, const cl_event *wait, cl_event *ev)
{
   return svm_map(CL_COMMAND_SVM_MAP_ARM, q, block, flags, ptr, n, nw, wait, ev);
}

cl_int CL_API_CALL
clEnqueueSVMUnmap(cl_command_queue q, void *ptr, cl_uint nw, const cl_event *wait, cl_event *ev)
{
   return svm_unmap(CL_COMMAND_SVM_UNMAP, q, ptr, nw, wait, ev);
}

cl_int CL_API_CALL
clEnqueueSVMUnmapARM(cl_command_queue q, void *ptr, cl_uint nw, const cl_event *wait, cl_event *ev)
{
   return svm_unmap(CL_COMMAND_SVM_UNMAP_ARM, q, ptr, nw, wait, ev);
}

cl_int CL_API_CALL
clEnqueueSVMMigrateMem(cl_command_queue q, cl_uint n, const void **list, const size_t *sizes,
                       cl_mem_migration_flags flags, cl_uint nw, const cl_event *wait, cl_event *ev)
{
   if (cl_int err = check_queue(q, nw, wait))
      return err;
   if (!n || !list ||
       flags & ~(CL_MIGRATE_MEM_OBJECT_HOST | CL_MIGRATE_MEM_OBJECT_CONTENT_UNDEFINED))
      return CL_INVALID_VALUE;
   std::vector<SvmPlace> all(n);
   std::vector<const void *> ptrs(list, list + n);
   std::vector<size_t> bytes(n);
   for (cl_uint i = 0; i < n; i++) {
      bytes[i] = sizes ? sizes[i] : 0;
      if (find_range(q, list[i], bytes[i], &all[i]) || !all[i])
         return CL_INVALID_VALUE;
      if (!bytes[i]) { /* the whole allocation */
         ptrs[i] = all[i].mem->host_ptr;
         bytes[i] = all[i].mem->svm_size;
      }
   }
   const bool host = flags & CL_MIGRATE_MEM_OBJECT_HOST;
   const bool undefined = flags & CL_MIGRATE_MEM_OBJECT_CONTENT_UNDEFINED;
   return enqueue(q, CL_COMMAND_SVM_MIGRATE_MEM, {nw, wait}, ev, false, host ? CMD_HOST : 0, {},
                  [=](Queue *on) -> cl_int {
                     if (on->device->svm == Svm::system) {
                        if (on->pipe->svm_migrate)
                           on->pipe->svm_migrate(on->pipe, n, ptrs.data(), bytes.data(), !host,
                                                 undefined);
                        return CL_SUCCESS;
                     }
                     if (undefined)
                        return CL_SUCCESS; /* nothing worth a copy */
                     for (const SvmPlace &p : all) {
                        if (host) {
                           if (cl_int err = p.mem->to_host(on, true, false))
                              return err;
                        } else if (!p.mem->use(on, 0, p.mem->svm_size, false)) {
                           return CL_OUT_OF_RESOURCES;
                        }
                     }
                     return CL_SUCCESS;
                  });
}
