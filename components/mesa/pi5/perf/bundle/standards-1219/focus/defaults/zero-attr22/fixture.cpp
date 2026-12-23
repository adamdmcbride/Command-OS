// Copyright 2026 Command contributors. SPDX-License-Identifier: MIT
// Exercise the extracted command-buffer decision and dynamic attribute
// mapping. The fixtures replace Mesa object ownership and binary packing.
#include "v3dv_zero_gpu.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

using U = uint32_t;
using VkDeviceSize = uint64_t;
constexpr int MAX_VERTEX_ATTRIBS = 8;
constexpr U MAX_VBS = 4, VERT_ATTRIB_GENERIC0 = 1, BROADCOM_SHADER_VERTEX = 0;
constexpr U VK_FORMAT_UNDEFINED = 0, VK_FORMAT_R32_UINT = 1,
            VK_FORMAT_R32_SFLOAT = 2, VK_FORMAT_R32G32_SFLOAT = 3;
constexpr U VK_VERTEX_INPUT_RATE_INSTANCE = 1, VK_COMMAND_BUFFER_LEVEL_PRIMARY = 0,
            VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT = 4,
            V3DV_CMD_DIRTY_VERTEX_BUFFER = 16;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "failed line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
#define BITFIELD_BIT(n) (1u << (n))
#define u_foreach_bit(b, mask) for (U it = (mask), b; it && (b = u_bit_scan(&it), true); )
#define v3dX(fn) fn
#define v3d_X(unused, fn) fn
#define cl_packet_length(unused) 16

static U u_bit_scan(U *bits) {
   const U bit = __builtin_ctz(*bits);
   *bits &= *bits - 1;
   return bit;
}
static U vk_format_get_blocksize(U format) {
   CHECK(format >= 1 && format <= 3);
   return format == VK_FORMAT_R32G32_SFLOAT ? 8 : 4;
}
static void pack_attribute_record(uint8_t *, U, U) {}
struct v3dv_pipeline_vertex_attrib { U binding, offset, vk_format; bool missing; };
struct v3dv_pipeline_vertex_binding { bool instance_rate; U instance_divisor; };
struct vk_vertex_attribute_state { U binding, offset, format; };
struct vk_vertex_input_state {
   U bindings_valid, attributes_valid;
   struct { U input_rate, divisor; } bindings[MAX_VBS];
   vk_vertex_attribute_state attributes[MAX_VERTEX_ATTRIBS];
};
struct vk_dynamic_graphics_state {
   vk_vertex_input_state *vi;
   U vi_binding_strides[MAX_VBS];
};
struct v3d_vs_prog_data {
   int32_t driver_location_map[MAX_VERTEX_ATTRIBS + VERT_ATTRIB_GENERIC0];
   U int_inputs_mask;
};
struct Variant { struct { v3d_vs_prog_data *vs; } prog_data; };
struct Shared { Variant *variants[1]; };
struct v3dv_pipeline {
   bool dynamic_vi;
   Shared *shared_data;
   v3dv_pipeline_vertex_attrib va[MAX_VERTEX_ATTRIBS];
   v3dv_pipeline_vertex_binding vb[MAX_VBS];
};
struct v3dv_dynamic_vertex_input {
   const v3dv_pipeline *pipeline;
   U va_count;
   v3dv_pipeline_vertex_attrib va[MAX_VERTEX_ATTRIBS];
   v3dv_pipeline_vertex_binding vb[MAX_VBS];
   uint8_t vertex_attrs[16 * MAX_VERTEX_ATTRIBS];
};
struct v3dv_bo { U offset, size; };
struct Allocation { v3dv_bo *bo; };
struct v3dv_buffer { Allocation *mem; VkDeviceSize mem_offset; };
struct v3dv_vertex_binding { v3dv_buffer *buffer; VkDeviceSize size, offset; };
struct v3dv_cmd_buffer_state {
   struct { v3dv_pipeline *pipeline; } gfx;
   v3dv_zero_draw zero_draw;
   bool zero_active, zero_patch, zero_unresolved, resuming, suspending;
   v3dv_bo *zero_count_bo;
   U zero_count_va, dirty;
   v3dv_vertex_binding vertex_bindings[MAX_VBS];
};
struct v3dv_cmd_buffer {
   v3dv_cmd_buffer_state state;
   struct { vk_dynamic_graphics_state dynamic_graphics_state; U level; } vk;
   U usage_flags;
};
#include "driver.inc"

struct Scenario {
   bool dynamic, mapped, present, instance, bound;
   U divisor, stride, offset, format, range;
   bool mixed;
   bool candidate, fetch; // Expected binding prefilter, actual GPU resolver.
};

int main(int argc, char **argv) {
   CHECK(argc == 2);
   const bool fixed = std::strcmp(argv[1], "fixed") == 0;
   CHECK(fixed || std::strcmp(argv[1], "baseline") == 0);
   U trials = 0, surplus = 0, spurious_refusal = 0, genuine_refusal = 0;
   v3dv_bo bo{0x2000, 4096};
   Allocation alloc{&bo};
   v3dv_buffer buffer{&alloc, 16};
   v3d_vs_prog_data vs{};
   Variant shader{{&vs}};
   Shared shared{{&shader}};
   v3dv_pipeline pipeline{};
   pipeline.shared_data = &shared;
   vk_vertex_input_state vi{};
   v3dv_cmd_buffer cmd{};
   auto &s = cmd.state;
   auto &dyn = cmd.vk.dynamic_graphics_state;
   s.gfx.pipeline = &pipeline;
   dyn.vi = &vi;

   auto run = [&](Scenario x) {
      // Bind location 2 at binding 1, emitted at sparse driver location 6.
      for (auto &loc : vs.driver_location_map) loc = -1;
      if (x.mapped) vs.driver_location_map[VERT_ATTRIB_GENERIC0 + 2] = 6;
      vi = {};
      vi.bindings_valid = BITFIELD_BIT(1);
      vi.bindings[1] = {U(x.instance), x.divisor};
      vi.attributes_valid = x.present ? BITFIELD_BIT(2) : 0;
      vi.attributes[2] = {1, x.offset, x.format};
      dyn.vi_binding_strides[1] = x.stride;
      s.vertex_bindings[1] = {x.bound ? &buffer : nullptr, x.range, 32};
      if (x.mixed) {
         // A second mapped zero-divisor attribute really does need CSD.
         vs.driver_location_map[VERT_ATTRIB_GENERIC0 + 5] = 7;
         vi.bindings_valid |= BITFIELD_BIT(3);
         vi.bindings[3] = {1, 0};
         vi.attributes_valid |= BITFIELD_BIT(5);
         vi.attributes[5] = {3, 12, VK_FORMAT_R32_UINT};
         dyn.vi_binding_strides[3] = 16;
         s.vertex_bindings[3] = {&buffer, 16, 32};
      }
      pipeline.dynamic_vi = x.dynamic;
      // Static inputs use the same location layout. Poison the static path
      // for dynamic draws so it cannot silently pass by reading stale va.
      v3dv_dynamic_vertex_input packed{};
      if (!x.dynamic) pack_dynamic_vertex_input(&pipeline, &vi, &packed);
      std::memcpy(pipeline.va, packed.va, sizeof packed.va);
      std::memcpy(pipeline.vb, packed.vb, sizeof packed.vb);

      for (unsigned scope = 0; scope < 7; ++scope) {
         for (unsigned mode = 0; mode < 3; ++mode) {
            const bool counted = mode != 0;
            const bool bad_word = mode == 2;
            const U draws = scope == 5 ? 65537 : scope == 6 ? 65536 : 2;
            cmd.vk.level = scope == 1;
            cmd.usage_flags = scope == 2 ? 4 : 0;
            s.suspending = scope == 3;
            s.resuming = scope == 4;
            s.zero_unresolved = false;
            s.dirty = 0x100;
            cmd_buffer_set_zero_draw(&cmd, 0, true);
            const bool ok = prepare_zero_draws(&cmd, draws,
               counted ? &buffer : nullptr, bad_word ? 2 : 4);
            const bool private_ok = scope == 0 || scope == 6;
            const bool patch = fixed ? x.fetch : x.candidate;
            const bool guard = patch || (counted && x.candidate);
            CHECK(s.zero_patch == patch);
            CHECK(ok == (!guard || (private_ok && !bad_word)));
            CHECK(s.zero_unresolved == !ok);
            CHECK(s.dirty == 0x100);
            CHECK(s.zero_count_bo == (counted && x.candidate && private_ok ? &bo : nullptr));
            CHECK(s.zero_count_va == (counted && x.candidate && private_ok && !bad_word ?
                                      0x2014u : 0u));
            if (s.zero_patch && !x.fetch) ++surplus;
            if (!ok && !x.fetch && !counted) ++spurious_refusal;
            if (!ok && x.fetch) ++genuine_refusal;
            ++trials;
         }
      }
      // The next API command must clear the previous packet's count state.
      cmd_buffer_set_zero_draw(&cmd, 9, false);
      CHECK(!s.zero_patch && !s.zero_count_bo && !s.zero_count_va);
      CHECK(prepare_zero_draws(&cmd, 1, nullptr, 0));
      CHECK(!s.zero_patch);
   };

   for (int d = 0; d < 2; ++d) {
      const bool dyn_input = d != 0;
      const Scenario base{dyn_input, true, true, true, true, 0, 16, 4,
                          VK_FORMAT_R32_UINT, 16, false, true, true};
      run(base);
      auto x = base;
      x.mapped = false; x.candidate = dyn_input; x.fetch = false; run(x);
      x = base; x.present = false; x.candidate = dyn_input; x.fetch = false; run(x);
      x = base; x.bound = false; x.fetch = false; run(x);
      x = base; x.range = 15; x.fetch = false; run(x);
      x.mixed = true; x.fetch = true; run(x);
      x = base; x.stride = 0; x.candidate = x.fetch = false; run(x);
      x = base; x.divisor = 1; x.candidate = x.fetch = false; run(x);
      x = base; x.instance = false; x.candidate = x.fetch = false; run(x);
      x = base; x.offset = 12; x.format = VK_FORMAT_R32G32_SFLOAT;
      x.range = 31; x.fetch = false; run(x);
      x.range = 32; x.fetch = true; run(x);
      x = base; x.offset = 20; x.range = 16; x.fetch = false; run(x);
      x.range = 32; x.fetch = true; run(x);
      run(base);
   }
   CHECK(trials == 588);
   CHECK(surplus == (fixed ? 0u : 210u));
   CHECK(spurious_refusal == (fixed ? 0u : 50u));
   CHECK(genuine_refusal == 170);
   std::printf("PREFLIGHT_PASS %s cases=%u surplus=%u spurious=%u guarded=%u\n",
               argv[1], trials, surplus, spurious_refusal, genuine_refusal);
}
