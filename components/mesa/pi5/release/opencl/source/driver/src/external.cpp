/*
 * Copyright 2020 Red Hat.
 * SPDX-License-Identifier: MIT
 *
 * Memory of other APIs: cl_khr_external_memory and cl_arm_import_memory. Ported from rusticl
 * api/memory.rs, core/context.rs and mesa/pipe/screen.rs.
 */
#include "memory.h"

#include <unistd.h>

#include "drm-uapi/drm_fourcc.h"

cl_int
External::parse(Context *c, const cl_mem_properties *props, cl_mem_flags flags, const void *host_ptr,
                bool image)
{
   if (!props)
      return CL_SUCCESS;
   const cl_mem_properties *p = props;
   std::vector<cl_mem_properties> seen;
   bool listed = false;
   uint32_t wanted = 0;
   while (*p) {
      const cl_mem_properties key = *p++;
      if (std::find(seen.begin(), seen.end(), key) != seen.end())
         return CL_INVALID_PROPERTY;
      seen.push_back(key);
      switch (key) {
      case CL_EXTERNAL_MEMORY_HANDLE_DMA_BUF_KHR:
      case CL_EXTERNAL_MEMORY_HANDLE_OPAQUE_FD_KHR:
         if (on)
            return CL_INVALID_PROPERTY;
         if (host_ptr)
            return CL_INVALID_HOST_PTR;
         if (flags & HOST_PTR)
            return CL_INVALID_VALUE;
         if (*p > INT32_MAX)
            return CL_INVALID_VALUE;
         on = true;
         opaque = key == CL_EXTERNAL_MEMORY_HANDLE_OPAQUE_FD_KHR;
         h.type = WINSYS_HANDLE_TYPE_FD;
         h.handle = *p++;
         h.modifier = DRM_FORMAT_MOD_LINEAR;
         break;
      case CL_MEM_DEVICE_HANDLE_LIST_KHR:
         listed = true;
         for (; *p; p++) {
            Device *d = reinterpret_cast<Device *>(static_cast<uintptr_t>(*p));
            const int i = c->device_index(d);
            if (i < 0)
               return CL_INVALID_DEVICE;
            wanted |= 1u << i;
         }
         p++;
         break;
      case CL_MEM_DEVICE_PRIVATE_ADDRESS_EXT:
         if (image)
            return CL_INVALID_PROPERTY;
         if (std::none_of(c->devices.begin(), c->devices.end(),
                          [](const Device *d) { return d->has_buffer_address(); }))
            return CL_INVALID_OPERATION;
         if (*p > CL_TRUE)
            return CL_INVALID_VALUE;
         address = *p++;
         break;
      default:
         return CL_INVALID_PROPERTY;
      }
   }
   list.assign(props, p + 1);
   if (listed && (!on || !wanted))
      return on ? CL_INVALID_DEVICE : CL_INVALID_PROPERTY; /* says nothing without a handle */
   /* Every device of the context has to reach the memory, also those that are not in the list:
    * there is no other place that its content could come from.
    */
   return on ? check_devices(c) : CL_SUCCESS;
}

cl_int
External::check_devices(const Context *c) const
{
   for (const Device *d : c->devices)
      if (!d->has_memory_import() || (opaque && !d->has_opaque_fd()))
         return CL_INVALID_DEVICE;
   return CL_SUCCESS;
}

/* What the kernel says about the size. -1: it does not say, or fd is none. */
int64_t
External::fd_size() const
{
   return lseek(static_cast<int>(h.handle), 0, SEEK_END);
}

void
External::taken()
{
   if (on && owned)
      close(static_cast<int>(h.handle));
}

pipe_resource *
External::import(Device *d, const pipe_resource &tmpl) const
{
   winsys_handle w = h; /* the driver may write to it */
   w.format = tmpl.format;
   return d->screen->resource_from_handle(d->screen, &tmpl, &w, 0);
}

static cl_int
enqueue_external(cl_command_type type, cl_command_queue q, cl_uint n, const cl_mem *list, cl_uint nw,
                 const cl_event *wait, cl_event *ev)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   if (cl_int err = wait_list_check(q, nw, wait))
      return err;
   if (!n != !list)
      return CL_INVALID_VALUE;
   for (cl_uint i = 0; i < n; i++)
      if (!valid(list[i]) || !list[i]->mem->imported)
         return CL_INVALID_MEM_OBJECT;
   for (cl_uint i = 0; i < n; i++)
      if (list[i]->ctx.get() != q->context.get())
         return CL_INVALID_CONTEXT;
   return exchange(q, type, n, list, nw, wait, ev);
}

cl_int
exchange(Queue *q, cl_command_type type, cl_uint n, const cl_mem *list, cl_uint nw,
         const cl_event *wait, cl_event *ev)
{
   /* The kernel orders the work on both sides, once it has it. Drivers also refresh their own copies
    * of images from other APIs at a flush.
    */
   return enqueue(q, type, {nw, wait}, ev, false, 0, {list, n}, [](Queue *on) {
      on->batch();
      on->flush_ctx();
      return on->error.load(std::memory_order_relaxed);
   });
}

extern "C" cl_int CL_API_CALL
clEnqueueAcquireExternalMemObjectsKHR(cl_command_queue q, cl_uint n, const cl_mem *list, cl_uint nw,
                                      const cl_event *wait, cl_event *ev)
{
   return enqueue_external(CL_COMMAND_ACQUIRE_EXTERNAL_MEM_OBJECTS_KHR, q, n, list, nw, wait, ev);
}

extern "C" cl_int CL_API_CALL
clEnqueueReleaseExternalMemObjectsKHR(cl_command_queue q, cl_uint n, const cl_mem *list, cl_uint nw,
                                      const cl_event *wait, cl_event *ev)
{
   return enqueue_external(CL_COMMAND_RELEASE_EXTERNAL_MEM_OBJECTS_KHR, q, n, list, nw, wait, ev);
}

extern "C" cl_mem CL_API_CALL
clImportMemoryARM(cl_context c, cl_mem_flags flags, const cl_import_properties_arm *props,
                  void *memory, size_t size, cl_int *ret)
{
   if (!valid(c))
      return mem_fail(CL_INVALID_CONTEXT, ret);
   if (!size)
      return mem_fail(CL_INVALID_BUFFER_SIZE, ret);
   if (!memory)
      return mem_fail(CL_INVALID_VALUE, ret);
   if (flags & ~(ACCESS | HOST_ACCESS | CL_MEM_USE_HOST_PTR))
      return mem_fail(CL_INVALID_VALUE, ret);
   flags &= ~(cl_mem_flags)CL_MEM_USE_HOST_PTR; /* allowed, but without a meaning */
   if (cl_int err = check_create_flags(flags, false))
      return mem_fail(err, ret);
   cl_import_properties_arm type = CL_IMPORT_TYPE_HOST_ARM;
   for (const cl_import_properties_arm *p = props; p && *p; p += 2) {
      if (p[0] == CL_IMPORT_TYPE_ARM)
         type = p[1];
      else if (p[0] != CL_IMPORT_DMA_BUF_DATA_CONSISTENCY_WITH_HOST_ARM || p[1] < 0 || p[1] > 1)
         return mem_fail(CL_INVALID_PROPERTY, ret);
      /* That consistency is what every map gives. */
   }
   if (type != CL_IMPORT_TYPE_DMA_BUF_ARM)
      return mem_fail(CL_INVALID_PROPERTY, ret);

   External from;
   if (cl_int err = from.check_devices(c))
      return mem_fail(err, ret);
   int fd;
   memcpy(&fd, memory, sizeof(fd));
   from.on = true;
   from.owned = false; /* the extension does not take it from the application */
   from.h.type = WINSYS_HANDLE_TYPE_FD;
   from.h.handle = fd;
   from.h.modifier = DRM_FORMAT_MOD_LINEAR;
   if (from.fd_size() < 0)
      return mem_fail(CL_INVALID_OPERATION, ret);
   return create_buffer(c, flags, size, nullptr, from, ret);
}
