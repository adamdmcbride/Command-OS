/*
 * Copyright 2020 Red Hat.
 * SPDX-License-Identifier: MIT
 *
 * Programs. Ported from rusticl core/program.rs and mesa/compiler/clc/spirv.rs.
 */
#ifndef GALLIUM_OPENCL_PROGRAM_H
#define GALLIUM_OPENCL_PROGRAM_H

#include "core.h"

#include "compiler/clc/clc.h"

/* A SPIR-V module. Never changes, so builds share it without a lock. */
struct Spirv {
   std::atomic<uint32_t> refs{1};
   clc_binary bin = {};
   clc_parsed_spirv info = {};
   bool parsed = false;
   unsigned address_bits = 0; /* of its memory model, 0 if it has none */

   static Ref<Spirv> adopt(clc_binary bin, bool parse); /* takes over the memory */
   static Ref<Spirv> copy(const void *data, size_t size, bool parse);
   static void destroy(Spirv *s);
   const clc_kernel_info *kernel(const char *name) const;
};

struct KernelCode; /* kernel.h */

struct BuildOptions {
   std::string raw;
   std::vector<std::string> args; /* for clang */
   cl_version target = 0;         /* -cl-std, 0 without */
   bool library = false;
   bool uniform = false;          /* -cl-uniform-work-group-size */

   bool parse(const char *text);  /* for build and compile */
   bool parse_link(const char *text);
};

/* The result of one build for one device. Replaced as a whole by the next one. */
struct DeviceBuild {
   cl_build_status status = CL_BUILD_NONE;
   cl_program_binary_type type = CL_PROGRAM_BINARY_TYPE_NONE;
   std::string options, log;
   Ref<Spirv> spirv;
   bool uniform_groups = false;
   std::vector<Ref<KernelCode>> kernels;
   size_t globals_size = 0;
};

/* compile.cpp: once, before the drivers start and before anything else of the compiler. */
void compiler_init();
/* compile.cpp: compiles all kernels of an executable. Returns nullptr or what went wrong. */
const char *compile_kernels(Device *d, DeviceBuild *b);

/* cache.cpp: nullptr if there is none. */
struct disk_cache;
disk_cache *compiler_cache();

struct _cl_program : Obj {
   static constexpr ObjType TYPE = ObjType::program;
   static constexpr cl_int INVALID = CL_INVALID_PROGRAM;
   enum class Kind { source, il, binary, linked };

   const Kind kind;
   Ref<Context> ctx;
   std::vector<Device *> devices;
   std::string source;
   Ref<Spirv> il;
   std::atomic<int> kernels{0}; /* cl_kernel objects made from it */

   mutable std::mutex m;
   std::vector<DeviceBuild> builds;                      /* guarded by m, order of devices */
   std::vector<clc_spirv_specialization> spec_constants; /* guarded by m */

   _cl_program(Context *c, Kind k, std::vector<Device *> devs)
      : Obj(TYPE), kind(k), ctx(c), devices(std::move(devs)), builds(devices.size())
   {
   }
   static void destroy(_cl_program *p);
   int index(const Device *d) const;
   std::vector<std::string> kernel_names() const; /* m must be held */
};
using Program = _cl_program;

#endif
