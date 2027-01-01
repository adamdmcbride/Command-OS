/*
 * Copyright 2020 Red Hat.
 * SPDX-License-Identifier: MIT
 *
 * Images and samplers. Ported from rusticl core/format.rs, the image parts of core/memory.rs,
 * core/context.rs, core/device.rs and api/memory.rs, and mesa/pipe/resource.rs.
 */
#include "memory.h"

#include <cfloat>
#include <cstdlib>

#include "util/format/u_format.h"
#include "util/u_inlines.h"
#include "util/u_surface.h"

/* --- formats -------------------------------------------------------------------------------- */

struct Format {
   cl_channel_order order;
   cl_channel_type type;
   pipe_format pipe;
};

/* Not in the list: 8-bit and 16-bit integers and floats in CL_A (broken on iris), CL_RGBx,
 * CL_sRGBx, 565 and 555 (broken). CL_DEPTH has colour formats because OpenCL wants the values
 * as they are, without the clamping of depth formats.
 */
#define F1(c, bits, t) PIPE_FORMAT_##c##bits##_##t
#define F2(a, b, bits, t) PIPE_FORMAT_##a##bits##b##bits##_##t
#define F3(a, b, c, bits, t) PIPE_FORMAT_##a##bits##b##bits##c##bits##_##t
#define F4(a, b, c, d, bits, t) PIPE_FORMAT_##a##bits##b##bits##c##bits##d##bits##_##t
#define ALL(order, F, ...)                                                                         \
   {order, CL_HALF_FLOAT, F(__VA_ARGS__, 16, FLOAT)}, {order, CL_FLOAT, F(__VA_ARGS__, 32, FLOAT)},   \
      {order, CL_SIGNED_INT8, F(__VA_ARGS__, 8, SINT)},                                            \
      {order, CL_SIGNED_INT16, F(__VA_ARGS__, 16, SINT)},                                          \
      {order, CL_SIGNED_INT32, F(__VA_ARGS__, 32, SINT)},                                          \
      {order, CL_UNSIGNED_INT8, F(__VA_ARGS__, 8, UINT)},                                          \
      {order, CL_UNSIGNED_INT16, F(__VA_ARGS__, 16, UINT)},                                        \
      {order, CL_UNSIGNED_INT32, F(__VA_ARGS__, 32, UINT)},                                        \
      {order, CL_SNORM_INT8, F(__VA_ARGS__, 8, SNORM)},                                            \
      {order, CL_SNORM_INT16, F(__VA_ARGS__, 16, SNORM)},                                          \
      {order, CL_UNORM_INT8, F(__VA_ARGS__, 8, UNORM)},                                            \
      {order, CL_UNORM_INT16, F(__VA_ARGS__, 16, UNORM)}
#define BYTES(order, F, ...)                                                                       \
   {order, CL_SIGNED_INT8, F(__VA_ARGS__, 8, SINT)},                                               \
      {order, CL_UNSIGNED_INT8, F(__VA_ARGS__, 8, UINT)},                                          \
      {order, CL_SNORM_INT8, F(__VA_ARGS__, 8, SNORM)},                                            \
      {order, CL_UNORM_INT8, F(__VA_ARGS__, 8, UNORM)}

static constexpr Format FORMATS[] = {
   {CL_A, CL_SIGNED_INT32, PIPE_FORMAT_A32_SINT},
   {CL_A, CL_UNSIGNED_INT32, PIPE_FORMAT_A32_UINT},
   {CL_A, CL_SNORM_INT8, PIPE_FORMAT_A8_SNORM},
   {CL_A, CL_SNORM_INT16, PIPE_FORMAT_A16_SNORM},
   {CL_A, CL_UNORM_INT8, PIPE_FORMAT_A8_UNORM},
   {CL_A, CL_UNORM_INT16, PIPE_FORMAT_A16_UNORM},
   ALL(CL_R, F1, R),
   ALL(CL_RA, F2, R, A),
   ALL(CL_RG, F2, R, G),
   ALL(CL_RGB, F3, R, G, B),
   ALL(CL_RGBA, F4, R, G, B, A),
   ALL(CL_LUMINANCE, F1, L),
   ALL(CL_INTENSITY, F1, I),
   BYTES(CL_ABGR, F4, A, B, G, R),
   BYTES(CL_ARGB, F4, A, R, G, B),
   BYTES(CL_BGRA, F4, B, G, R, A),
   {CL_ABGR, CL_UNORM_INT_2_101010_EXT, PIPE_FORMAT_R10G10B10A2_UNORM},
   {CL_RGBA, CL_UNORM_INT_101010_2, PIPE_FORMAT_A2B10G10R10_UNORM},
   {CL_sRGBA, CL_UNORM_INT8, PIPE_FORMAT_R8G8B8A8_SRGB},
   {CL_sBGRA, CL_UNORM_INT8, PIPE_FORMAT_B8G8R8A8_SRGB},
   {CL_DEPTH, CL_FLOAT, PIPE_FORMAT_R32_FLOAT},
   {CL_DEPTH, CL_UNORM_INT16, PIPE_FORMAT_R16_UNORM},
};

static constexpr struct {
   cl_mem_object_type cl;
   pipe_texture_target pipe;
   uint8_t dims;   /* 1, 2 or 3 */
   uint8_t coords; /* with the layer */
} TYPES[] = {
   {CL_MEM_OBJECT_IMAGE1D, PIPE_TEXTURE_1D, 1, 1},
   {CL_MEM_OBJECT_IMAGE2D, PIPE_TEXTURE_2D, 2, 2},
   {CL_MEM_OBJECT_IMAGE3D, PIPE_TEXTURE_3D, 3, 3},
   {CL_MEM_OBJECT_IMAGE1D_ARRAY, PIPE_TEXTURE_1D_ARRAY, 1, 2},
   {CL_MEM_OBJECT_IMAGE2D_ARRAY, PIPE_TEXTURE_2D_ARRAY, 2, 3},
   {CL_MEM_OBJECT_IMAGE1D_BUFFER, PIPE_BUFFER, 1, 1},
};

static int
type_index(cl_mem_object_type t)
{
   for (size_t i = 0; i < ARRAY_SIZE(TYPES); i++)
      if (TYPES[i].cl == t)
         return i;
   return -1;
}

static int
format_index(const cl_image_format &f)
{
   for (size_t i = 0; i < ARRAY_SIZE(FORMATS); i++)
      if (FORMATS[i].order == f.image_channel_order && FORMATS[i].type == f.image_channel_data_type)
         return i;
   return -1;
}

static cl_mem_flags &
flags_of(Device *d, size_t format, size_t type)
{
   return d->image_flags[format * ARRAY_SIZE(TYPES) + type];
}

/* 0: there is no such format. */
static unsigned
pixel_size(const cl_image_format &f)
{
   unsigned channels;
   switch (f.image_channel_order) {
   case CL_R:
   case CL_A:
   case CL_DEPTH:
   case CL_INTENSITY:
   case CL_LUMINANCE:
      channels = 1;
      break;
   case CL_RG:
   case CL_RA:
   case CL_Rx:
      channels = 2;
      break;
   case CL_RGB:
   case CL_RGx:
   case CL_sRGB:
      channels = 3;
      break;
   case CL_RGBA:
   case CL_ARGB:
   case CL_BGRA:
   case CL_ABGR:
   case CL_RGBx:
   case CL_sRGBA:
   case CL_sBGRA:
   case CL_sRGBx:
      channels = 4;
      break;
   default:
      return 0;
   }
   switch (f.image_channel_data_type) {
   case CL_SNORM_INT8:
   case CL_UNORM_INT8:
   case CL_SIGNED_INT8:
   case CL_UNSIGNED_INT8:
      return channels;
   case CL_SNORM_INT16:
   case CL_UNORM_INT16:
   case CL_SIGNED_INT16:
   case CL_UNSIGNED_INT16:
   case CL_HALF_FLOAT:
      return channels * 2;
   case CL_SIGNED_INT32:
   case CL_UNSIGNED_INT32:
   case CL_FLOAT:
      return channels * 4;
   case CL_UNORM_SHORT_565:
   case CL_UNORM_SHORT_555:
      return 2;
   case CL_UNORM_INT_101010:
   case CL_UNORM_INT_101010_2:
   case CL_UNORM_INT_2_101010_EXT:
      return 4;
   default:
      return 0;
   }
}

static bool
is_srgb(cl_channel_order o)
{
   return o == CL_sRGB || o == CL_sRGBA || o == CL_sBGRA || o == CL_sRGBx;
}

/* What every device of the profile must read or write. */
static bool
required(const Format &f, bool embedded)
{
   switch (f.type) {
   case CL_UNORM_INT8:
      return f.order == CL_RGBA || (f.order == CL_BGRA && !embedded);
   case CL_SNORM_INT8:
   case CL_SNORM_INT16:
   case CL_UNORM_INT_101010_2:
   case CL_UNORM_INT_2_101010_EXT:
      return false;
   default:
      return f.order == CL_RGBA;
   }
}

/* What a full device with read_write images must do in one kernel. */
static bool
required_read_write(const Format &f)
{
   return (f.order == CL_R && required({CL_RGBA, f.type, f.pipe}, true) &&
           f.type != CL_UNORM_INT16) ||
          (f.type != CL_UNORM_INT16 && f.order == CL_RGBA && required(f, true));
}

void
_cl_device_id::fill_images()
{
   if (!has_images())
      return;
   constexpr cl_mem_flags READ = CL_MEM_READ_ONLY | CL_MEM_IMMUTABLE_EXT;
   constexpr cl_mem_flags BOTH = CL_MEM_READ_WRITE | CL_MEM_KERNEL_READ_AND_WRITE;
   const auto can = [&](pipe_format f, pipe_texture_target t, unsigned bind) {
      return screen->is_format_supported(screen, f, t, 0, 0, bind);
   };
   const int d1 = type_index(CL_MEM_OBJECT_IMAGE1D), d3 = type_index(CL_MEM_OBJECT_IMAGE3D),
             buf = type_index(CL_MEM_OBJECT_IMAGE1D_BUFFER);

   /* Only V3D converts to sRGB when a kernel stores. */
   image_srgb_writes = driver == "v3d" && can(PIPE_FORMAT_R8G8B8A8_SRGB, PIPE_TEXTURE_2D,
                                              PIPE_BIND_SHADER_IMAGE);
   image_flags.assign(ARRAY_SIZE(FORMATS) * ARRAY_SIZE(TYPES), 0);
   image_3d_writes = true;
   image_read_write = caps().image_load_formatted && !embedded;
   for (size_t i = 0; i < ARRAY_SIZE(FORMATS); i++) {
      const Format &f = FORMATS[i];
      const bool srgb = is_srgb(f.order);
      for (size_t t = 0; t < ARRAY_SIZE(TYPES); t++) {
         if (f.order == CL_DEPTH && TYPES[t].dims != 2)
            continue;
         if (f.order == CL_RGB && (int)t == buf)
            continue; /* no conformance test looks at them */
         cl_mem_flags &m = flags_of(this, i, t);
         if (can(f.pipe, TYPES[t].pipe, PIPE_BIND_SAMPLER_VIEW))
            m |= READ;
         if ((!srgb || image_srgb_writes) && can(f.pipe, TYPES[t].pipe, PIPE_BIND_SHADER_IMAGE))
            m |= CL_MEM_WRITE_ONLY;
         if (!srgb && can(f.pipe, TYPES[t].pipe, PIPE_BIND_SAMPLER_VIEW | PIPE_BIND_SHADER_IMAGE))
            m |= BOTH;
      }
      /* The conformance tests expect no more of a buffer than of a 1D image:
       * https://github.com/KhronosGroup/OpenCL-CTS/issues/1889
       */
      flags_of(this, i, buf) &= flags_of(this, i, d1);

      if (required(f, embedded) && !(flags_of(this, i, d3) & CL_MEM_WRITE_ONLY))
         image_3d_writes = false;
      for (size_t t = 0; t < ARRAY_SIZE(TYPES); t++) {
         const cl_mem_flags m = flags_of(this, i, t);
         image_depth |= f.order == CL_DEPTH && m;
         image_101010 |= f.type == CL_UNORM_INT_2_101010_EXT && m;
         if (required_read_write(f) && (int)t != d3 && !(m & CL_MEM_KERNEL_READ_AND_WRITE))
            image_read_write = false;
      }
   }
   /* The embedded profile has no list of formats for them: any will do. */
   if (embedded && caps().image_load_formatted)
      for (cl_mem_flags m : image_flags)
         image_read_write |= (m & CL_MEM_KERNEL_READ_AND_WRITE) != 0;

   for (size_t i = 0; i < ARRAY_SIZE(FORMATS); i++) {
      if (!image_3d_writes)
         flags_of(this, i, d3) &= READ;
      for (size_t t = 0; t < ARRAY_SIZE(TYPES) && !image_read_write; t++)
         flags_of(this, i, t) &= ~(cl_mem_flags)CL_MEM_KERNEL_READ_AND_WRITE;
   }
}

bool
_cl_device_id::can_image(const cl_image_format &f, cl_mem_object_type t, cl_mem_flags flags) const
{
   const int i = format_index(f), j = type_index(t);
   return !image_flags.empty() && i >= 0 && j >= 0 &&
          (image_flags[i * ARRAY_SIZE(TYPES) + j] & flags) == flags;
}

static constexpr cl_mem_flags FORMAT_FLAGS =
   ACCESS | CL_MEM_KERNEL_READ_AND_WRITE | CL_MEM_IMMUTABLE_EXT;

cl_int CL_API_CALL
clGetSupportedImageFormats(cl_context c, cl_mem_flags flags, cl_mem_object_type type, cl_uint n,
                           cl_image_format *out, cl_uint *count)
{
   if (!valid(c))
      return CL_INVALID_CONTEXT;
   const int t = type_index(type);
   if (check_create_flags(flags, true) || t < 0 || (!n && out))
      return CL_INVALID_VALUE;
   if (!(flags &= FORMAT_FLAGS))
      flags = CL_MEM_READ_WRITE;
   cl_uint found = 0;
   for (size_t i = 0; i < ARRAY_SIZE(FORMATS); i++) {
      bool some = false;
      for (Device *d : c->devices)
         some |= d->can_image({FORMATS[i].order, FORMATS[i].type}, type, flags);
      if (some && found++ < n && out)
         out[found - 1] = {FORMATS[i].order, FORMATS[i].type};
   }
   if (count)
      *count = found;
   return CL_SUCCESS;
}

/* --- textures ------------------------------------------------------------------------------- */

/* Gallium counts the layers of a 1D array in z. */
static pipe_box
texture_box(const pipe_resource *r, const size_t *o, const size_t *n)
{
   const bool swap = r->target == PIPE_TEXTURE_1D_ARRAY;
   pipe_box b = {};
   b.x = o[0];
   b.width = n[0];
   b.y = swap ? 0 : o[1];
   b.height = swap ? 1 : n[1];
   b.z = o[swap ? 1 : 2];
   b.depth = n[swap ? 1 : 2];
   return b;
}

struct TextureMap {
   pipe_context *pipe;
   pipe_transfer *t = nullptr;
   char *ptr;
   size_t row, slice;

   TextureMap(pipe_context *p, pipe_resource *r, unsigned level, unsigned usage, const pipe_box &b)
      : pipe(p)
   {
      ptr = static_cast<char *>(p->texture_map(p, r, level, usage, &b, &t));
      if (ptr) {
         slice = t->layer_stride;
         row = r->target == PIPE_TEXTURE_1D_ARRAY ? slice : t->stride;
      }
   }
   TextureMap(const TextureMap &) = delete;
   ~TextureMap()
   {
      if (ptr)
         pipe->texture_unmap(pipe, t);
   }
};

static void
texture_store(pipe_context *p, pipe_resource *r, unsigned level, const pipe_box &b, const void *data,
              size_t row, size_t slice)
{
   p->texture_subdata(p, r, level, PIPE_MAP_WRITE, &b, data, row,
                      r->target == PIPE_TEXTURE_1D_ARRAY ? row : slice);
}

pipe_resource *
Storage::use_texture(Queue *q, bool write)
{
   const int i = ctx->device_index(q->device);
   pipe_resource *to = res[i];
   if (shared)
      return to;

   const uint32_t bit = 1u << i;
   std::lock_guard<std::mutex> l(m);
   if (!(valid & bit)) {
      const int from = __builtin_ctz(valid);
      Device *d = ctx->devices[from];
      std::lock_guard<std::mutex> hl(d->helper_m);
      for (unsigned level = 0; level <= to->last_level; level++) {
         pipe_box b = {};
         b.width = std::max(to->width0 >> level, 1u);
         b.height = std::max(to->height0 >> level, 1u);
         b.depth = to->target == PIPE_TEXTURE_3D ? std::max(to->depth0 >> level, 1)
                                                 : to->array_size;
         TextureMap t(d->helper, res[from], level, PIPE_MAP_READ, b);
         if (!t.ptr)
            return nullptr;
         texture_store(q->pipe, to, level, b, t.ptr, t.row, t.slice);
      }
      valid |= bit;
   }
   if (write)
      valid = bit;
   return to;
}

/* Drivers may ignore the distance between layers that we ask for, so this asks back. Those that do
 * not answer are taken to ignore it.
 */
static bool
follows(Device *d, pipe_resource *r, const winsys_handle &h)
{
   const unsigned slice = r->target == PIPE_TEXTURE_3D ? h.image_stride : h.array_stride;
   uint64_t is;
   return !slice || (d->screen->resource_get_param &&
                     d->screen->resource_get_param(d->screen, nullptr, r, 0, 0, 0,
                                                   PIPE_RESOURCE_PARAM_LAYER_STRIDE, 0, &is) &&
                     is == slice);
}

/* Whether level 0 of a texture is at its start, however many levels there are. V3D puts the small
 * ones there.
 */
static bool
level0_first(Device *d)
{
   pipe_screen *s = d->screen;
   pipe_resource tmpl = {};
   tmpl.target = PIPE_TEXTURE_2D;
   tmpl.format = PIPE_FORMAT_R8G8B8A8_UNORM;
   tmpl.width0 = tmpl.height0 = 64;
   tmpl.depth0 = tmpl.array_size = 1;
   tmpl.last_level = 1;
   tmpl.bind = PIPE_BIND_SAMPLER_VIEW;
   pipe_resource *r = s->resource_create(s, &tmpl);
   uint64_t at = 0;
   if (r && s->resource_get_param)
      s->resource_get_param(s, nullptr, r, 0, 0, 0, PIPE_RESOURCE_PARAM_OFFSET, 0, &at);
   const bool first = r && !at;
   pipe_resource_reference(&r, nullptr);
   return first;
}

static cl_int
create_texture(Context *c, const ImageInfo &im, void *host_ptr, bool use, const External &from,
               Ref<Storage> *out)
{
   auto s = Ref<Storage>::adopt(new Storage);
   const int type = type_index(im.desc.image_type), format = format_index(im.format);
   const bool layers = TYPES[type].dims != TYPES[type].coords;
   s->ctx = c;
   s->texture = true;
   for (size_t i = 0; i < c->devices.size(); i++) {
      Device *d = c->devices[i];
      s->res.push_back(nullptr);
      if (!(im.devices & (1u << i)))
         continue;
      pipe_resource tmpl = {};
      tmpl.target = TYPES[type].pipe;
      tmpl.format = im.pipe;
      tmpl.width0 = im.size[0];
      tmpl.height0 = TYPES[type].dims > 1 ? im.size[1] : 1;
      tmpl.depth0 = TYPES[type].dims > 2 ? im.size[2] : 1;
      tmpl.array_size = layers ? im.size[TYPES[type].dims] : 1;
      tmpl.last_level = im.levels - 1;
      tmpl.bind = PIPE_BIND_SAMPLER_VIEW;
      if (flags_of(d, format, type) & CL_MEM_WRITE_ONLY)
         tmpl.bind |= PIPE_BIND_SHADER_IMAGE;

      if (from.layout) {
         if (!from.levels && !level0_first(d))
            return CL_OUT_OF_RESOURCES;
         tmpl.last_level = std::max(from.levels, 1u) - 1;
         if (type == type_index(CL_MEM_OBJECT_IMAGE2D) && from.layers > 1)
            tmpl.target = PIPE_TEXTURE_2D_ARRAY;
         if (type == type_index(CL_MEM_OBJECT_IMAGE1D) && from.layers > 1)
            tmpl.target = PIPE_TEXTURE_1D_ARRAY;
         if (tmpl.target != PIPE_TEXTURE_3D)
            tmpl.array_size = from.layers;
      }

      pipe_resource *r =
         from.on ? from.import(d, tmpl) : d->screen->resource_create(d->screen, &tmpl);
      if (!r && tmpl.last_level && from.on && level0_first(d)) {
         /* Some drivers do not take the others. */
         tmpl.last_level = 0;
         r = from.import(d, tmpl);
      }
      if (!r)
         return CL_OUT_OF_RESOURCES;
      s->res[i] = r;
      s->valid |= 1u << i;
      if (from.on && !from.layout && !follows(d, r, from.h))
         return CL_INVALID_IMAGE_DESCRIPTOR;
      if (host_ptr) {
         const size_t zero[3] = {};
         std::lock_guard<std::mutex> l(d->helper_m);
         texture_store(d->helper, r, 0, texture_box(r, zero, im.size), host_ptr, im.row, im.slice);
         if (cl_int err = helper_finish(d))
            return err;
      }
   }
   if (use)
      s->host_ptr = static_cast<char *>(host_ptr);
   s->imported = from.on;
   s->layer = from.layer;
   s->shared = s->res.size() == 1 || from.on;
   *out = std::move(s);
   return CL_SUCCESS;
}

/* --- creation ------------------------------------------------------------------------------- */

static cl_int
check_format(const cl_image_format *f, unsigned *bpp)
{
   if (!f || !(*bpp = pixel_size(*f)))
      return CL_INVALID_IMAGE_FORMAT_DESCRIPTOR;
   const cl_channel_order o = f->image_channel_order;
   switch (f->image_channel_data_type) {
   case CL_UNORM_SHORT_565:
   case CL_UNORM_SHORT_555:
   case CL_UNORM_INT_101010:
      return o == CL_RGB || o == CL_RGBx ? CL_SUCCESS : CL_INVALID_IMAGE_FORMAT_DESCRIPTOR;
   case CL_UNORM_INT_101010_2:
      return o == CL_RGBA ? CL_SUCCESS : CL_INVALID_IMAGE_FORMAT_DESCRIPTOR;
   default:
      return CL_SUCCESS;
   }
}

/* An image may see another one with these orders exchanged. */
static bool
same_pixels(cl_channel_order view, cl_channel_order image)
{
   static constexpr cl_channel_order pairs[][2] = {
      {CL_sBGRA, CL_BGRA}, {CL_sRGBA, CL_RGBA}, {CL_sRGB, CL_RGB}, {CL_sRGBx, CL_RGBx}};
   if (view == image || (view == CL_DEPTH && image == CL_R))
      return true;
   for (auto &p : pairs)
      if ((view == p[0] && image == p[1]) || (view == p[1] && image == p[0]))
         return true;
   return false;
}

static bool
fits(const Device *d, int type, const ImageInfo &im)
{
   const auto &t = TYPES[type];
   const size_t max = t.pipe == PIPE_BUFFER ? d->max_image_buffer()
                      : t.dims == 3         ? d->max_image_3d()
                                            : d->caps().max_texture_2d_size;
   for (int i = 0; i < t.dims; i++)
      if (im.size[i] > max)
         return false;
   return t.dims == t.coords || im.size[t.dims] <= d->caps().max_texture_array_layers;
}

/* Checks what clCreateImage gets and fills in the rest of im. external: the memory comes from
 * somewhere else, or there is none yet, so that pitches need no host_ptr.
 */
static cl_int
check_desc(Context *c, const cl_image_desc *desc, const void *host_ptr, cl_mem_flags flags,
           bool external, ImageInfo *im, Mem **parent)
{
   constexpr cl_int bad = CL_INVALID_IMAGE_DESCRIPTOR;
   int type;
   if (!desc || (type = type_index(desc->image_type)) < 0)
      return bad;
   const auto &t = TYPES[type];
   const bool layers = t.coords != t.dims;

   cl_image_desc &d = im->desc;
   d = *desc;
   d.image_height = t.dims > 1 ? d.image_height : 0;
   d.image_depth = t.dims > 2 ? d.image_depth : 0;
   d.image_array_size = layers ? d.image_array_size : 0;
   im->size[0] = d.image_width;
   im->size[1] = t.dims > 1 ? d.image_height : layers ? d.image_array_size : 1;
   im->size[2] = t.dims > 2 ? d.image_depth : t.dims == 2 && layers ? d.image_array_size : 1;
   if (!im->size[0] || !im->size[1] || !im->size[2])
      return bad;
   bool some = false;
   for (const Device *o : c->devices)
      some |= o->has_images() && fits(o, type, *im);
   if (!some)
      return CL_INVALID_IMAGE_SIZE;
   if (d.num_samples)
      return bad;

   im->levels = std::max(d.num_mip_levels, 1u);
   if (im->levels > 1) {
      size_t largest = 0;
      for (int i = 0; i < t.dims; i++)
         largest = std::max(largest, im->size[i]);
      if (t.pipe == PIPE_BUFFER || d.mem_object || im->levels > 32 ||
          !(largest >> (im->levels - 1)))
         return bad;
      if (host_ptr)
         return CL_INVALID_HOST_PTR; /* there is no layout for the levels */
   }

   Mem *p = *parent = d.mem_object;
   if (p) {
      if (!valid(p))
         return CL_INVALID_MEM_OBJECT;
      if (p->ctx.get() != c)
         return CL_INVALID_CONTEXT;
      bool ok = false;
      if (p->mem_type == CL_MEM_OBJECT_BUFFER) {
         ok = t.pipe == PIPE_BUFFER;
         for (const Device *o : c->devices)
            ok |= o->has_rows_from_buffer(t.pipe);
      } else {
         ok = t.pipe == PIPE_TEXTURE_2D && p->mem_type == CL_MEM_OBJECT_IMAGE2D;
      }
      if (!ok)
         return CL_INVALID_OPERATION;
      if (p->flags & CL_MEM_IMMUTABLE_EXT && !(flags & CL_MEM_IMMUTABLE_EXT))
         return CL_INVALID_VALUE;
   } else if (t.pipe == PIPE_BUFFER && !external) {
      return bad;
   }

   /* im->size is within the limits, so these products fit. */
   const size_t width = im->size[0] * im->bpp;
   size_t row = d.image_row_pitch, slice = d.image_slice_pitch;
   if (p && p->image) {
      const ImageInfo &o = *p->image;
      if ((row && row != o.row) || slice || im->size[0] != o.size[0] || im->size[1] != o.size[1] ||
          o.levels != 1)
         return bad;
      if (im->format.image_channel_data_type != o.format.image_channel_data_type ||
          !same_pixels(im->format.image_channel_order, o.format.image_channel_order))
         return CL_INVALID_IMAGE_FORMAT_DESCRIPTOR;
      row = o.row;
   } else if (!host_ptr && !p && !external && (row || slice)) {
      return bad;
   }
   row = row ? row : width;
   if (row < width || row % im->bpp)
      return bad;
   const size_t rows = t.dims > 1 ? im->size[1] : 1;
   size_t least;
   if (!mul(row, rows, &least))
      return bad;
   if (t.coords > t.dims || t.dims == 3) {
      slice = slice ? slice : least;
      if (slice < least || slice % row)
         return bad;
   } else {
      slice = least; /* not used */
   }

   if (p && !p->image) {
      size_t need;
      if (t.pipe != PIPE_BUFFER) {
         need = t.dims == 1 ? width : least;
         for (const Device *o : c->devices) {
            if (!o->has_rows_from_buffer(t.pipe))
               continue;
            /* Both alignments are in pixels. One row has no next one that its pitch could reach. */
            if ((t.dims > 1 && row % ((size_t)o->caps().linear_image_pitch_alignment * im->bpp)) ||
                (p->flags & CL_MEM_USE_HOST_PTR &&
                 (uintptr_t)p->mem->host_ptr %
                    ((size_t)o->caps().linear_image_base_address_alignment * im->bpp)))
               return CL_INVALID_IMAGE_FORMAT_DESCRIPTOR;
         }
         /* Gallium keeps the pitch in 16 bits and the start in pixels. */
         if ((t.dims > 1 && row / im->bpp > UINT16_MAX) || p->offset % im->bpp)
            return bad;
      } else {
         need = width;
      }
      if (need > p->size)
         return debug().image_from_buffer ? CL_INVALID_IMAGE_SIZE : bad;
   }
   d.image_row_pitch = row;
   d.image_slice_pitch = t.coords > t.dims || t.dims == 3 ? slice : 0;
   im->row = t.pipe == PIPE_TEXTURE_1D_ARRAY ? slice : row;
   im->slice = slice;
   return CL_SUCCESS;
}

/* The bytes of an image that lies in a buffer. im has passed check_desc. */
static size_t
buffer_size(const ImageInfo &im)
{
   const auto &t = TYPES[type_index(im.desc.image_type)];
   if (im.levels > 1) {
      size_t n = 0;
      for (unsigned l = 0; l < im.levels; l++)
         n += im.level_size(0, l) * im.level_size(1, l) * im.level_size(2, l) * im.bpp;
      return n;
   }
   if (t.dims == 3 || t.coords > t.dims)
      return im.desc.image_slice_pitch * im.size[t.coords - 1];
   return t.dims == 2 ? im.desc.image_row_pitch * im.size[1] : im.size[0] * im.bpp;
}

/* The other API has laid the image out in rows. */
static cl_int
check_external(const ImageInfo &im, const cl_image_desc *desc, const Mem *parent, External *from)
{
   if (parent)
      return CL_INVALID_OPERATION;
   if (from->layout)
      return CL_SUCCESS;
   const auto &t = TYPES[type_index(im.desc.image_type)];
   /* The description has no place for levels, and an image on a buffer needs the buffer. */
   if (im.levels != 1 || t.pipe == PIPE_BUFFER)
      return CL_INVALID_IMAGE_DESCRIPTOR;
   const size_t row = im.desc.image_row_pitch;
   const size_t rows = t.dims > 1 ? im.size[1] : 1;
   const size_t slices = t.dims > 2 || t.coords > t.dims ? im.size[t.coords - 1] : 1;
   const size_t slice = slices > 1 ? desc->image_slice_pitch : 0; /* 0: as the driver does it */
   const int64_t whole = from->fd_size();
   size_t n, layers;
   if (row > UINT32_MAX || slice > UINT32_MAX || !mul(row, rows - 1, &n) ||
       !mul(slice, slices - 1, &layers) || !add(n, layers, &n) ||
       !add(n, im.size[0] * im.bpp, &n) || (whole >= 0 && n > (uint64_t)whole))
      return CL_INVALID_IMAGE_DESCRIPTOR;
   from->h.stride = row;
   (t.dims > 2 ? from->h.image_stride : from->h.array_stride) = slice;
   return CL_SUCCESS;
}

cl_mem CL_API_CALL
clCreateImageWithProperties(cl_context c, const cl_mem_properties *props, cl_mem_flags flags,
                            const cl_image_format *format, const cl_image_desc *desc,
                            void *host_ptr, cl_int *ret)
{
   if (!valid(c))
      return mem_fail(CL_INVALID_CONTEXT, ret);
   bool some = false;
   for (const Device *d : c->devices)
      some |= d->has_images();
   if (!some)
      return mem_fail(CL_INVALID_OPERATION, ret);
   External from;
   if (cl_int err = from.parse(c, props, flags, host_ptr, true))
      return mem_fail(err, ret);
   return create_image(c, flags, format, desc, host_ptr, from, ret);
}

size_t
format_size(const cl_image_format &f)
{
   return pixel_size(f);
}

cl_mem
create_image(Context *c, cl_mem_flags flags, const cl_image_format *format, const cl_image_desc *desc,
             void *host_ptr, External &from, cl_int *ret)
{

   std::unique_ptr<ImageInfo> im(new (std::nothrow) ImageInfo());
   if (!im)
      return mem_fail(CL_OUT_OF_HOST_MEMORY, ret);
   Mem *p = nullptr;
   if (cl_int err = check_format(format, &im->bpp))
      return mem_fail(err, ret);
   im->format = *format;
   if (cl_int err = check_desc(c, desc, host_ptr, flags, from.on, im.get(), &p))
      return mem_fail(err, ret);
   if (from.on)
      if (cl_int err = check_external(*im, desc, p, &from))
         return mem_fail(err, ret);
   if (!host_ptr != !(flags & (CL_MEM_USE_HOST_PTR | CL_MEM_COPY_HOST_PTR)))
      return mem_fail(CL_INVALID_HOST_PTR, ret);
   if (p) {
      if (!flags_fit_parent(p->flags, flags))
         return mem_fail(CL_INVALID_VALUE, ret);
      flags = inherit_flags(p->flags, flags);
   }
   if (!flags && desc->image_type != CL_MEM_OBJECT_IMAGE1D_BUFFER)
      flags = CL_MEM_READ_WRITE;
   if (cl_int err = check_create_flags(flags, p))
      return mem_fail(err, ret);

   const int f = format_index(*format), t = type_index(desc->image_type);
   cl_mem_flags need = flags & FORMAT_FLAGS;
   if (!(need & (ACCESS | CL_MEM_IMMUTABLE_EXT)))
      need |= CL_MEM_READ_WRITE;
   bool known = false;
   for (size_t i = 0; f >= 0 && i < c->devices.size(); i++) {
      Device *d = c->devices[i];
      if (!d->can_image(*format, desc->image_type, need))
         continue;
      known = true;
      if (fits(d, t, *im) && !(p && TYPES[t].pipe != PIPE_BUFFER && !p->image &&
                               !d->has_rows_from_buffer(TYPES[t].pipe)))
         im->devices |= 1u << i;
   }
   if (p && p->image)
      im->devices &= p->image->devices;
   if (!im->devices)
      return mem_fail(known ? CL_INVALID_IMAGE_SIZE : CL_IMAGE_FORMAT_NOT_SUPPORTED, ret);
   im->pipe = FORMATS[f].pipe;

   Ref<Storage> s;
   if (p)
      s = p->mem;
   else if (cl_int err = create_texture(c, *im, host_ptr, flags & CL_MEM_USE_HOST_PTR, from, &s))
      return mem_fail(err, ret);
   auto *b = new (std::nothrow) Mem;
   if (!b)
      return mem_fail(CL_OUT_OF_HOST_MEMORY, ret);
   b->ctx = Ref<Context>(c);
   b->mem_type = desc->image_type;
   b->flags = flags;
   if (p) {
      b->size = p->image ? p->size : buffer_size(*im);
   } else {
      for (unsigned l = 0; l < im->levels; l++)
         b->size += im->level_size(0, l) * im->level_size(1, l) * im->level_size(2, l) * im->bpp;
   }
   b->offset = p ? p->offset : 0;
   b->base = p ? p->base : 0;
   b->parent = Ref<Mem>(p);
   b->mem = std::move(s);
   b->image = std::move(im);
   b->properties = std::move(from.list);
   from.taken();
   if (ret)
      *ret = CL_SUCCESS;
   return b;
}

cl_mem CL_API_CALL
clCreateImage(cl_context c, cl_mem_flags flags, const cl_image_format *format,
              const cl_image_desc *desc, void *host_ptr, cl_int *ret)
{
   return clCreateImageWithProperties(c, nullptr, flags, format, desc, host_ptr, ret);
}

cl_mem CL_API_CALL
clCreateImage2D(cl_context c, cl_mem_flags flags, const cl_image_format *format, size_t width,
                size_t height, size_t row, void *host_ptr, cl_int *ret)
{
   cl_image_desc d = {};
   d.image_type = CL_MEM_OBJECT_IMAGE2D;
   d.image_width = width;
   d.image_height = height;
   d.image_row_pitch = row;
   return clCreateImage(c, flags, format, &d, host_ptr, ret);
}

cl_mem CL_API_CALL
clCreateImage3D(cl_context c, cl_mem_flags flags, const cl_image_format *format, size_t width,
                size_t height, size_t depth, size_t row, size_t slice, void *host_ptr, cl_int *ret)
{
   cl_image_desc d = {};
   d.image_type = CL_MEM_OBJECT_IMAGE3D;
   d.image_width = width;
   d.image_height = height;
   d.image_depth = depth;
   d.image_row_pitch = row;
   d.image_slice_pitch = slice;
   return clCreateImage(c, flags, format, &d, host_ptr, ret);
}

/* --- cl_ext_image_requirements_info --------------------------------------------------------- */

/* The largest width (axis 0), height (1), depth or number of layers (2). What desc has as 0 may
 * have any value, and the axis itself does not count.
 */
static cl_int
largest_size(Context *c, const cl_image_desc *desc, unsigned bpp, cl_image_requirements_info_ext name,
             cl_uint *out)
{
   constexpr cl_int bad = CL_INVALID_IMAGE_DESCRIPTOR;
   size_t d2 = SIZE_MAX, d3 = SIZE_MAX, buffer = SIZE_MAX, layers = SIZE_MAX, align = 1;
   for (const Device *d : c->devices) {
      if (!d->has_images())
         continue;
      d2 = std::min<size_t>(d2, d->caps().max_texture_2d_size);
      d3 = std::min<size_t>(d3, d->max_image_3d());
      buffer = std::min<size_t>(buffer, d->max_image_buffer());
      layers = std::min<size_t>(layers, d->caps().max_texture_array_layers);
      align = std::max<size_t>(align, d->caps().linear_image_pitch_alignment);
   }
   const bool wide = name == CL_IMAGE_REQUIREMENTS_MAX_WIDTH_EXT;
   const bool high = name == CL_IMAGE_REQUIREMENTS_MAX_HEIGHT_EXT;
   const bool deep = name == CL_IMAGE_REQUIREMENTS_MAX_DEPTH_EXT;
   if (!desc || !desc->image_type) {
      if (desc && (desc->num_samples || desc->mem_object))
         return bad;
      *out = wide ? std::min({d2, d3, buffer}) : high ? std::min(d2, d3) : deep ? d3 : layers;
      return CL_SUCCESS;
   }

   const int type = type_index(desc->image_type);
   if (type < 0 || desc->num_samples)
      return bad;
   const auto &t = TYPES[type];
   const bool array = t.coords > t.dims;
   if ((high && t.dims < 2) || (deep && t.dims < 3) || (!wide && !high && !deep && !array))
      return bad;
   const size_t max = t.pipe == PIPE_BUFFER ? buffer : t.dims == 3 ? d3 : d2;
   const size_t w = wide ? 0 : desc->image_width, h = high || t.dims < 2 ? 0 : desc->image_height;
   const size_t z = deep || t.dims < 3 ? 0 : desc->image_depth;
   if (w > max || h > max || z > max ||
       (array && (wide || high) && desc->image_array_size > layers))
      return bad;

   const size_t row = desc->image_row_pitch;
   const size_t slice = array || t.dims == 3 ? desc->image_slice_pitch : 0;
   Mem *p = desc->mem_object;
   if (desc->num_mip_levels > 1) {
      size_t most = w ? w : max;
      if (t.dims > 1)
         most = std::max(most, h ? h : max);
      if (t.dims > 2)
         most = std::max(most, z ? z : max);
      if (p || row || slice || t.pipe == PIPE_BUFFER || desc->num_mip_levels > 32 ||
          !(most >> (desc->num_mip_levels - 1)))
         return bad;
   }

   size_t width = max, height = max;
   size_t room = slice ? slice : SIZE_MAX; /* for the rows of one layer */
   bool aligned = false;
   if (p) {
      if (!valid(p) || p->ctx.get() != c)
         return bad;
      if (p->image) {
         const ImageInfo &o = *p->image;
         if (t.pipe != PIPE_TEXTURE_2D || p->mem_type != CL_MEM_OBJECT_IMAGE2D || o.levels != 1 ||
             (w && w != o.size[0]) || (h && h != o.size[1]) || (row && row != o.row))
            return bad;
         *out = wide ? o.size[0] : o.size[1];
         return CL_SUCCESS;
      }
      aligned = t.pipe == PIPE_TEXTURE_2D;
      bool can = t.pipe == PIPE_BUFFER;
      for (const Device *d : c->devices)
         can |= d->has_rows_from_buffer(t.pipe);
      if (!can)
         return bad;
      room = p->size;
   }
   if (!aligned)
      align = 1;

   if (row) {
      size_t all;
      if (row % (align * bpp) || !mul(row, std::max<size_t>(h, 1), &all) || all > room ||
          slice % row || w > row / bpp)
         return bad;
      width = std::min(width, row / bpp);
      height = std::min(height, room / row);
   } else if (room != SIZE_MAX) {
      /* Rows without gaps. Those of a layer have to fill it. */
      const auto widest = [&](size_t rows) {
         size_t n = std::min(max, room / rows / bpp);
         for (n -= n % align; n && slice % (n * bpp); n -= align)
            ;
         return n;
      };
      const size_t rows = t.dims < 2 || high ? 1 : h ? h : std::min(max, room / (align * bpp));
      width = rows ? widest(rows) : 0;
      if (w % align || (w && slice % (w * bpp)) || !width || w > width)
         return bad;
      height = std::min(height, room / ((w ? w : width) * bpp));
   }
   if (!width || !height)
      return bad;
   *out = wide ? width : high ? height : deep ? d3 : layers;
   return CL_SUCCESS;
}

cl_int CL_API_CALL
clGetImageRequirementsInfoEXT(cl_context c, const cl_mem_properties *props, cl_mem_flags flags,
                              const cl_image_format *format, const cl_image_desc *desc,
                              cl_image_requirements_info_ext name, size_t size, void *value,
                              size_t *size_ret)
{
   const Info out{size, value, size_ret};
   if (!valid(c))
      return CL_INVALID_CONTEXT;
   size_t pitch = 1, base = 1;
   bool some = false;
   for (const Device *d : c->devices) {
      some |= d->has_images();
      pitch = std::max<size_t>(pitch, d->caps().linear_image_pitch_alignment);
      base = std::max<size_t>(base, d->caps().linear_image_base_address_alignment);
   }
   if (!some)
      return CL_INVALID_OPERATION;
   if (props && *props) /* none of them changes an answer */
      return CL_INVALID_PROPERTY;
   if (flags && flags != CL_MEM_READ_WRITE && flags != CL_MEM_READ_ONLY &&
       flags != CL_MEM_WRITE_ONLY && flags != CL_MEM_KERNEL_READ_AND_WRITE)
      return CL_INVALID_VALUE;
   ImageInfo im = {};
   im.bpp = 16; /* the largest pixel */
   if (format) {
      if (cl_int err = check_format(format, &im.bpp))
         return err;
      im.format = *format;
   }

   switch (name) {
   case CL_IMAGE_REQUIREMENTS_MAX_WIDTH_EXT:
   case CL_IMAGE_REQUIREMENTS_MAX_HEIGHT_EXT:
   case CL_IMAGE_REQUIREMENTS_MAX_DEPTH_EXT:
   case CL_IMAGE_REQUIREMENTS_MAX_ARRAY_SIZE_EXT: {
      cl_uint n;
      if (cl_int err = largest_size(c, desc, im.bpp, name, &n))
         return err;
      return out.put(n);
   }
   case CL_IMAGE_REQUIREMENTS_SIZE_EXT:
      if (!format || !desc)
         return CL_INVALID_VALUE;
      break;
   case CL_IMAGE_REQUIREMENTS_ROW_PITCH_ALIGNMENT_EXT:
   case CL_IMAGE_REQUIREMENTS_BASE_ADDRESS_ALIGNMENT_EXT:
      break;
   default:
      return CL_INVALID_VALUE;
   }

   /* The query wants a power of two, which no multiple of three channels is. A pitch must be a
    * multiple of the pixel as well.
    */
   const size_t bpp = im.bpp;
   if (desc) {
      Mem *p = desc->mem_object;
      if (!format) {
         im.bpp = 1; /* a pitch that fits some format */
         if (valid(p) && p->image) {
            im.bpp = p->image->bpp;
            im.format = p->image->format;
         }
      }
      if (desc->num_mip_levels > 1 && (desc->image_row_pitch || desc->image_slice_pitch))
         return CL_INVALID_IMAGE_DESCRIPTOR;
      if (cl_int err = check_desc(c, desc, nullptr, CL_MEM_IMMUTABLE_EXT, true, &im, &p))
         return err == CL_INVALID_IMAGE_FORMAT_DESCRIPTOR && p->image ? err
                                                                      : CL_INVALID_IMAGE_DESCRIPTOR;
      if (name == CL_IMAGE_REQUIREMENTS_SIZE_EXT)
         return out.put<size_t>(p && p->image ? p->size : buffer_size(im));
   }
   const size_t align = name == CL_IMAGE_REQUIREMENTS_ROW_PITCH_ALIGNMENT_EXT ? pitch : base;
   return out.put<size_t>(util_next_power_of_two64(align * bpp));
}

cl_int CL_API_CALL
clGetImageInfo(cl_mem b, cl_image_info name, size_t size, void *value, size_t *size_ret)
{
   const Info out{size, value, size_ret};
   if (!valid_image(b))
      return CL_INVALID_MEM_OBJECT;
   const ImageInfo &im = *b->image;
   switch (name) {
   case CL_IMAGE_FORMAT:
      return out.put(im.format);
   case CL_IMAGE_ELEMENT_SIZE:
      return out.put<size_t>(im.bpp);
   case CL_IMAGE_ROW_PITCH:
      return out.put(im.desc.image_row_pitch);
   case CL_IMAGE_SLICE_PITCH:
      return out.put(im.desc.image_slice_pitch);
   case CL_IMAGE_WIDTH:
      return out.put(im.desc.image_width);
   case CL_IMAGE_HEIGHT:
      return out.put(im.desc.image_height);
   case CL_IMAGE_DEPTH:
      return out.put(im.desc.image_depth);
   case CL_IMAGE_ARRAY_SIZE:
      return out.put(im.desc.image_array_size);
   case CL_IMAGE_BUFFER:
      return out.put<cl_mem>(im.desc.mem_object);
   case CL_IMAGE_NUM_MIP_LEVELS:
      return out.put(im.desc.num_mip_levels);
   case CL_IMAGE_NUM_SAMPLES:
      return out.put(im.desc.num_samples);
   default:
      return CL_INVALID_VALUE;
   }
}

/* --- copies --------------------------------------------------------------------------------- */

/* One end of a copy: a texture, or rows in a buffer or in the application's memory. */
struct Side {
   Mem *mem = nullptr;
   char *host = nullptr;
   bool texture = false;
   size_t origin[3] = {}; /* of a texture */
   unsigned level = 0;
   Rect at = {}; /* of rows; in the storage or from host */
};

static Side
image_side(Mem *b, const ImagePart &p)
{
   Side s;
   s.mem = b;
   s.texture = !b->on_buffer();
   std::copy(p.origin, p.origin + 3, s.origin);
   s.level = p.level;
   const ImageInfo &im = *b->image;
   if (!s.texture)
      s.at = {{{b->offset + p.origin[0] * im.bpp, p.origin[1], p.origin[2]}}, im.row, im.slice};
   return s;
}

static Side
rows_side(Mem *b, char *host, size_t offset, size_t row, size_t slice)
{
   Side s;
   s.mem = b;
   s.host = host;
   s.at = {{{offset, 0, 0}}, row, slice};
   return s;
}

/* Can the GPU do it alone? */
static bool
gpu_copy(const Queue *q, const Side &d, const Side &s, const size_t *region, unsigned bpp)
{
   if (d.host || s.host)
      return false;
   if (d.texture == s.texture)
      return true;
   const Rect &rows = d.texture ? s.at : d.at;
   return q->pipe->image_copy_buffer && rows.row == region[0] * bpp &&
          (region[2] == 1 || rows.slice == rows.row * region[1]);
}

/* The same for an image, whose first layer may be in the middle of a texture. */
static pipe_box
image_box(const Mem *b, const pipe_resource *r, const size_t *origin, const size_t *region)
{
   pipe_box box = texture_box(r, origin, region);
   box.z += b->mem->layer;
   return box;
}

static cl_int
copy_pixels(Queue *q, const Side &d, const Side &s, const size_t *region, unsigned bpp)
{
   pipe_context *p = q->pipe;
   const Vec3 bytes = {{region[0] * bpp, region[1], region[2]}};
   pipe_resource *from = nullptr, *to = nullptr;
   size_t s0 = 0, sn = 0, d0 = 0, dn = 0;
   const auto span = [&](const Rect &r, size_t *start, size_t *n) {
      *start = r.at(0, 0);
      *n = r.at(bytes[1] - 1, bytes[2] - 1) + bytes[0] - *start;
   };
   span(s.at, &s0, &sn);
   span(d.at, &d0, &dn);
   if (s.mem)
      from = s.texture ? s.mem->mem->use_texture(q, false) : s.mem->mem->use(q, s0, sn, false);
   if (d.mem) /* a buffer with gaps between the rows also has one at its end, so use() keeps them */
      to = d.texture ? d.mem->mem->use_texture(q, true) : d.mem->mem->use(q, d0, dn, true);
   if ((s.mem && !from) || (d.mem && !to))
      return CL_OUT_OF_RESOURCES;

   if (gpu_copy(q, d, s, region, bpp)) {
      if (d.texture && s.texture) {
         const pipe_box src = image_box(s.mem, from, s.origin, region);
         const pipe_box dst = image_box(d.mem, to, d.origin, region);
         p->resource_copy_region(p, to, d.level, dst.x, dst.y, dst.z, from, s.level, &src);
      } else if (!d.texture && !s.texture) {
         for_rows(bytes, d.at, s.at,
                  [&](size_t i, size_t j, size_t n) { copy_range(q, to, i, from, j, n); });
      } else {
         const pipe_box b = d.texture ? image_box(d.mem, to, d.origin, region)
                                      : image_box(s.mem, from, s.origin, region);
         p->image_copy_buffer(p, to, from, d.texture ? s0 : d0, 0, 0, d.texture ? d.level : s.level,
                              &b);
      }
      return CL_SUCCESS;
   }

   /* Through the processor. Base pointers are moved so that Side::at stays valid. */
   const auto finish = [&](const char *src, const Rect &src_at) -> cl_int {
      if (d.texture) {
         texture_store(p, to, d.level, image_box(d.mem, to, d.origin, region), src + src_at.at(0, 0),
                       src_at.row, src_at.slice);
         return CL_SUCCESS;
      }
      const auto rows = [&](char *dst) {
         for_rows(bytes, d.at, src_at,
                  [&](size_t i, size_t j, size_t n) { memcpy(dst + i, src + j, n); });
      };
      if (d.host) {
         rows(d.host);
         return CL_SUCCESS;
      }
      Transfer t(p, to, d0, dn, PIPE_MAP_WRITE);
      if (!t.ptr)
         return CL_OUT_OF_RESOURCES;
      rows(t.ptr - d0);
      return CL_SUCCESS;
   };
   if (s.host)
      return finish(s.host, s.at);
   if (s.texture) {
      TextureMap t(p, from, s.level, PIPE_MAP_READ, image_box(s.mem, from, s.origin, region));
      return t.ptr ? finish(t.ptr, {{{0, 0, 0}}, t.row, t.slice}) : CL_OUT_OF_RESOURCES;
   }
   Transfer t(p, from, s0, sn, PIPE_MAP_READ);
   return t.ptr ? finish(t.ptr - s0, s.at) : CL_OUT_OF_RESOURCES;
}

/* --- commands ------------------------------------------------------------------------------- */

/* The mip level comes after the last coordinate, so origin has 4 values for some images. */
static cl_int
image_part(const Mem *b, const size_t *origin, const size_t *region, ImagePart *p)
{
   if (!origin || !region)
      return CL_INVALID_VALUE;
   const ImageInfo &im = *b->image;
   const unsigned coords = TYPES[type_index(im.desc.image_type)].coords;
   std::copy(origin, origin + 3, p->origin);
   p->level = 0;
   if (im.levels > 1) {
      const size_t level = origin[coords];
      if (level >= im.levels)
         return CL_INVALID_VALUE;
      p->level = level;
      if (coords < 3)
         p->origin[coords] = 0;
   }
   for (unsigned i = 0; i < 3; i++) {
      p->region[i] = region[i];
      if (!region[i] || !in_range(p->origin[i], region[i], im.level_size(i, p->level)))
         return CL_INVALID_VALUE;
   }
   return CL_SUCCESS;
}

static cl_int
check_image(const Queue *q, const Mem *b)
{
   if (cl_int err = check_on_queue(q, b))
      return err;
   if (!q->device->has_images())
      return CL_INVALID_OPERATION;
   return b->image->devices & (1u << b->ctx->device_index(q->device))
             ? CL_SUCCESS
             : CL_IMAGE_FORMAT_NOT_SUPPORTED;
}

/* Pitches of the application's memory, both filled in. The rows of a 1D array are its layers. */
static bool
host_pitches(const ImageInfo &im, const ImagePart &p, size_t *row, size_t *slice)
{
   const auto &t = TYPES[type_index(im.desc.image_type)];
   const size_t width = p.region[0] * im.bpp;
   if ((*row && *row < width) || (*slice && t.coords == t.dims && t.dims < 3))
      return false;
   *row = *row ? *row : width;
   if (t.pipe == PIPE_TEXTURE_1D_ARRAY) {
      if (*slice && *slice < *row)
         return false;
      *row = *slice ? *slice : *row;
      *slice = 0;
   }
   size_t least, all;
   if (!mul(*row, p.region[1], &least) || (*slice && *slice < least))
      return false;
   *slice = *slice ? *slice : least;
   return mul(*slice, p.region[2], &all);
}

static cl_int
host_copy(cl_command_queue q, cl_mem b, cl_bool block, const size_t *origin, const size_t *region,
          size_t row, size_t slice, char *ptr, cl_uint nw, const cl_event *wait, cl_event *ev,
          bool write)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   if (!valid_image(b))
      return CL_INVALID_MEM_OBJECT;
   if (!is_bool(block))
      return CL_INVALID_VALUE;
   if (cl_int err = wait_list_check(q, nw, wait))
      return err;
   if (cl_int err = check_image(q, b))
      return err;
   if (cl_int err = check_host_access(b, write))
      return err;
   ImagePart p;
   if (cl_int err = image_part(b, origin, region, &p))
      return err;
   if (!ptr || !host_pitches(*b->image, p, &row, &slice))
      return CL_INVALID_VALUE;
   const Side image = image_side(b, p), host = rows_side(nullptr, ptr, 0, row, slice);
   return enqueue(q, write ? CL_COMMAND_WRITE_IMAGE : CL_COMMAND_READ_IMAGE, {nw, wait}, ev, block,
                  CMD_HOST, {b}, [=](Queue *on) {
                     return write ? copy_pixels(on, image, host, p.region, b->image->bpp)
                                  : copy_pixels(on, host, image, p.region, b->image->bpp);
                  });
}

cl_int CL_API_CALL
clEnqueueReadImage(cl_command_queue q, cl_mem b, cl_bool block, const size_t *origin,
                   const size_t *region, size_t row, size_t slice, void *ptr, cl_uint nw,
                   const cl_event *wait, cl_event *ev)
{
   return host_copy(q, b, block, origin, region, row, slice, static_cast<char *>(ptr), nw, wait, ev,
                    false);
}

cl_int CL_API_CALL
clEnqueueWriteImage(cl_command_queue q, cl_mem b, cl_bool block, const size_t *origin,
                    const size_t *region, size_t row, size_t slice, const void *ptr, cl_uint nw,
                    const cl_event *wait, cl_event *ev)
{
   return host_copy(q, b, block, origin, region, row, slice,
                    static_cast<char *>(const_cast<void *>(ptr)), nw, wait, ev, true);
}

cl_int CL_API_CALL
clEnqueueCopyImage(cl_command_queue q, cl_mem src, cl_mem dst, const size_t *src_origin,
                   const size_t *dst_origin, const size_t *region, cl_uint nw,
                   const cl_event *wait, cl_event *ev)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   if (!valid_image(src) || !valid_image(dst))
      return CL_INVALID_MEM_OBJECT;
   if (cl_int err = wait_list_check(q, nw, wait))
      return err;
   if (cl_int err = check_image(q, src))
      return err;
   if (cl_int err = check_image(q, dst))
      return err;
   if (dst->flags & CL_MEM_IMMUTABLE_EXT)
      return CL_INVALID_OPERATION;
   const ImageInfo &im = *src->image;
   if (memcmp(&im.format, &dst->image->format, sizeof(im.format)))
      return CL_IMAGE_FORMAT_MISMATCH;
   ImagePart s, d;
   if (cl_int err = image_part(src, src_origin, region, &s))
      return err;
   if (cl_int err = image_part(dst, dst_origin, region, &d))
      return err;
   if (src->mem.get() == dst->mem.get() && src->offset == dst->offset && im.row == dst->image->row &&
       s.level == d.level) {
      bool apart = false;
      for (int i = 0; i < 3; i++)
         apart |= s.origin[i] + region[i] <= d.origin[i] || d.origin[i] + region[i] <= s.origin[i];
      if (!apart)
         return CL_MEM_COPY_OVERLAP;
   }
   const Side from = image_side(src, s), to = image_side(dst, d);
   const bool gpu = gpu_copy(q, to, from, region, im.bpp);
   return enqueue(q, CL_COMMAND_COPY_IMAGE, {nw, wait}, ev, false, gpu ? 0 : CMD_HOST, {src, dst},
                  [=](Queue *on) {
                     return copy_pixels(on, to, from, s.region, src->image->bpp);
                  });
}

/* The pixels lie in the buffer without gaps. */
static cl_int
buffer_copy(cl_command_queue q, cl_mem image, cl_mem buffer, const size_t *origin,
            const size_t *region, size_t offset, cl_uint nw, const cl_event *wait, cl_event *ev,
            bool to_image)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   if (!valid_image(image) || !valid_buffer(buffer))
      return CL_INVALID_MEM_OBJECT;
   if (cl_int err = wait_list_check(q, nw, wait))
      return err;
   if (cl_int err = check_image(q, image))
      return err;
   if (cl_int err = check_on_queue(q, buffer))
      return err;
   if ((to_image ? image : buffer)->flags & CL_MEM_IMMUTABLE_EXT)
      return CL_INVALID_OPERATION;
   ImagePart p;
   if (cl_int err = image_part(image, origin, region, &p))
      return err;
   const unsigned bpp = image->image->bpp;
   const size_t row = region[0] * bpp, slice = row * region[1];
   if (!in_range(offset, slice * region[2], buffer->size))
      return CL_INVALID_VALUE;
   const Side im = image_side(image, p),
              rows = rows_side(buffer, nullptr, buffer->offset + offset, row, slice);
   const Side &d = to_image ? im : rows, &s = to_image ? rows : im;
   return enqueue(q, to_image ? CL_COMMAND_COPY_BUFFER_TO_IMAGE : CL_COMMAND_COPY_IMAGE_TO_BUFFER,
                  {nw, wait}, ev, false, gpu_copy(q, d, s, region, bpp) ? 0 : CMD_HOST,
                  {image, buffer}, [=](Queue *on) {
                     return to_image ? copy_pixels(on, im, rows, p.region, bpp)
                                     : copy_pixels(on, rows, im, p.region, bpp);
                  });
}

cl_int CL_API_CALL
clEnqueueCopyImageToBuffer(cl_command_queue q, cl_mem src, cl_mem dst, const size_t *origin,
                           const size_t *region, size_t offset, cl_uint nw, const cl_event *wait,
                           cl_event *ev)
{
   return buffer_copy(q, src, dst, origin, region, offset, nw, wait, ev, false);
}

cl_int CL_API_CALL
clEnqueueCopyBufferToImage(cl_command_queue q, cl_mem src, cl_mem dst, size_t offset,
                           const size_t *origin, const size_t *region, cl_uint nw,
                           const cl_event *wait, cl_event *ev)
{
   return buffer_copy(q, dst, src, origin, region, offset, nw, wait, ev, true);
}

struct Pixel {
   alignas(16) uint8_t v[16];
};

/* Does the driver have a clear for these pixels? */
static bool
gpu_clear(const Queue *q, const Mem *b)
{
   const unsigned bpp = b->image->bpp;
   return b->on_buffer() ? q->pipe->clear_buffer && !(bpp & (bpp - 1)) &&
                              q->device->caps().hw_clear_buffer_sizes & bpp
                         : q->pipe->clear_texture != nullptr;
}

static cl_int
fill_pixels(Queue *q, Mem *b, const ImagePart &p, const Pixel &px)
{
   pipe_context *pipe = q->pipe;
   const unsigned bpp = b->image->bpp;
   if (!b->on_buffer()) {
      pipe_resource *r = b->mem->use_texture(q, true);
      if (!r)
         return CL_OUT_OF_RESOURCES;
      const pipe_box box = image_box(b, r, p.origin, p.region);
      (pipe->clear_texture ? pipe->clear_texture : u_default_clear_texture)(pipe, r, p.level, &box,
                                                                            px.v);
      return CL_SUCCESS;
   }
   const Rect at = image_side(b, p).at;
   const size_t width = p.region[0] * bpp;
   const size_t first = at.at(0, 0), n = at.at(p.region[1] - 1, 0) + width - first;
   pipe_resource *r = b->mem->use(q, first, n, true);
   if (!r)
      return CL_OUT_OF_RESOURCES;
   if (gpu_clear(q, b)) {
      for (size_t y = 0; y < p.region[1]; y++)
         pipe->clear_buffer(pipe, r, at.at(y, 0), width, px.v, bpp);
      return CL_SUCCESS;
   }
   Transfer t(pipe, r, first, n, PIPE_MAP_WRITE);
   if (!t.ptr)
      return CL_OUT_OF_RESOURCES;
   for (size_t y = 0; y < p.region[1]; y++)
      for (size_t x = 0; x < width; x += bpp)
         memcpy(t.ptr + y * at.row + x, px.v, bpp);
   return CL_SUCCESS;
}

cl_int CL_API_CALL
clEnqueueFillImage(cl_command_queue q, cl_mem b, const void *color, const size_t *origin,
                   const size_t *region, cl_uint nw, const cl_event *wait, cl_event *ev)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   if (!valid_image(b))
      return CL_INVALID_MEM_OBJECT;
   if (cl_int err = wait_list_check(q, nw, wait))
      return err;
   if (cl_int err = check_image(q, b))
      return err;
   if (b->flags & CL_MEM_IMMUTABLE_EXT)
      return CL_INVALID_OPERATION;
   ImagePart p;
   if (cl_int err = image_part(b, origin, region, &p))
      return err;
   if (!color)
      return CL_INVALID_VALUE;
   uint32_t rgba[4] = {}; /* of a depth image there is only one value */
   memcpy(rgba, color, b->image->format.image_channel_order == CL_DEPTH ? 4 : 16);
   Pixel px = {};
   util_format_pack_rgba(b->image->pipe, px.v, rgba, 1);
   return enqueue(q, CL_COMMAND_FILL_IMAGE, {nw, wait}, ev, false,
                  gpu_clear(q, b) ? 0 : CMD_HOST, {b},
                  [=](Queue *on) { return fill_pixels(on, b, p, px); });
}

/* --- map ------------------------------------------------------------------------------------- */

/* Between the image and what the application sees of it. */
cl_int
_cl_mem::sync_map(Queue *q, const Mapping &map, bool store)
{
   const Side im = image_side(this, map.part),
              host = rows_side(nullptr, map.ptr, 0, map.row, map.slice);
   return store ? copy_pixels(q, im, host, map.part.region, image->bpp)
                : copy_pixels(q, host, im, map.part.region, image->bpp);
}

void *CL_API_CALL
clEnqueueMapImage(cl_command_queue q, cl_mem b, cl_bool block, cl_map_flags flags,
                  const size_t *origin, const size_t *region, size_t *row, size_t *slice,
                  cl_uint nw, const cl_event *wait, cl_event *ev, cl_int *ret)
{
   const auto run = [&](cl_int *err) -> void * {
      if (!valid(q))
         return *err = CL_INVALID_COMMAND_QUEUE, nullptr;
      if (!valid_image(b))
         return *err = CL_INVALID_MEM_OBJECT, nullptr;
      if (!is_bool(block))
         return *err = CL_INVALID_VALUE, nullptr;
      if ((*err = wait_list_check(q, nw, wait)) || (*err = check_map_flags(b, flags)) ||
          (*err = check_image(q, b)))
         return nullptr;
      const ImageInfo &im = *b->image;
      const auto &t = TYPES[type_index(im.desc.image_type)];
      const bool slices = t.coords > t.dims || t.dims == 3;
      Mapping map = {};
      if (!row || (slices && !slice))
         return *err = CL_INVALID_VALUE, nullptr;
      if ((*err = image_part(b, origin, region, &map.part)))
         return nullptr;

      const ImagePart &p = map.part;
      map.writes = flags != CL_MAP_READ;
      if (char *host = b->host_ptr()) {
         map.row = im.row; /* between 1D layers it is the slice pitch */
         map.slice = im.slice;
         map.ptr = host + p.origin[0] * im.bpp + p.origin[1] * im.row + p.origin[2] * im.slice;
      } else {
         map.row = p.region[0] * im.bpp;
         map.slice = map.row * p.region[1];
         map.size = map.slice * p.region[2];
      }
      if (!(map.ptr = b->map_add(map)))
         return *err = CL_MAP_FAILURE, nullptr;

      const bool load = flags != CL_MAP_WRITE_INVALIDATE_REGION;
      *err = enqueue(q, CL_COMMAND_MAP_IMAGE, {nw, wait}, ev, block, load ? CMD_HOST : 0, {b},
                     [=](Queue *on) -> cl_int {
                        if (!load)
                           return CL_SUCCESS;
                        if (b->direct_on(on->device)) /* nothing to copy */
                           return b->mem->use(on, 0, 0, false) ? CL_SUCCESS : CL_OUT_OF_RESOURCES;
                        return b->sync_map(on, map, false);
                     });
      if (*err) {
         Mapping last;
         if (b->map_remove(map.ptr, &last) && !last.count)
            b->map_free(map.ptr);
         return nullptr;
      }
      *row = b->host_ptr() ? im.desc.image_row_pitch : map.row;
      if (slice)
         *slice = !slices ? 0 : t.pipe == PIPE_TEXTURE_1D_ARRAY ? map.row : map.slice;
      return map.ptr;
   };
   cl_int err = CL_SUCCESS;
   void *ptr = run(&err);
   if (ret)
      *ret = err;
   return ptr;
}

/* --- samplers ------------------------------------------------------------------------------- */

SamplerMode
sampler_mode(cl_addressing_mode address, cl_filter_mode filter, bool normalized)
{
   SamplerMode m;
   m.wrap = address == CL_ADDRESS_CLAMP             ? PIPE_TEX_WRAP_CLAMP_TO_BORDER
            : address == CL_ADDRESS_REPEAT          ? PIPE_TEX_WRAP_REPEAT
            : address == CL_ADDRESS_MIRRORED_REPEAT ? PIPE_TEX_WRAP_MIRROR_REPEAT
                                                    : PIPE_TEX_WRAP_CLAMP_TO_EDGE;
   m.linear = filter == CL_FILTER_LINEAR;
   m.unnormalized = !normalized;
   m.max_lod = FLT_MAX;
   return m;
}

static bool
is_filter(cl_bitfield v)
{
   return v == CL_FILTER_NEAREST || v == CL_FILTER_LINEAR;
}

static cl_sampler
create_sampler(cl_context c, const cl_sampler_properties *props, Sampler *s, cl_int *ret)
{
   cl_int err = CL_SUCCESS;
   const auto fail = [&](cl_int e) { err = err ? err : e; };
   if (!valid(c))
      fail(CL_INVALID_CONTEXT);
   uint64_t address = s->address, filter = s->filter, mip = s->mip_filter, norm = s->normalized;
   s->max_lod = FLT_MAX;
   if (props) {
      unsigned seen = 0;
      for (const cl_sampler_properties *p = props; *p; p += 2) {
         const uint64_t v = p[1];
         const uint32_t low = v;
         unsigned bit = 0;
         switch (*p) {
         case CL_SAMPLER_NORMALIZED_COORDS:
            norm = v;
            bit = 1;
            break;
         case CL_SAMPLER_ADDRESSING_MODE:
            address = v;
            bit = 2;
            break;
         case CL_SAMPLER_FILTER_MODE:
            filter = v;
            bit = 4;
            break;
         case CL_SAMPLER_MIP_FILTER_MODE_KHR:
            mip = v;
            bit = 8;
            break;
         case CL_SAMPLER_LOD_MIN_KHR: /* the bits of a float */
            memcpy(&s->min_lod, &low, 4);
            bit = 16;
            break;
         case CL_SAMPLER_LOD_MAX_KHR:
            memcpy(&s->max_lod, &low, 4);
            bit = 32;
            break;
         }
         if (!bit || seen & bit) {
            fail(CL_INVALID_VALUE);
            break;
         }
         seen |= bit;
         s->properties.push_back(p[0]);
         s->properties.push_back(p[1]);
      }
      s->properties.push_back(0);
   }
   if ((norm != CL_TRUE && norm != CL_FALSE) || !is_filter(filter) || !is_filter(mip) ||
       address < CL_ADDRESS_NONE || address > CL_ADDRESS_MIRRORED_REPEAT ||
       !(s->min_lod >= 0 && s->max_lod >= s->min_lod))
      fail(CL_INVALID_VALUE);
   if (!err) {
      bool some = false;
      for (const Device *d : c->devices)
         some |= d->has_images();
      if (!some)
         fail(CL_INVALID_OPERATION);
   }
   if (ret)
      *ret = err;
   if (err) {
      delete s;
      return nullptr;
   }
   s->ctx = Ref<Context>(c);
   s->normalized = norm;
   s->address = address;
   s->filter = filter;
   s->mip_filter = mip;
   s->mode = sampler_mode(address, filter, norm);
   s->mode.mip_linear = mip == CL_FILTER_LINEAR;
   s->mode.min_lod = s->min_lod;
   s->mode.max_lod = s->max_lod;
   return s;
}

cl_sampler CL_API_CALL
clCreateSampler(cl_context c, cl_bool normalized, cl_addressing_mode address,
                cl_filter_mode filter, cl_int *ret)
{
   auto *s = new Sampler;
   s->normalized = normalized;
   s->address = address;
   s->filter = filter;
   return create_sampler(c, nullptr, s, ret);
}

cl_sampler CL_API_CALL
clCreateSamplerWithProperties(cl_context c, const cl_sampler_properties *props, cl_int *ret)
{
   return create_sampler(c, props, new Sampler, ret);
}

cl_int CL_API_CALL
clRetainSampler(cl_sampler s)
{
   return valid(s) ? api_retain(s) : CL_INVALID_SAMPLER;
}

cl_int CL_API_CALL
clReleaseSampler(cl_sampler s)
{
   cl_uint left;
   if (!valid(s))
      return CL_INVALID_SAMPLER;
   if (cl_int err = api_release(s, &left))
      return err;
   if (!left)
      unref(s);
   return CL_SUCCESS;
}

cl_int CL_API_CALL
clGetSamplerInfo(cl_sampler s, cl_sampler_info name, size_t size, void *value, size_t *size_ret)
{
   const Info out{size, value, size_ret};
   if (!valid(s))
      return CL_INVALID_SAMPLER;
   switch (name) {
   case CL_SAMPLER_REFERENCE_COUNT:
      return out.put<cl_uint>(s->api_refs);
   case CL_SAMPLER_CONTEXT:
      return out.put<cl_context>(s->ctx.get());
   case CL_SAMPLER_NORMALIZED_COORDS:
      return out.put(s->normalized);
   case CL_SAMPLER_ADDRESSING_MODE:
      return out.put(s->address);
   case CL_SAMPLER_FILTER_MODE:
      return out.put(s->filter);
   case CL_SAMPLER_MIP_FILTER_MODE_KHR:
      return out.put(s->mip_filter);
   case CL_SAMPLER_LOD_MIN_KHR:
      return out.put(s->min_lod);
   case CL_SAMPLER_LOD_MAX_KHR:
      return out.put(s->max_lod);
   case CL_SAMPLER_PROPERTIES:
      return out.array(s->properties);
   default:
      return CL_INVALID_VALUE;
   }
}

/* --- for launches --------------------------------------------------------------------------- */

pipe_resource *
image_use(Queue *q, Mem *b, bool write)
{
   return b->on_buffer() ? b->mem->use(q, b->offset, b->size, write, true)
                         : b->mem->use_texture(q, write);
}

static pipe_tex2d_from_buf
rows_of(const Mem *b)
{
   const ImageInfo &im = *b->image;
   pipe_tex2d_from_buf v = {};
   v.offset = b->offset / im.bpp;
   v.row_stride = im.size[1] > 1 ? im.row / im.bpp : im.size[0];
   v.width = im.size[0];
   v.height = im.size[1];
   return v;
}

static unsigned
last_layer(const Mem *b, const pipe_resource *r, unsigned level)
{
   if (r->target == PIPE_TEXTURE_3D)
      return std::max(r->depth0 >> level, 1) - 1;
   return b->mem->layer + std::max<size_t>(b->image->desc.image_array_size, 1) - 1;
}

pipe_sampler_view *
image_sampler_view(pipe_context *p, const Mem *b, pipe_resource *r)
{
   const ImageInfo &im = *b->image;
   pipe_sampler_view v = {};
   v.format = im.pipe;
   /* The driver learns from the target that the kernel gives one coordinate. An image view has no
    * place for it.
    */
   v.target = b->on_buffer() && b->mem_type != CL_MEM_OBJECT_IMAGE1D
                 ? r->target
                 : TYPES[type_index(im.desc.image_type)].pipe;
   v.swizzle_r = PIPE_SWIZZLE_X;
   /* Some drivers do not spread the value of these formats themselves. */
   const bool spread = im.format.image_channel_order == CL_INTENSITY;
   v.swizzle_g = spread ? PIPE_SWIZZLE_X : PIPE_SWIZZLE_Y;
   v.swizzle_b = spread ? PIPE_SWIZZLE_X : PIPE_SWIZZLE_Z;
   v.swizzle_a = spread ? PIPE_SWIZZLE_X : PIPE_SWIZZLE_W;
   if (!b->on_buffer()) {
      v.u.tex.last_level = im.levels - 1;
      v.u.tex.first_layer = b->mem->layer;
      v.u.tex.last_layer = last_layer(b, r, 0);
   } else if (b->mem_type == CL_MEM_OBJECT_IMAGE1D_BUFFER) {
      v.u.buf.offset = b->offset;
      v.u.buf.size = b->size;
   } else {
      v.is_tex2d_from_buf = true;
      v.u.tex2d_from_buf = rows_of(b);
   }
   return p->create_sampler_view(p, r, &v);
}

void
image_view(const Mem *b, pipe_resource *r, bool read, unsigned level, pipe_image_view *v)
{
   *v = {};
   v->resource = r;
   v->format = b->image->pipe;
   v->access = v->shader_access = read ? PIPE_IMAGE_ACCESS_READ_WRITE : PIPE_IMAGE_ACCESS_WRITE;
   if (!b->on_buffer()) {
      v->u.tex.level = std::min(level, b->image->levels - 1);
      v->u.tex.first_layer = b->mem->layer;
      v->u.tex.last_layer = last_layer(b, r, v->u.tex.level);
   } else if (b->mem_type == CL_MEM_OBJECT_IMAGE1D_BUFFER) {
      v->u.buf.offset = b->offset;
      v->u.buf.size = b->size;
   } else {
      v->access |= PIPE_IMAGE_ACCESS_TEX2D_FROM_BUFFER;
      v->u.tex2d_from_buf = rows_of(b);
   }
}

void *
image_sampler(pipe_context *p, const SamplerMode &m)
{
   pipe_sampler_state s = {};
   s.wrap_s = s.wrap_t = s.wrap_r = m.wrap;
   s.min_img_filter = s.mag_img_filter = m.linear ? PIPE_TEX_FILTER_LINEAR : PIPE_TEX_FILTER_NEAREST;
   s.min_mip_filter = m.mip_linear ? PIPE_TEX_MIPFILTER_LINEAR : PIPE_TEX_MIPFILTER_NEAREST;
   s.unnormalized_coords = m.unnormalized;
   s.min_lod = m.min_lod;
   s.max_lod = m.max_lod;
   return p->create_sampler_state(p, &s);
}
