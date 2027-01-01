/*
 * Copyright 2020 Red Hat.
 * SPDX-License-Identifier: MIT
 *
 * What buffers and images have in common.
 */
#ifndef GALLIUM_OPENCL_MEMORY_H
#define GALLIUM_OPENCL_MEMORY_H

#include "core.h"

#include "frontend/winsys_handle.h"

inline bool
add(size_t a, size_t b, size_t *r)
{
   return !__builtin_add_overflow(a, b, r);
}

inline bool
mul(size_t a, size_t b, size_t *r)
{
   return !__builtin_mul_overflow(a, b, r);
}

/* off + n <= size, also when the sum does not fit. */
inline bool
in_range(size_t off, size_t n, size_t size)
{
   return n <= size && off <= size - n;
}

/* --- mapped ranges of a resource ------------------------------------------------------------ */

struct Transfer {
   pipe_context *pipe;
   pipe_transfer *t = nullptr;
   char *ptr;

   Transfer(pipe_context *p, pipe_resource *res, size_t off, size_t n, unsigned flags) : pipe(p)
   {
      pipe_box box = {};
      box.x = off;
      box.width = n;
      box.height = 1;
      box.depth = 1;
      ptr = static_cast<char *>(p->buffer_map(p, res, 0, flags, &box, &t));
   }
   Transfer(const Transfer &) = delete;
   ~Transfer()
   {
      if (t)
         pipe->buffer_unmap(pipe, t);
   }
};

/* --- creation ------------------------------------------------------------------------------- */

inline cl_mem
mem_fail(cl_int err, cl_int *ret)
{
   if (ret)
      *ret = err;
   return nullptr;
}

static constexpr cl_mem_flags ACCESS = CL_MEM_READ_WRITE | CL_MEM_WRITE_ONLY | CL_MEM_READ_ONLY;
static constexpr cl_mem_flags HOST_ACCESS =
   CL_MEM_HOST_WRITE_ONLY | CL_MEM_HOST_READ_ONLY | CL_MEM_HOST_NO_ACCESS;
static constexpr cl_mem_flags HOST_PTR =
   CL_MEM_USE_HOST_PTR | CL_MEM_ALLOC_HOST_PTR | CL_MEM_COPY_HOST_PTR;
static constexpr cl_mem_flags DEVICE_WRITES = CL_MEM_READ_WRITE | CL_MEM_WRITE_ONLY;

/* Where the memory of a new object comes from, if not from us, and the other properties. */
struct External {
   bool on = false;
   bool opaque = false;
   bool owned = true; /* the file descriptor becomes ours */
   bool address = false; /* CL_MEM_DEVICE_PRIVATE_ADDRESS_EXT */
   winsys_handle h = {};
   size_t offset = 0;   /* of a buffer in the memory */
   bool layout = false; /* h has it already; the next ones may be set */
   unsigned levels = 1; /* 0: not known */
   unsigned layer = 0, layers = 1; /* of the whole texture; the image starts at layer */
   std::vector<cl_mem_properties> list; /* with the 0 at the end */

   cl_int parse(Context *c, const cl_mem_properties *props, cl_mem_flags flags, const void *host_ptr,
                bool image);
   cl_int check_devices(const Context *c) const;
   int64_t fd_size() const;
   void taken(); /* the import worked */
   pipe_resource *import(Device *d, const pipe_resource &tmpl) const;
};

cl_mem create_buffer(Context *c, cl_mem_flags flags, size_t size, void *host_ptr, External &from,
                     cl_int *ret);

cl_mem create_image(Context *c, cl_mem_flags flags, const cl_image_format *format,
                    const cl_image_desc *desc, void *host_ptr, External &from, cl_int *ret);
size_t format_size(const cl_image_format &f);

/* The command between the work of two APIs. The arguments are checked. */
cl_int exchange(Queue *q, cl_command_type type, cl_uint n, const cl_mem *list, cl_uint nw,
                const cl_event *wait, cl_event *ev);

/* sub: the memory is another object's. */
cl_int check_create_flags(cl_mem_flags f, bool sub);

/* What a buffer or image made from another memory object may not ask for. */
inline bool
flags_fit_parent(cl_mem_flags p, cl_mem_flags f)
{
   return !((p & CL_MEM_WRITE_ONLY && f & (CL_MEM_READ_WRITE | CL_MEM_READ_ONLY)) ||
            (p & CL_MEM_READ_ONLY && f & DEVICE_WRITES) || f & HOST_PTR ||
            (p & CL_MEM_HOST_WRITE_ONLY && f & CL_MEM_HOST_READ_ONLY) ||
            (p & CL_MEM_HOST_READ_ONLY && f & CL_MEM_HOST_WRITE_ONLY) ||
            (p & CL_MEM_HOST_NO_ACCESS && f & (CL_MEM_HOST_READ_ONLY | CL_MEM_HOST_WRITE_ONLY)) ||
            (p & CL_MEM_IMMUTABLE_EXT && f & (DEVICE_WRITES | CL_MEM_HOST_WRITE_ONLY)));
}

inline cl_mem_flags
inherit_flags(cl_mem_flags p, cl_mem_flags f)
{
   if (!(f & (ACCESS | CL_MEM_KERNEL_READ_AND_WRITE)))
      f |= p & (ACCESS | CL_MEM_KERNEL_READ_AND_WRITE);
   if (!(f & HOST_ACCESS))
      f |= p & HOST_ACCESS;
   return f | (p & (HOST_PTR | CL_MEM_IMMUTABLE_EXT));
}

/* Ends an upload through the helper context, whose lock is held. */
cl_int helper_finish(Device *d);

/* --- checks for commands -------------------------------------------------------------------- */

inline cl_int
check_host_access(const Mem *b, bool write)
{
   const cl_mem_flags no = write ? CL_MEM_HOST_READ_ONLY | CL_MEM_HOST_NO_ACCESS |
                                      CL_MEM_IMMUTABLE_EXT
                                 : CL_MEM_HOST_WRITE_ONLY | CL_MEM_HOST_NO_ACCESS;
   return b->flags & no ? CL_INVALID_OPERATION : CL_SUCCESS;
}

inline cl_int
check_on_queue(const Queue *q, const Mem *b)
{
   if (b->ctx.get() != q->context.get())
      return CL_INVALID_CONTEXT;
   if ((b->offset - b->base) % q->device->base_align())
      return CL_MISALIGNED_SUB_BUFFER_OFFSET;
   return CL_SUCCESS;
}

inline cl_int
check_map_bits(cl_map_flags flags)
{
   return flags & ~(CL_MAP_READ | CL_MAP_WRITE | CL_MAP_WRITE_INVALIDATE_REGION) ||
                (flags & CL_MAP_WRITE_INVALIDATE_REGION && flags & (CL_MAP_READ | CL_MAP_WRITE))
             ? CL_INVALID_VALUE
             : CL_SUCCESS;
}

inline cl_int
check_map_flags(const Mem *b, cl_map_flags flags)
{
   const cl_map_flags writes = CL_MAP_WRITE | CL_MAP_WRITE_INVALIDATE_REGION;
   if (cl_int err = check_map_bits(flags))
      return err;
   if ((flags & CL_MAP_READ && check_host_access(b, false)) ||
       (flags & writes && check_host_access(b, true)))
      return CL_INVALID_OPERATION;
   return CL_SUCCESS;
}

inline bool
is_bool(cl_bool b)
{
   return b == CL_TRUE || b == CL_FALSE;
}

/* --- fills ---------------------------------------------------------------------------------- */

/* A pattern of 1 to 128 bytes, a power of two. Plain values. */
struct Fill {
   bool gpu;
   unsigned size;
   alignas(16) uint8_t v[128];

   /* The driver may clear with a wider pattern than the one asked for. at: in the resource. */
   Fill(const Queue *q, const void *pattern, size_t psize, size_t at, size_t n) : size(psize)
   {
      const unsigned hw = q->pipe->clear_buffer ? q->device->caps().hw_clear_buffer_sizes : 0;
      memcpy(v, pattern, psize);
      unsigned wide = psize;
      while (wide <= 128 && !(hw & wide) && !(at % (wide * 2)) && !(n % (wide * 2)))
         wide *= 2;
      gpu = wide <= 128 && hw & wide;
      if (gpu)
         for (; size < wide; size *= 2)
            memcpy(v + size, v, size);
   }

   /* rusticl uses a kernel where the hardware has no clear. The processor fills those here, which
    * may have to wait for the GPU.
    */
   unsigned flags() const { return gpu ? 0 : CMD_HOST; }

   void write(char *to, size_t n) const
   {
      if (!n)
         return;
      memcpy(to, v, size);
      for (size_t done = size; done < n;) {
         const size_t k = std::min(done, n - done);
         memcpy(to + done, to, k);
         done += k;
      }
   }

   cl_int run(Queue *q, pipe_resource *r, size_t at, size_t n) const
   {
      if (!r)
         return CL_OUT_OF_RESOURCES;
      if (gpu) {
         q->pipe->clear_buffer(q->pipe, r, at, n, v, size);
         return CL_SUCCESS;
      }
      Transfer t(q->pipe, r, at, n, PIPE_MAP_WRITE | PIPE_MAP_DISCARD_RANGE);
      if (!t.ptr)
         return CL_OUT_OF_RESOURCES;
      write(t.ptr, n);
      return CL_SUCCESS;
   }
};

/* --- regions -------------------------------------------------------------------------------- */

struct Rect {
   Vec3 origin;
   size_t row, slice;

   size_t at(size_t y, size_t z) const
   {
      return origin[0] + (origin[1] + y) * row + (origin[2] + z) * slice;
   }
};

template <typename F>
inline void
for_rows(const Vec3 &region, const Rect &a, const Rect &b, F fn)
{
   /* Rows without a gap on both sides are one piece. */
   if (a.row == region[0] && b.row == region[0]) {
      for (size_t z = 0; z < region[2]; z++)
         fn(a.at(0, z), b.at(0, z), region[0] * region[1]);
      return;
   }
   for (size_t z = 0; z < region[2]; z++)
      for (size_t y = 0; y < region[1]; y++)
         fn(a.at(y, z), b.at(y, z), region[0]);
}

inline void
copy_range(Queue *q, pipe_resource *dst, size_t dst_off, pipe_resource *src, size_t src_off,
           size_t n)
{
   pipe_box box = {};
   box.x = src_off;
   box.width = n;
   box.height = 1;
   box.depth = 1;
   q->pipe->resource_copy_region(q->pipe, dst, 0, dst_off, 0, 0, src, 0, &box);
}

#endif
