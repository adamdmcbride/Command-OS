/*
 * Copyright 2023 Antonio Gomes.
 * SPDX-License-Identifier: MIT
 *
 * Objects of OpenGL and EGL: cl_khr_gl_sharing, cl_khr_gl_event, cl_khr_egl_image and
 * cl_khr_egl_event. Ported from rusticl core/gl.rs, api/context.rs, api/memory.rs and api/event.rs.
 *
 * Nothing is copied. Buffers, textures, single faces of cube maps and renderbuffers are the memory of
 * the GL object.
 */
#include "gl.h"

#include <cerrno>
#include <dlfcn.h>
#include <poll.h>
#include <thread>
#include <unistd.h>

#include "GL/glcorearb.h"
#include "drm-uapi/drm_fourcc.h"

#include "memory.h"

/* --- the GL library --------------------------------------------------------------------------- */

template <typename F>
static F
gl_function(const char *name)
{
   using Get = void *(*)(const char *);
   const bool glx = name[0] == 'g';
   const char *get = glx ? "glXGetProcAddress" : "eglGetProcAddress";
   void *p = dlsym(RTLD_DEFAULT, get);
   if (!p) /* loaded, but not for everybody */
      if (void *lib = dlopen(glx ? "libGL.so.1" : "libEGL.so.1", RTLD_LAZY | RTLD_NOLOAD)) {
         p = dlsym(lib, get);
         dlclose(lib); /* the application has it open */
      }
   return p ? reinterpret_cast<F>(reinterpret_cast<Get>(p)(name)) : nullptr;
}

static cl_int
interop_error(int e)
{
   switch (e) {
   case MESA_GLINTEROP_SUCCESS:
      return CL_SUCCESS;
   case MESA_GLINTEROP_OUT_OF_RESOURCES:
      return CL_OUT_OF_RESOURCES;
   case MESA_GLINTEROP_INVALID_OPERATION:
      return CL_INVALID_OPERATION;
   case MESA_GLINTEROP_INVALID_CONTEXT:
   case MESA_GLINTEROP_INVALID_DISPLAY:
      return CL_INVALID_GL_SHAREGROUP_REFERENCE_KHR;
   case MESA_GLINTEROP_INVALID_TARGET:
   case MESA_GLINTEROP_INVALID_OBJECT:
      return CL_INVALID_GL_OBJECT;
   case MESA_GLINTEROP_INVALID_MIP_LEVEL:
      return CL_INVALID_MIP_LEVEL;
   default:
      return CL_OUT_OF_HOST_MEMORY;
   }
}

/* Calls name with egl or glX in front. The types of the two only differ in their handles. */
template <typename... A>
static int
interop(bool glx, const char *egl_name, const char *glx_name, A... a)
{
   auto fn = gl_function<int (*)(A...)>(glx ? glx_name : egl_name);
   return fn ? fn(a...) : MESA_GLINTEROP_INVALID_CONTEXT;
}

cl_int
GlContext::open(void *context, void *egl, void *glx, std::shared_ptr<GlContext> *out)
{
   if (egl && glx)
      return CL_INVALID_OPERATION;
   if (!context)
      return CL_SUCCESS;
   if (!egl && !glx)
      return CL_INVALID_GL_SHAREGROUP_REFERENCE_KHR;
   auto g = std::make_shared<GlContext>();
   g->context = context;
   g->glx = glx;
   g->display = glx ? glx : egl;
   g->info.version = 4;
   const int e = interop(g->glx, "eglGLInteropQueryDeviceInfoMESA", "glXGLInteropQueryDeviceInfoMESA",
                         g->display, context, &g->info);
   if (e)
      return interop_error(e);
   *out = std::move(g);
   return CL_SUCCESS;
}

Device *
GlContext::device() const
{
   static_assert(sizeof(info.device_uuid) == CL_UUID_SIZE_KHR);
   char uuid[CL_UUID_SIZE_KHR];
   if (info.version < 3) /* no UUID */
      return nullptr;
   for (Device *d : Platform::get()->devices)
      if (d->has_gl_sharing()) {
         d->screen->get_device_uuid(d->screen, uuid);
         if (!memcmp(uuid, info.device_uuid, sizeof(uuid)))
            return d;
      }
   return nullptr;
}

cl_int
GlContext::export_object(mesa_glinterop_export_in *in, mesa_glinterop_export_out *out) const
{
   return interop_error(interop(glx, "eglGLInteropExportObjectMESA", "glXGLInteropExportObjectMESA",
                                display, context, in, out));
}

int
GlContext::call_flush(unsigned n, mesa_glinterop_export_in *in, mesa_glinterop_flush_out *out) const
{
   return interop(glx, "eglGLInteropFlushObjectsMESA", "glXGLInteropFlushObjectsMESA", display,
                  context, n, in, out);
}

cl_int
GlContext::flush(std::vector<mesa_glinterop_export_in> &objects, int *fd) const
{
   mesa_glinterop_flush_out out = {};
   out.version = 1;
   out.fence_fd = fd;
   *fd = -1;
   return interop_error(call_flush(objects.size(), objects.data(), &out));
}

cl_int
GlContext::export_sync(cl_GLsync sync, int *fd) const
{
   mesa_glinterop_flush_out out = {};
   out.version = 2;
   out.fence_fd = fd;
   out.export_sync = reinterpret_cast<GLsync>(sync);
   *fd = -1;
   const cl_int err = interop_error(call_flush(0, nullptr, &out));
   return err ? err : out.version < 2 ? CL_INVALID_OPERATION : CL_SUCCESS; /* it did not look */
}

/* --- contexts --------------------------------------------------------------------------------- */

bool
GlProperties::take(const cl_context_properties *p)
{
   void *v = reinterpret_cast<void *>(p[1]);
   switch (p[0]) {
   case CL_GL_CONTEXT_KHR:
      context = v;
      return true;
   case CL_EGL_DISPLAY_KHR:
      egl = v;
      return true;
   case CL_GLX_DISPLAY_KHR:
      glx = v;
      return true;
   default:
      return false;
   }
}

cl_int CL_API_CALL
clGetGLContextInfoKHR(const cl_context_properties *props, cl_gl_context_info name, size_t size,
                      void *value, size_t *size_ret)
{
   const Info out{size, value, size_ret};
   GlProperties names;
   for (const cl_context_properties *p = props; p && *p; p += 2) {
      for (const cl_context_properties *o = props; o != p; o += 2)
         if (*o == *p)
            return CL_INVALID_PROPERTY;
      if (p[0] == CL_CONTEXT_PLATFORM) {
         if (reinterpret_cast<cl_platform_id>(p[1]) != Platform::get())
            return CL_INVALID_PLATFORM;
      } else if (!names.take(p)) {
         return CL_INVALID_PROPERTY;
      }
   }
   std::shared_ptr<GlContext> gl;
   if (cl_int err = GlContext::open(names.context, names.egl, names.glx, &gl))
      return err;
   if (!gl)
      return CL_INVALID_GL_SHAREGROUP_REFERENCE_KHR;
   if (name != CL_CURRENT_DEVICE_FOR_GL_CONTEXT_KHR && name != CL_DEVICES_FOR_GL_CONTEXT_KHR)
      return CL_INVALID_VALUE;
   Device *d = gl->device();
   return d ? out.put<cl_device_id>(d) : out.none();
}

/* --- objects ---------------------------------------------------------------------------------- */

static bool
is_face(cl_GLenum t)
{
   return t >= GL_TEXTURE_CUBE_MAP_POSITIVE_X && t <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z;
}

static const struct {
   cl_GLenum gl;
   cl_channel_order order;
   cl_channel_type type;
} GL_FORMATS[] = {
   {GL_RGBA8, CL_RGBA, CL_UNORM_INT8},
   {GL_SRGB8_ALPHA8, CL_sRGBA, CL_UNORM_INT8},
   {GL_RGBA, CL_RGBA, CL_UNORM_INT8},
   {GL_UNSIGNED_INT_8_8_8_8_REV, CL_RGBA, CL_UNORM_INT8},
   {GL_BGRA, CL_BGRA, CL_UNORM_INT8},
   {GL_RGBA8I, CL_RGBA, CL_SIGNED_INT8},
   {GL_RGBA16I, CL_RGBA, CL_SIGNED_INT16},
   {GL_RGBA32I, CL_RGBA, CL_SIGNED_INT32},
   {GL_RGBA8UI, CL_RGBA, CL_UNSIGNED_INT8},
   {GL_RGBA16UI, CL_RGBA, CL_UNSIGNED_INT16},
   {GL_RGBA32UI, CL_RGBA, CL_UNSIGNED_INT32},
   {GL_RGBA8_SNORM, CL_RGBA, CL_SNORM_INT8},
   {GL_RGBA16, CL_RGBA, CL_UNORM_INT16},
   {GL_RGBA16_SNORM, CL_RGBA, CL_SNORM_INT16},
   {GL_RGBA16F, CL_RGBA, CL_HALF_FLOAT},
   {GL_RGBA32F, CL_RGBA, CL_FLOAT},
   {GL_R8, CL_R, CL_UNORM_INT8},
   {GL_R8_SNORM, CL_R, CL_SNORM_INT8},
   {GL_R16, CL_R, CL_UNORM_INT16},
   {GL_R16_SNORM, CL_R, CL_SNORM_INT16},
   {GL_R16F, CL_R, CL_HALF_FLOAT},
   {GL_R32F, CL_R, CL_FLOAT},
   {GL_R8I, CL_R, CL_SIGNED_INT8},
   {GL_R16I, CL_R, CL_SIGNED_INT16},
   {GL_R32I, CL_R, CL_SIGNED_INT32},
   {GL_R8UI, CL_R, CL_UNSIGNED_INT8},
   {GL_R16UI, CL_R, CL_UNSIGNED_INT16},
   {GL_R32UI, CL_R, CL_UNSIGNED_INT32},
   {GL_RG8, CL_RG, CL_UNORM_INT8},
   {GL_RG8_SNORM, CL_RG, CL_SNORM_INT8},
   {GL_RG16, CL_RG, CL_UNORM_INT16},
   {GL_RG16_SNORM, CL_RG, CL_SNORM_INT16},
   {GL_RG16F, CL_RG, CL_HALF_FLOAT},
   {GL_RG32F, CL_RG, CL_FLOAT},
   {GL_RG8I, CL_RG, CL_SIGNED_INT8},
   {GL_RG16I, CL_RG, CL_SIGNED_INT16},
   {GL_RG32I, CL_RG, CL_SIGNED_INT32},
   {GL_RG8UI, CL_RG, CL_UNSIGNED_INT8},
   {GL_RG16UI, CL_RG, CL_UNSIGNED_INT16},
   {GL_RG32UI, CL_RG, CL_UNSIGNED_INT32},
};

static bool
find_format(cl_GLenum gl, cl_image_format *f)
{
   for (const auto &o : GL_FORMATS)
      if (o.gl == gl) {
         *f = {o.order, o.type};
         return true;
      }
   return false;
}

static bool
flags_ok(cl_mem_flags f)
{
   return f == CL_MEM_READ_WRITE || f == CL_MEM_READ_ONLY || f == CL_MEM_WRITE_ONLY;
}

/* Until the file is ready. */
static cl_int
wait_file(int fd)
{
   pollfd p = {fd, POLLIN, 0};
   int r;
   while ((r = poll(&p, 1, -1)) < 0 && errno == EINTR)
      ;
   close(fd);
   return r > 0 && !(p.revents & POLLNVAL) ? CL_COMPLETE : CL_OUT_OF_RESOURCES;
}

static mesa_glinterop_export_in
interop_name(cl_GLenum target, cl_GLuint name, cl_mem_flags flags)
{
   mesa_glinterop_export_in in = {};
   in.version = 2;
   in.target = target;
   in.obj = name;
   in.access = flags & CL_MEM_READ_ONLY    ? MESA_GLINTEROP_ACCESS_READ_ONLY
               : flags & CL_MEM_WRITE_ONLY ? MESA_GLINTEROP_ACCESS_WRITE_ONLY
                                           : MESA_GLINTEROP_ACCESS_READ_WRITE;
   return in;
}

static cl_mem
create_texture_object(cl_context c, cl_mem_flags flags, cl_GLenum target,
                      const mesa_glinterop_export_out &o, External &from, cl_int *ret)
{
   cl_image_format f;
   if (!find_format(o.internal_format, &f))
      return mem_fail(CL_INVALID_IMAGE_FORMAT_DESCRIPTOR, ret);
   cl_image_desc d = {};
   d.image_width = o.width;
   d.image_height = o.height;
   /* Mesa says 0 if the texture was not made with glTexStorage. */
   from.levels = target == GL_TEXTURE_RECTANGLE ? 1 : o.view_numlevels;
   from.layer = o.view_minlayer;
   if (o.view_minlevel)
      return mem_fail(CL_OUT_OF_RESOURCES, ret); /* nothing says how large level 0 is */
   switch (target) {
   case GL_TEXTURE_1D:
      d.image_type = CL_MEM_OBJECT_IMAGE1D;
      break;
   case GL_TEXTURE_1D_ARRAY:
      d.image_type = CL_MEM_OBJECT_IMAGE1D_ARRAY;
      d.image_array_size = o.height;
      break;
   case GL_TEXTURE_2D_ARRAY:
      d.image_type = CL_MEM_OBJECT_IMAGE2D_ARRAY;
      d.image_array_size = o.depth;
      break;
   case GL_TEXTURE_3D:
      d.image_type = CL_MEM_OBJECT_IMAGE3D;
      d.image_depth = o.depth;
      break;
   default:
      d.image_type = CL_MEM_OBJECT_IMAGE2D;
      if (is_face(target))
         from.layer += target - GL_TEXTURE_CUBE_MAP_POSITIVE_X;
   }
   from.layers = from.layer + std::max<size_t>(d.image_array_size, 1);
   if (is_face(target))
      from.layers = std::max(from.layers, 6u);
   return create_image(c, flags, &f, &d, nullptr, from, ret);
}

static cl_mem
create_from_gl(cl_context c, cl_mem_flags flags, cl_GLenum target, cl_GLint level, cl_GLuint name,
               cl_int *ret)
{
   if (!valid(c) || !c->gl)
      return mem_fail(CL_INVALID_CONTEXT, ret);
   flags = flags ? flags : CL_MEM_READ_WRITE;
   if (!flags_ok(flags))
      return mem_fail(CL_INVALID_VALUE, ret);
   if (level)
      return mem_fail(CL_INVALID_MIP_LEVEL, ret);

   /* Before the export: the driver may bring the object into a form that others can use. */
   std::vector<mesa_glinterop_export_in> in = {interop_name(target, name, flags)};
   int fence;
   if (cl_int err = c->gl->flush(in, &fence))
      return mem_fail(err, ret);
   if (fence >= 0 && wait_file(fence) < 0)
      return mem_fail(CL_OUT_OF_RESOURCES, ret);
   mesa_glinterop_export_out o = {};
   o.version = 2;
   o.dmabuf_fd = -1;
   if (cl_int err = c->gl->export_object(&in[0], &o))
      return mem_fail(err, ret);
   if (o.version < 2 || o.dmabuf_fd < 0) { /* no sizes, or no memory to share */
      if (o.dmabuf_fd >= 0)
         close(o.dmabuf_fd);
      return mem_fail(CL_OUT_OF_RESOURCES, ret);
   }

   External from;
   from.on = from.layout = true;
   from.owned = false; /* one way out for all below */
   from.h.type = WINSYS_HANDLE_TYPE_FD;
   from.h.handle = o.dmabuf_fd;
   from.h.modifier = o.modifier;
   from.h.stride = o.stride;
   cl_mem m = nullptr;
   cl_int err = CL_SUCCESS;
   if (target == GL_ARRAY_BUFFER || target == GL_TEXTURE_BUFFER) {
      from.h.stride = 0;
      from.offset = o.buf_offset;
      if (o.buf_size <= 0)
         err = CL_INVALID_GL_OBJECT;
      else
         m = create_buffer(c, flags, o.buf_size, nullptr, from, &err);
      if (m && target == GL_TEXTURE_BUFFER) {
         cl_image_format f;
         cl_image_desc d = {};
         cl_mem image = nullptr;
         if (!find_format(o.internal_format, &f)) {
            err = CL_INVALID_IMAGE_FORMAT_DESCRIPTOR;
         } else {
            d.image_type = CL_MEM_OBJECT_IMAGE1D_BUFFER;
            d.image_width = o.buf_size / format_size(f);
            d.mem_object = m;
            image = clCreateImage(c, flags, &f, &d, nullptr, &err);
         }
         clReleaseMemObject(m); /* the image keeps it */
         m = image;
      }
   } else {
      m = create_texture_object(c, flags, target, o, from, &err);
   }
   close(o.dmabuf_fd);
   if (m) {
      m->gl_target = target;
      m->gl_name = name;
   }
   if (ret)
      *ret = err;
   return m;
}

static bool
is_texture_2d(cl_GLenum t)
{
   return t == GL_TEXTURE_2D || t == GL_TEXTURE_RECTANGLE || is_face(t);
}

static bool
is_texture(cl_GLenum t)
{
   return is_texture_2d(t) || t == GL_TEXTURE_1D || t == GL_TEXTURE_1D_ARRAY ||
          t == GL_TEXTURE_BUFFER || t == GL_TEXTURE_2D_ARRAY || t == GL_TEXTURE_3D;
}

cl_mem CL_API_CALL
clCreateFromGLTexture(cl_context c, cl_mem_flags flags, cl_GLenum target, cl_GLint level,
                      cl_GLuint texture, cl_int *ret)
{
   if (valid(c) && !is_texture(target))
      return mem_fail(CL_INVALID_VALUE, ret);
   return create_from_gl(c, flags, target, level, texture, ret);
}

cl_mem CL_API_CALL
clCreateFromGLTexture2D(cl_context c, cl_mem_flags flags, cl_GLenum target, cl_GLint level,
                        cl_GLuint texture, cl_int *ret)
{
   if (valid(c) && !is_texture_2d(target))
      return mem_fail(CL_INVALID_VALUE, ret);
   return create_from_gl(c, flags, target, level, texture, ret);
}

cl_mem CL_API_CALL
clCreateFromGLTexture3D(cl_context c, cl_mem_flags flags, cl_GLenum target, cl_GLint level,
                        cl_GLuint texture, cl_int *ret)
{
   if (valid(c) && target != GL_TEXTURE_3D)
      return mem_fail(CL_INVALID_VALUE, ret);
   return create_from_gl(c, flags, target, level, texture, ret);
}

cl_mem CL_API_CALL
clCreateFromGLBuffer(cl_context c, cl_mem_flags flags, cl_GLuint buffer, cl_int *ret)
{
   return create_from_gl(c, flags, GL_ARRAY_BUFFER, 0, buffer, ret);
}

cl_mem CL_API_CALL
clCreateFromGLRenderbuffer(cl_context c, cl_mem_flags flags, cl_GLuint buffer, cl_int *ret)
{
   return create_from_gl(c, flags, GL_RENDERBUFFER, 0, buffer, ret);
}

cl_int CL_API_CALL
clGetGLObjectInfo(cl_mem b, cl_gl_object_type *type, cl_GLuint *name)
{
   if (!valid(b))
      return CL_INVALID_MEM_OBJECT;
   if (!b->gl_target)
      return CL_INVALID_GL_OBJECT;
   if (name)
      *name = b->gl_name;
   if (type)
      switch (b->gl_target) {
      case GL_ARRAY_BUFFER:
         *type = CL_GL_OBJECT_BUFFER;
         break;
      case GL_TEXTURE_BUFFER:
         *type = CL_GL_OBJECT_TEXTURE_BUFFER;
         break;
      case GL_RENDERBUFFER:
         *type = CL_GL_OBJECT_RENDERBUFFER;
         break;
      case GL_TEXTURE_1D:
         *type = CL_GL_OBJECT_TEXTURE1D;
         break;
      case GL_TEXTURE_1D_ARRAY:
         *type = CL_GL_OBJECT_TEXTURE1D_ARRAY;
         break;
      case GL_TEXTURE_2D_ARRAY:
         *type = CL_GL_OBJECT_TEXTURE2D_ARRAY;
         break;
      case GL_TEXTURE_3D:
         *type = CL_GL_OBJECT_TEXTURE3D;
         break;
      default:
         *type = CL_GL_OBJECT_TEXTURE2D;
      }
   return CL_SUCCESS;
}

cl_int CL_API_CALL
clGetGLTextureInfo(cl_mem b, cl_gl_texture_info name, size_t size, void *value, size_t *size_ret)
{
   const Info out{size, value, size_ret};
   if (!valid(b))
      return CL_INVALID_MEM_OBJECT;
   if (!is_texture(b->gl_target))
      return CL_INVALID_GL_OBJECT;
   switch (name) {
   case CL_GL_TEXTURE_TARGET:
      return out.put<cl_GLenum>(b->gl_target);
   case CL_GL_MIPMAP_LEVEL:
      return out.put<cl_GLint>(0);
   default:
      return CL_INVALID_VALUE;
   }
}

/* --- commands --------------------------------------------------------------------------------- */

static cl_int
check_gl_objects(cl_command_queue q, cl_uint n, const cl_mem *list, cl_uint nw, const cl_event *wait)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   if (cl_int err = wait_list_check(q, nw, wait))
      return err;
   if (!q->context->gl)
      return CL_INVALID_CONTEXT;
   if (!n != !list)
      return CL_INVALID_VALUE;
   for (cl_uint i = 0; i < n; i++)
      if (!valid(list[i]))
         return CL_INVALID_MEM_OBJECT;
   for (cl_uint i = 0; i < n; i++) {
      if (!list[i]->gl_target)
         return CL_INVALID_GL_OBJECT;
      if (list[i]->ctx.get() != q->context.get())
         return CL_INVALID_CONTEXT;
   }
   return CL_SUCCESS;
}

/* A file that closes with the last copy of the command. */
struct File {
   std::atomic<uint32_t> refs{1};
   int fd;
   explicit File(int f) : fd(f) {}
   static void destroy(File *f)
   {
      close(f->fd);
      delete f;
   }
};

cl_int CL_API_CALL
clEnqueueAcquireGLObjects(cl_command_queue q, cl_uint n, const cl_mem *list, cl_uint nw,
                          const cl_event *wait, cl_event *ev)
{
   if (cl_int err = check_gl_objects(q, n, list, nw, wait))
      return err;
   /* GL work of this thread has to come first, so its flush cannot wait for the worker. */
   std::vector<mesa_glinterop_export_in> in;
   for (cl_uint i = 0; i < n; i++)
      in.push_back(interop_name(list[i]->gl_target, list[i]->gl_name, list[i]->flags));
   int fd = -1;
   if (n)
      if (cl_int err = q->context->gl->flush(in, &fd))
         return err;
   if (fd < 0)
      return exchange(q, CL_COMMAND_ACQUIRE_GL_OBJECTS, n, list, nw, wait, ev);
   auto file = Ref<File>::adopt(new File(fd));
   return enqueue(q, CL_COMMAND_ACQUIRE_GL_OBJECTS, {nw, wait}, ev, false, 0, {list, n},
                  [file](Queue *on) -> cl_int {
                     pipe_context *p = on->pipe;
                     pipe_screen *s = p->screen;
                     pipe_fence_handle *f = nullptr;
                     p->create_fence_fd(p, &f, file->fd, PIPE_FD_TYPE_NATIVE_SYNC);
                     if (!f)
                        return CL_OUT_OF_RESOURCES;
                     p->fence_server_sync(p, f, 0);
                     s->fence_reference(s, &f, nullptr);
                     return CL_SUCCESS;
                  });
}

cl_int CL_API_CALL
clEnqueueReleaseGLObjects(cl_command_queue q, cl_uint n, const cl_mem *list, cl_uint nw,
                          const cl_event *wait, cl_event *ev)
{
   if (cl_int err = check_gl_objects(q, n, list, nw, wait))
      return err;
   return exchange(q, CL_COMMAND_RELEASE_GL_OBJECTS, n, list, nw, wait, ev);
}

/* --- EGL images ------------------------------------------------------------------------------- */

static bool
fourcc_format(uint32_t fourcc, cl_image_format *f)
{
   static const struct {
      uint32_t fourcc;
      cl_channel_order order;
      cl_channel_type type;
   } list[] = {
      {DRM_FORMAT_ABGR8888, CL_RGBA, CL_UNORM_INT8},
      {DRM_FORMAT_XBGR8888, CL_RGBA, CL_UNORM_INT8},
      {DRM_FORMAT_ARGB8888, CL_BGRA, CL_UNORM_INT8},
      {DRM_FORMAT_XRGB8888, CL_BGRA, CL_UNORM_INT8},
      {DRM_FORMAT_R8, CL_R, CL_UNORM_INT8},
      {DRM_FORMAT_GR88, CL_RG, CL_UNORM_INT8},
      {DRM_FORMAT_R16, CL_R, CL_UNORM_INT16},
      {DRM_FORMAT_GR1616, CL_RG, CL_UNORM_INT16},
      {DRM_FORMAT_ABGR16161616, CL_RGBA, CL_UNORM_INT16},
      {DRM_FORMAT_ABGR16161616F, CL_RGBA, CL_HALF_FLOAT},
      {DRM_FORMAT_XBGR16161616F, CL_RGBA, CL_HALF_FLOAT},
      {DRM_FORMAT_RGB565, CL_RGB, CL_UNORM_SHORT_565},
      {DRM_FORMAT_XRGB2101010, CL_RGB, CL_UNORM_INT_101010},
   };
   for (const auto &o : list)
      if (o.fourcc == fourcc) {
         *f = {o.order, o.type};
         return true;
      }
   return false;
}

cl_mem CL_API_CALL
clCreateFromEGLImageKHR(cl_context c, CLeglDisplayKHR display, CLeglImageKHR image,
                        cl_mem_flags flags, const cl_egl_image_properties_khr *props, cl_int *ret)
{
   if (!valid(c))
      return mem_fail(CL_INVALID_CONTEXT, ret);
   if (!flags_ok(flags))
      return mem_fail(CL_INVALID_VALUE, ret);
   if (props && *props)
      return mem_fail(CL_INVALID_PROPERTY, ret);
   External from;
   for (const Device *d : c->devices)
      if (!d->has_images() || from.check_devices(c))
         return mem_fail(CL_INVALID_OPERATION, ret);

   mesa_glinterop_image_out o = {};
   o.version = 1;
   o.fd = -1;
   const int e = interop(false, "eglGLInteropExportImageMESA", "", static_cast<void *>(display),
                         static_cast<void *>(image), &o);
   if (e)
      return mem_fail(e == MESA_GLINTEROP_UNSUPPORTED ? CL_INVALID_OPERATION
                                                      : CL_INVALID_EGL_OBJECT_KHR, ret);
   from.on = from.layout = true;
   from.owned = false;
   from.h.type = WINSYS_HANDLE_TYPE_FD;
   from.h.handle = o.fd;
   from.h.modifier = o.modifier;
   from.h.stride = o.stride;
   from.h.offset = o.offset;
   cl_image_format f;
   cl_image_desc d = {};
   d.image_type = CL_MEM_OBJECT_IMAGE2D;
   d.image_width = o.width;
   d.image_height = o.height;
   cl_mem m = nullptr;
   cl_int err = CL_IMAGE_FORMAT_NOT_SUPPORTED;
   if (o.num_planes == 1 && fourcc_format(o.fourcc, &f))
      m = create_image(c, flags, &f, &d, nullptr, from, &err);
   if (o.fd >= 0)
      close(o.fd);
   if (m)
      m->egl = true;
   if (ret)
      *ret = err;
   return m;
}

static cl_int
enqueue_egl(cl_command_type type, cl_command_queue q, cl_uint n, const cl_mem *list, cl_uint nw,
            const cl_event *wait, cl_event *ev)
{
   if (!valid(q))
      return CL_INVALID_COMMAND_QUEUE;
   if (cl_int err = wait_list_check(q, nw, wait))
      return err;
   if (!n != !list)
      return CL_INVALID_VALUE;
   for (cl_uint i = 0; i < n; i++)
      if (!valid(list[i]))
         return CL_INVALID_MEM_OBJECT;
   for (cl_uint i = 0; i < n; i++) {
      if (!list[i]->egl)
         return CL_INVALID_EGL_OBJECT_KHR;
      if (list[i]->ctx.get() != q->context.get())
         return CL_INVALID_CONTEXT;
   }
   return exchange(q, type, n, list, nw, wait, ev);
}

cl_int CL_API_CALL
clEnqueueAcquireEGLObjectsKHR(cl_command_queue q, cl_uint n, const cl_mem *list, cl_uint nw,
                              const cl_event *wait, cl_event *ev)
{
   return enqueue_egl(CL_COMMAND_ACQUIRE_EGL_OBJECTS_KHR, q, n, list, nw, wait, ev);
}

cl_int CL_API_CALL
clEnqueueReleaseEGLObjectsKHR(cl_command_queue q, cl_uint n, const cl_mem *list, cl_uint nw,
                              const cl_event *wait, cl_event *ev)
{
   return enqueue_egl(CL_COMMAND_RELEASE_EGL_OBJECTS_KHR, q, n, list, nw, wait, ev);
}

/* --- events ----------------------------------------------------------------------------------- */

static cl_event
event_fail(cl_int err, cl_int *ret)
{
   if (ret)
      *ret = err;
   return nullptr;
}

/* An event that a thread completes with the result of wait. */
template <typename F>
static cl_event
outside_event(cl_context c, cl_command_type type, cl_int *ret, F wait)
{
   auto *e = new Event(c, nullptr, type, Event::user);
   std::thread([on = Ref<Event>(e), wait] { on->set_finished(wait()); }).detach();
   if (ret)
      *ret = CL_SUCCESS;
   return e;
}

cl_event CL_API_CALL
clCreateEventFromGLsyncKHR(cl_context c, cl_GLsync sync, cl_int *ret)
{
   if (!valid(c) || !c->gl)
      return event_fail(CL_INVALID_CONTEXT, ret);
   if (!sync)
      return event_fail(CL_INVALID_GL_OBJECT, ret);
   int fd;
   if (cl_int err = c->gl->export_sync(sync, &fd))
      return event_fail(err, ret);
   if (fd >= 0)
      return outside_event(c, CL_COMMAND_GL_FENCE_SYNC_OBJECT_KHR, ret,
                           [fd] { return wait_file(fd); });
   if (ret)
      *ret = CL_SUCCESS;
   return new Event(c, nullptr, CL_COMMAND_GL_FENCE_SYNC_OBJECT_KHR, CL_COMPLETE);
}

cl_event CL_API_CALL
clCreateEventFromEGLSyncKHR(cl_context c, CLeglSyncKHR sync, CLeglDisplayKHR display, cl_int *ret)
{
   constexpr int32_t SYNC_TYPE = 0x30F7, FENCE = 0x30F9, NATIVE = 0x3144, SATISFIED = 0x30F6;
   if (!valid(c))
      return event_fail(CL_INVALID_CONTEXT, ret);
   auto attribute =
      gl_function<unsigned (*)(void *, void *, int32_t, int32_t *)>("eglGetSyncAttribKHR");
   auto wait = gl_function<int32_t (*)(void *, void *, int32_t, uint64_t)>("eglClientWaitSyncKHR");
   int32_t type = 0;
   if (!sync || !attribute || !wait || !attribute(display, sync, SYNC_TYPE, &type) ||
       (type != FENCE && type != NATIVE))
      return event_fail(CL_INVALID_EGL_OBJECT_KHR, ret);
   return outside_event(c, CL_COMMAND_EGL_FENCE_SYNC_OBJECT_KHR, ret, [=] {
      return wait(display, sync, 0, UINT64_MAX) == SATISFIED ? CL_COMPLETE : CL_OUT_OF_RESOURCES;
   });
}
