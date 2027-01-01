/*
 * SPDX-License-Identifier: MIT
 */
#ifndef GALLIUM_OPENCL_GL_H
#define GALLIUM_OPENCL_GL_H

#include "core.h"

#include "GL/mesa_glinterop.h"

/* The GL context that an OpenCL context shares objects with. All calls go to Mesa's own interface in
 * the GL library that the application has loaded.
 */
struct GlContext {
   void *display = nullptr, *context = nullptr;
   bool glx = false;
   mesa_glinterop_device_info info = {};

   /* egl, glx: the displays. No context: *out stays empty. */
   static cl_int open(void *context, void *egl, void *glx, std::shared_ptr<GlContext> *out);
   Device *device() const; /* nullptr: none of ours */
   cl_int export_object(mesa_glinterop_export_in *in, mesa_glinterop_export_out *out) const;
   /* Gives all GL work on the objects to the kernel. fd: when it is done, -1: it is. */
   cl_int flush(std::vector<mesa_glinterop_export_in> &objects, int *fd) const;
   cl_int export_sync(cl_GLsync sync, int *fd) const;

private:
   int call_flush(unsigned n, mesa_glinterop_export_in *in, mesa_glinterop_flush_out *out) const;
};

/* Takes the GL and EGL names out of a list of context properties. */
struct GlProperties {
   void *context = nullptr, *egl = nullptr, *glx = nullptr;
   bool take(const cl_context_properties *p); /* false: it is something else */
};

#endif
