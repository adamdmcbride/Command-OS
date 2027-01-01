/*
 * Copyright 2020 Red Hat.
 * SPDX-License-Identifier: MIT
 *
 * The platform, the ICD entry points and contexts.
 * Ported from rusticl core/platform.rs, api/platform.rs, api/icd.rs, core/context.rs and
 * api/context.rs.
 */
#include "core.h"
#include "gl.h"
#include "kernel.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

/* --- setup ---------------------------------------------------------------------------------- */

static bool
has_word(const char *list, const char *word)
{
   const size_t n = strlen(word);
   for (const char *p = list; p; p = strchr(p, ',') ? strchr(p, ',') + 1 : nullptr)
      if (!strncmp(p, word, n) && (p[n] == ',' || !p[n]))
         return true;
   return false;
}

const Debug &
debug()
{
   static Debug d = [] {
      Debug r;
      if (const char *e = getenv("GALLIUM_CL_DEBUG")) {
         r.sync = has_word(e, "sync");
         r.program = has_word(e, "program");
         r.clc = has_word(e, "clc");
         r.nir = has_word(e, "nir");
         r.no_variants = has_word(e, "no_variants");
         r.validate = has_word(e, "validate_spirv");
         r.allow_invalid = has_word(e, "allow_invalid_spirv");
         r.reuse_context = !has_word(e, "no_reuse_context");
      }
      if (const char *e = getenv("GALLIUM_CL_FEATURES")) {
         r.fp64 = has_word(e, "fp64");
         r.image_from_buffer = has_word(e, "image_from_buffer");
      }
      return r;
   }();
   return d;
}

Obj::Obj(ObjType t) : type(t)
{
   /* The loader gives its data to the platform once; every object carries it. */
   if (t != ObjType::platform && t != ObjType::device)
      dispatch_data = Platform::get()->dispatch_data;
}

_cl_platform_id::_cl_platform_id() : Obj(TYPE), version(CL_MAKE_VERSION(1, 0, 0))
{
   compiler_init();
   for (const ScreenDesc &s : load_screens()) {
      auto *d = new Device(s.screen, s.driver, s.software, s.pci);
      if (d->init())
         devices.push_back(d);
      else
         delete d;
   }
   svm_setup(devices);
   for (Device *d : devices)
      d->init_reports();

   /* The default device: rather the integrated GPU than one that has to wake up first. */
   auto score = [](const Device *d) {
      int v = d->dev_type == CL_DEVICE_TYPE_CUSTOM ? -100
              : d->dev_type == CL_DEVICE_TYPE_CPU  ? 0
              : d->caps().uma                      ? 100
                                                   : 10;
      return v - (d->driver == "zink");
   };
   Device *best = nullptr;
   for (Device *d : devices)
      if (!best || score(d) >= score(best))
         best = d;
   if (best)
      best->is_default = true;

   /* The extensions of the loader, then what all devices have. */
   cl_name_version icd = {};
   icd.version = CL_MAKE_VERSION(2, 0, 0);
   strcpy(icd.name, "cl_khr_icd");
   extensions.push_back(icd);
   if (!devices.empty()) {
      for (const cl_name_version &e : devices[0]->extensions) {
         const bool all = std::all_of(devices.begin(), devices.end(), [&](const Device *d) {
            return std::any_of(d->extensions.begin(), d->extensions.end(),
                               [&](const cl_name_version &o) {
                                  return o.version == e.version && !strcmp(o.name, e.name);
                               });
         });
         if (all)
            extensions.push_back(e);
      }
   }
   for (const cl_name_version &e : extensions) {
      if (!extension_str.empty())
         extension_str += ' ';
      extension_str += e.name;
   }

   for (const Device *d : devices)
      version = std::max(version, d->version);
   version_str = "OpenCL " + std::to_string(CL_VERSION_MAJOR(version)) + "." +
                 std::to_string(CL_VERSION_MINOR(version)) + " ";
}

Platform *
Platform::get()
{
   /* Never destroyed: threads and the application may still use it while the process exits. */
   static Platform *p = new Platform;
   return p;
}

/* --- platform API --------------------------------------------------------------------------- */

static bool
is_platform(cl_platform_id p)
{
   return p && p == Platform::get();
}

cl_int CL_API_CALL
clGetPlatformIDs(cl_uint n, cl_platform_id *list, cl_uint *count)
{
   if ((!n && list) || (!list && !count))
      return CL_INVALID_VALUE;
   Platform *p = Platform::get();
   if (list)
      *list = p;
   if (count)
      *count = 1;
   return CL_SUCCESS;
}

PUBLIC cl_int CL_API_CALL
clIcdGetPlatformIDsKHR(cl_uint n, cl_platform_id *list, cl_uint *count)
{
   return clGetPlatformIDs(n, list, count);
}

template <typename F>
static bool
all_devices(const Platform *p, F fn)
{
   return !p->devices.empty() && std::all_of(p->devices.begin(), p->devices.end(), fn);
}

/* The handle types that every device has. */
static std::vector<cl_uint>
common(const Platform *p, std::vector<cl_uint> (Device::*types)() const)
{
   std::vector<cl_uint> r;
   if (p->devices.empty())
      return r;
   for (cl_uint t : (p->devices[0]->*types)())
      if (all_devices(p, [&](const Device *d) {
             const std::vector<cl_uint> o = (d->*types)();
             return std::find(o.begin(), o.end(), t) != o.end();
          }))
         r.push_back(t);
   return r;
}

PUBLIC cl_int CL_API_CALL
clGetPlatformInfo(cl_platform_id p, cl_platform_info name, size_t size, void *value,
                  size_t *size_ret)
{
   const Info out{size, value, size_ret};
   if (!is_platform(p))
      return CL_INVALID_PLATFORM;
   switch (name) {
   case CL_PLATFORM_PROFILE:
      return out.str("FULL_PROFILE");
   case CL_PLATFORM_VERSION:
      return out.str(p->version_str.c_str());
   case CL_PLATFORM_NUMERIC_VERSION:
      return out.put(p->version);
   case CL_PLATFORM_NAME:
      return out.str("Gallium OpenCL");
   case CL_PLATFORM_VENDOR:
      return out.str("Mesa/X.org");
   case CL_PLATFORM_EXTENSIONS:
      return out.str(p->extension_str.c_str());
   case CL_PLATFORM_EXTENSIONS_WITH_VERSION:
      return out.array(p->extensions);
   case CL_PLATFORM_SEMAPHORE_TYPES_KHR:
      if (!all_devices(p, [](const Device *d) { return d->has_semaphores(); }))
         return out.none();
      return out.put<cl_semaphore_type_khr>(CL_SEMAPHORE_TYPE_BINARY_KHR);
   case CL_PLATFORM_SEMAPHORE_IMPORT_HANDLE_TYPES_KHR:
   case CL_PLATFORM_SEMAPHORE_EXPORT_HANDLE_TYPES_KHR:
      return out.array(common(p, &Device::semaphore_handles));
   case CL_PLATFORM_EXTERNAL_MEMORY_IMPORT_HANDLE_TYPES_KHR:
      return out.array(common(p, &Device::memory_handles));
   case CL_PLATFORM_HOST_TIMER_RESOLUTION:
      return out.put<cl_ulong>(1);
   case CL_PLATFORM_ICD_SUFFIX_KHR:
      return out.str("MESA");
   default:
      return CL_INVALID_VALUE;
   }
}

cl_int CL_API_CALL
clUnloadPlatformCompiler(cl_platform_id p)
{
   return is_platform(p) ? CL_SUCCESS : CL_INVALID_PLATFORM;
}

cl_int CL_API_CALL
clUnloadCompiler(void)
{
   return CL_SUCCESS;
}

static bool
device_type_ok(cl_device_type t)
{
   const cl_device_type all = CL_DEVICE_TYPE_DEFAULT | CL_DEVICE_TYPE_CPU | CL_DEVICE_TYPE_GPU |
                              CL_DEVICE_TYPE_ACCELERATOR | CL_DEVICE_TYPE_CUSTOM;
   return t && (t == CL_DEVICE_TYPE_ALL || !(t & ~all));
}

static std::vector<cl_device_id>
devices_of_type(cl_device_type t)
{
   std::vector<cl_device_id> r;
   for (Device *d : Platform::get()->devices) {
      const cl_device_type have = d->dev_type | (d->is_default ? CL_DEVICE_TYPE_DEFAULT : 0);
      if (t & have)
         r.push_back(d);
   }
   return r;
}

cl_int CL_API_CALL
clGetDeviceIDs(cl_platform_id p, cl_device_type t, cl_uint n, cl_device_id *list, cl_uint *count)
{
   if (!is_platform(p))
      return CL_INVALID_PLATFORM;
   if (!device_type_ok(t))
      return CL_INVALID_DEVICE_TYPE;
   if ((!n && list) || (!list && !count))
      return CL_INVALID_VALUE;
   const auto devs = devices_of_type(t);
   if (devs.empty())
      return CL_DEVICE_NOT_FOUND;
   if (count)
      *count = devs.size();
   if (list)
      std::copy_n(devs.begin(), std::min<size_t>(n, devs.size()), list);
   return CL_SUCCESS;
}

/* --- contexts ------------------------------------------------------------------------------- */

void
_cl_context::destroy(_cl_context *c)
{
   for (auto d = c->dtors.rbegin(); d != c->dtors.rend(); ++d)
      d->fn(c, d->data);
   c->type = ObjType::dead;
   delete c;
}

int
_cl_context::device_index(const Device *d) const
{
   for (size_t i = 0; i < devices.size(); i++)
      if (devices[i] == d)
         return i;
   return -1;
}

uint64_t
_cl_context::max_mem_alloc() const
{
   uint64_t v = UINT64_MAX;
   for (const Device *d : devices)
      v = std::min(v, d->max_mem_alloc());
   return v;
}

static cl_context
context_fail(cl_int err, cl_int *ret)
{
   if (ret)
      *ret = err;
   return nullptr;
}

cl_context CL_API_CALL
clCreateContext(const cl_context_properties *props, cl_uint n, const cl_device_id *devs,
                void(CL_CALLBACK *notify)(const char *, const void *, size_t, void *), void *data,
                cl_int *ret)
{
   if ((!notify && data) || !devs || !n)
      return context_fail(CL_INVALID_VALUE, ret);

   GlProperties names;
   std::vector<cl_context_properties> copy;
   for (const cl_context_properties *p = props; p && *p; p += 2) {
      for (const cl_context_properties *o = props; o != p; o += 2)
         if (*o == *p)
            return context_fail(CL_INVALID_PROPERTY, ret);
      switch (p[0]) {
      case CL_CONTEXT_PLATFORM:
         if (!is_platform(reinterpret_cast<cl_platform_id>(p[1])))
            return context_fail(CL_INVALID_PLATFORM, ret);
         break;
      case CL_CONTEXT_INTEROP_USER_SYNC:
         if (p[1] != CL_TRUE && p[1] != CL_FALSE)
            return context_fail(CL_INVALID_PROPERTY, ret);
         break;
      default:
         if (!names.take(p))
            return context_fail(CL_INVALID_PROPERTY, ret);
      }
      copy.insert(copy.end(), {p[0], p[1]});
   }
   if (props)
      copy.push_back(0);

   std::vector<Device *> list;
   for (cl_uint i = 0; i < n; i++) {
      if (!valid(devs[i]))
         return context_fail(CL_INVALID_DEVICE, ret);
      if (std::find(list.begin(), list.end(), devs[i]) == list.end())
         list.push_back(devs[i]);
   }
   if (list.size() > 31) /* Storage::valid has a bit for each and one for the host */
      return context_fail(CL_OUT_OF_RESOURCES, ret);

   std::shared_ptr<GlContext> gl;
   if (cl_int err = GlContext::open(names.context, names.egl, names.glx, &gl))
      return context_fail(err, ret);
   if (gl && (list.size() != 1 || gl->device() != list[0]))
      return context_fail(CL_INVALID_OPERATION, ret);

   auto *c = new (std::nothrow) Context;
   if (!c)
      return context_fail(CL_OUT_OF_HOST_MEMORY, ret);
   c->devices = std::move(list);
   c->properties = std::move(copy);
   c->gl = std::move(gl);
   if (ret)
      *ret = CL_SUCCESS;
   return c;
}

cl_context CL_API_CALL
clCreateContextFromType(const cl_context_properties *props, cl_device_type t,
                        void(CL_CALLBACK *notify)(const char *, const void *, size_t, void *),
                        void *data, cl_int *ret)
{
   if (!device_type_ok(t))
      return context_fail(CL_INVALID_DEVICE_TYPE, ret);
   const auto devs = devices_of_type(t);
   if (devs.empty())
      return context_fail(CL_DEVICE_NOT_FOUND, ret);
   return clCreateContext(props, devs.size(), devs.data(), notify, data, ret);
}

cl_int CL_API_CALL
clRetainContext(cl_context c)
{
   return valid(c) ? api_retain(c) : CL_INVALID_CONTEXT;
}

cl_int CL_API_CALL
clReleaseContext(cl_context c)
{
   cl_uint left;
   if (!valid(c))
      return CL_INVALID_CONTEXT;
   if (cl_int err = api_release(c, &left))
      return err;
   if (!left)
      unref(c);
   return CL_SUCCESS;
}

cl_int CL_API_CALL
clSetContextDestructorCallback(cl_context c, void(CL_CALLBACK *fn)(cl_context, void *), void *data)
{
   if (!valid(c))
      return CL_INVALID_CONTEXT;
   if (!fn)
      return CL_INVALID_VALUE;
   std::lock_guard<std::mutex> l(c->m);
   c->dtors.push_back({fn, data});
   return CL_SUCCESS;
}

cl_int CL_API_CALL
clGetContextInfo(cl_context c, cl_context_info name, size_t size, void *value, size_t *size_ret)
{
   const Info out{size, value, size_ret};
   if (!valid(c))
      return CL_INVALID_CONTEXT;
   switch (name) {
   case CL_CONTEXT_REFERENCE_COUNT:
      return out.put<cl_uint>(c->api_refs);
   case CL_CONTEXT_NUM_DEVICES:
      return out.put<cl_uint>(c->devices.size());
   case CL_CONTEXT_DEVICES:
      return out.array(c->devices);
   case CL_CONTEXT_PROPERTIES:
      return out.array(c->properties);
   default:
      return CL_INVALID_VALUE;
   }
}
