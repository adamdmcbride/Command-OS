/*
 * Copyright 2020 Red Hat.
 * SPDX-License-Identifier: MIT
 *
 * Kernels: what compile.cpp makes out of SPIR-V and kernel.cpp launches.
 * Ported from rusticl core/kernel.rs.
 */
#ifndef GALLIUM_OPENCL_KERNEL_H
#define GALLIUM_OPENCL_KERNEL_H

#include "program.h"

struct nir_shader;
struct u_printf_info;

enum class ArgKind : uint8_t {
   constant, /* passed by value */
   global,
   constmem,
   local,
   image,    /* write only */
   rw_image,
   texture,  /* read only */
   sampler,
};

struct KernelArg {
   std::string name, type_name;
   ArgKind kind = ArgKind::constant;
   uint32_t size = 0; /* of a value */
   unsigned type_qualifier = 0, access_qualifier = 0; /* bits of clc.h */
   bool dead = false; /* no variant reads it */
};

/* One thing the front end writes into the input block of a kernel. */
struct Slot {
   enum Kind : uint8_t {
      arg,
      constants,       /* address of the constant data */
      global_offset,
      global_size,
      group_offset,    /* changes when a launch is split */
      num_groups,
      enqueued_local,
      work_dim,
      printf_buffer,
      image_info,      /* what the queries of an image argument return: 3 x 16 bits */
      globals,         /* address of the program-scope variables */
      enqueue_buffer,  /* where the kernel puts its launches */
      clock,           /* address of the counter that stands for the clock */
   };
   Kind kind;
   uint16_t index; /* of the argument */
   uint32_t offset;
};

/* A pointer among initial data. The data already has the offset inside of the variable. */
struct PointerLink {
   uint32_t at, target; /* the place of the pointer, the place of the variable */
   bool in_constants;   /* the variable is there, not in the program-scope variables */
};

/* Which argument a view of a driver slot belongs to. */
struct ImageUse {
   uint16_t arg;
   uint8_t level;
};
struct SamplerUse {
   static constexpr uint16_t inlined = UINT16_MAX;
   uint16_t arg;
   SamplerMode mode; /* of one in the source */
};

/* Compiled code. The slots are complete: nothing else is looked up at a launch. */
struct Variant {
   uint32_t input_size = 0;
   uint32_t shared_size = 0;
   unsigned address_bits = 32;
   std::vector<Slot> slots;
   std::vector<uint16_t> textures; /* the argument of each; order of the driver's slots */
   std::vector<ImageUse> images;
   std::vector<SamplerUse> samplers;
   pipe_resource *constants = nullptr;
   u_printf_info *printf = nullptr; /* ralloc */
   unsigned printf_count = 0;
   nir_shader *nir = nullptr;       /* ralloc; none if cso is there */
   void *cso = nullptr;             /* shared by all contexts of the device */
};

struct KernelCode {
   enum { any, fast }; /* fast: no offsets, whole groups, the size of the hint */

   std::atomic<uint32_t> refs{1};
   Device *device;
   std::string name;
   std::vector<KernelArg> args;
   std::string attributes;
   size_t group_size[3] = {};   /* required, or 0 */
   uint32_t group_hint[3] = {}; /* or 0 */
   unsigned subgroup_size = 0, num_subgroups = 0; /* required, or 0 */
   Variant v[2];
   bool has_fast = false;
   /* Program-scope variables: every kernel of a program sees all of them, at the same places. */
   std::vector<char> globals_data;
   std::vector<PointerLink> globals_links, constant_links;
   pipe_resource *globals = nullptr; /* one for all kernels of a build */

   std::mutex m;
   bool info_known = false; /* guarded by m; the rest never changes afterwards */
   pipe_compute_state_object_info info = {}; /* the worst of the variants */
   bool enqueues = false; /* starts other kernels */

   explicit KernelCode(Device *d) : device(d) {}
   static void destroy(KernelCode *k);
   bool learn_info(); /* before the first launch */
   const Variant &variant(int i) const { return v[i == fast && has_fast ? fast : any]; }
};

/* compile.cpp. The driver gets its own copy of the code. */
void *variant_cso(pipe_context *p, const Variant &v);
void variant_free(Variant *v); /* the ralloc parts */

/* Gives k the variables: *shared, which the first kernel creates. Returns what went wrong. */
const char *globals_attach(KernelCode *k, pipe_resource **shared);
/* Fills in the pointers and writes the data to its buffer r. */
const char *upload_linked(Device *d, pipe_resource *r, std::vector<char> data,
                          const std::vector<PointerLink> &links, pipe_resource *globals,
                          pipe_resource *constants, unsigned address_bits);

struct ArgValue {
   enum Kind : uint8_t { unset, null, constant, buffer, local, image, sampler, pointer };
   Kind kind = unset;
   uint32_t at = 0; /* of a constant in the data block */
   size_t size = 0; /* of a pointer: its value */
   Mem *mem = nullptr; /* a weak reference */
   SamplerMode mode; /* of a sampler */
};

/* The specification forbids kernels to keep their arguments alive, so they hold weak references to
 * memory objects.
 */
struct _cl_kernel : Obj {
   static constexpr ObjType TYPE = ObjType::kernel;
   static constexpr cl_int INVALID = CL_INVALID_KERNEL;

   Ref<Program> program;
   std::string name;
   std::vector<Ref<KernelCode>> code;   /* order of the program's devices, may be null */
   std::vector<bool> uniform;           /* same order: groups may not differ in size */
   std::vector<ArgValue> values;
   std::vector<char> data;              /* of all constants */
   unsigned missing;                    /* arguments that are not set */
   /* What it uses besides the arguments: clSetKernelExecInfo. */
   std::vector<uint64_t> svm_pointers, device_pointers;

   explicit _cl_kernel(Program *p);
   static void destroy(_cl_kernel *k);
   const std::vector<KernelArg> &args() const { return any_code()->args; }
   const KernelCode *any_code() const;
   const KernelCode *code_for(const Device *d) const;
   void set(unsigned i, const ArgValue &v);
};
using Kernel = _cl_kernel;

/* A good work-group size for a grid of work-items. */
void suggest_local_size(const KernelCode &k, unsigned dim, const size_t grid[3], uint32_t block[3]);

/* What the launches of one queue reuse. */
struct Compute {
   /* While the launches run that a kernel has asked for. */
   struct Tree {
      std::vector<pipe_resource *> reach; /* what the first kernel could reach, its children can */
      ~Tree();
   };
   Tree *tree = nullptr;
   pipe_resource *enqueue = nullptr;
   uint64_t enqueue_address = 0;
   unsigned grids = 0; /* of the command, with the kernels it starts */
   cl_int piece(Queue *q);

   Ref<KernelCode> bound;
   int bound_variant = -1;
   void *own_cso = nullptr; /* if the device cannot share compiled code between contexts */
   bool has_input = false;
   std::vector<char> input;
   std::vector<pipe_resource *> res;
   std::vector<uint32_t *> handles;
   std::vector<pipe_resource *> indirect; /* reached only through pointers */
   pipe_resource *printf = nullptr;

   /* Images of the launch that is being recorded, and all samplers so far. */
   std::vector<pipe_sampler_view *> views;
   std::vector<pipe_image_view> images;
   std::vector<void *> samplers;
   std::vector<std::pair<SamplerMode, void *>> sampler_states;
   unsigned bound_samplers = 0;

   /* The last suggested work-group size. */
   const KernelCode *local_for = nullptr;
   unsigned local_dim = 0;
   size_t local_grid[3];
   uint32_t local[3];

   bool bind(Queue *q, const KernelCode &k, int variant);
   void *sampler(pipe_context *p, const SamplerMode &m);
   void bind_images(pipe_context *p);
   void drop_images(pipe_context *p, bool bound);
   void release(Queue *q); /* before the context goes to another queue */
};

#endif
