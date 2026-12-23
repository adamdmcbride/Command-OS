// C++17, no Vulkan SDK or GPU. Exercise extracted production branches with
// mock packet sinks. Mesa/CL enum encodings are deliberately not simulated.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

enum mesa_prim { MESA_PRIM_POINTS, MESA_PRIM_LINES, MESA_PRIM_LINE_STRIP,
                 MESA_PRIM_TRIANGLES, MESA_PRIM_TRIANGLE_STRIP, MESA_PRIM_PATCHES };
enum Domain { TESS_PRIMITIVE_TRIANGLES, TESS_PRIMITIVE_QUADS, TESS_PRIMITIVE_ISOLINES };
enum Stage { BROADCOM_SHADER_GEOMETRY, BROADCOM_SHADER_TESS_EVAL };
struct v3d_gs_prog_data { uint8_t out_prim_type; };
struct v3d_tes_prog_data { bool tess_point_mode; Domain tess_mode; };
struct Variant {
   struct { v3d_gs_prog_data *gs; v3d_tes_prog_data *tes; } prog_data;
};
struct Shared { Variant *variants[2]; };
struct v3dv_pipeline { bool has_gs, has_tess; Shared *shared_data; };

using VkPrimitiveTopology = mesa_prim;
constexpr auto VK_PRIMITIVE_TOPOLOGY_POINT_LIST = MESA_PRIM_POINTS;
constexpr auto VK_PRIMITIVE_TOPOLOGY_PATCH_LIST = MESA_PRIM_PATCHES;
constexpr unsigned VK_CULL_MODE_FRONT_BIT = 1, VK_CULL_MODE_BACK_BIT = 2;
constexpr unsigned VK_FRONT_FACE_COUNTER_CLOCKWISE = 0;
struct vk_dynamic_graphics_state {
   struct { VkPrimitiveTopology primitive_topology; } ia;
   struct { unsigned patch_control_points, domain_origin; } ts;
   struct { unsigned cull_mode, front_face; bool rasterizer_discard_enable; } rs;
   unsigned set;
};
struct Packet {
   bool enable_forward_facing_primitive = false;
   bool enable_reverse_facing_primitive = false;
   bool clockwise_primitives = false;
   unsigned point_packets = 0;
};
struct Device { struct { unsigned ver; } devinfo; };
struct Job { bool emitted_default_point_size; };
struct Command { Job *job; Packet *packet; };

static void cmd_buffer_emit_default_point_size(Command *cmd) {
   cmd->job->emitted_default_point_size = true;
   ++cmd->packet->point_packets;
}
static mesa_prim vk_topology_to_mesa(mesa_prim p) { return p; }
static uint32_t v3d_hw_prim_type_patches(unsigned n) { return 0x100 + n; }
static uint32_t v3d_hw_prim_type(mesa_prim p) { return 0x200 + p; }

// Try every possible PATCH_LIST classification. No single IA-only answer
// can serve both a point-mode TES and a triangle-producing TES.
static mesa_prim patch_answer;
static mesa_prim u_reduced_prim(mesa_prim p) {
   if (p == MESA_PRIM_LINE_STRIP) return MESA_PRIM_LINES;
   if (p == MESA_PRIM_TRIANGLE_STRIP) return MESA_PRIM_TRIANGLES;
   if (p == MESA_PRIM_PATCHES) return patch_answer;
   return p;
}
static inline enum mesa_prim
#include "extract/topology.inc"
static uint32_t
#include "extract/fix-ia.inc"

#define BITSET_TEST(bits, field) (((bits) & (field)) != 0)
#define MESA_VK_DYNAMIC_RS_CULL_MODE 1
#define MESA_VK_DYNAMIC_RS_FRONT_FACE 2
#define v3d_X(device, name) name
static Packet draw(bool changed, const v3dv_pipeline *pipeline,
                   const vk_dynamic_graphics_state *dyn, Device *device, Job *job) {
   Packet config;
   Command command{job, &config};
   auto *cmd_buffer = &command;
   if (changed) {
#include "extract/fix-cfg.inc"
#include "extract/fix-ps.inc"
   } else {
#include "extract/base-cfg.inc"
#include "extract/base-ps.inc"
   }
   return config;
}
#undef v3d_X

static void check(bool valid, const char *what) {
   if (!valid) {
      std::fprintf(stderr, "FAIL %s\n", what);
      std::exit(1);
   }
}
struct Row { mesa_prim in; bool tess; Domain domain; bool points; bool gs; mesa_prim out; mesa_prim expected; };
static constexpr auto P = MESA_PRIM_POINTS, L = MESA_PRIM_LINES, LS = MESA_PRIM_LINE_STRIP;
static constexpr auto T = MESA_PRIM_TRIANGLES, TS = MESA_PRIM_TRIANGLE_STRIP, X = MESA_PRIM_PATCHES;
static constexpr auto Tri = TESS_PRIMITIVE_TRIANGLES, Quad = TESS_PRIMITIVE_QUADS;
static constexpr auto Iso = TESS_PRIMITIVE_ISOLINES;
static constexpr Row rows[] = {
   {P,false,Tri,false,false,P,P}, {LS,false,Tri,false,false,P,L},
   {TS,false,Tri,false,false,P,T}, {T,false,Tri,false,false,P,T},
   {P,false,Tri,false,true,TS,T}, {L,false,Tri,false,true,P,P},
   {T,false,Tri,false,true,LS,L}, {T,false,Tri,false,true,P,P},
   {X,true,Tri,false,false,P,T}, {X,true,Quad,false,false,P,T},
   {X,true,Iso,false,false,P,L}, {X,true,Iso,true,false,P,P},
   {X,true,Tri,true,false,P,P}, {X,true,Quad,true,false,P,P},
   {X,true,Iso,true,true,TS,T}, {X,true,Tri,false,true,LS,L},
   {X,true,Iso,false,true,P,P}, {X,true,Quad,false,true,P,P},
};
int main() {
   unsigned checked = 0, plain = 0;
   const mesa_prim answers[] = {P,L,T,X};
   for (auto hypothetical : answers) {
      patch_answer = hypothetical;
      unsigned tes_cfg = 0, tes_point = 0, gs_cfg = 0, gs_point = 0;
      for (auto r : rows) {
         v3d_gs_prog_data gs{static_cast<uint8_t>(r.out)};
         v3d_tes_prog_data tes{r.points, r.domain};
         Variant g{{&gs,nullptr}}, t{{nullptr,&tes}};
         Shared data{{r.gs ? &g : nullptr, r.tess ? &t : nullptr}};
         v3dv_pipeline pipeline{r.gs, r.tess, &data};
         for (unsigned count=1; count <= (r.tess ? 32u : 1u); ++count)
         for (unsigned origin=0; origin <= unsigned(r.tess); ++origin)
         for (unsigned cull=0; cull<4; ++cull)
         for (unsigned face=0; face<2; ++face)
         for (unsigned discard=0; discard<2; ++discard)
         for (unsigned v=0; v <= unsigned(!r.tess); ++v) {
            Device dev{{v ? 42u : 71u}};
            vk_dynamic_graphics_state dyn{{r.in},{count,origin},{cull,face,discard!=0},3};
            const auto mode = v3dv_pipeline_primitive(&pipeline,&dyn);
            check(mode == (r.tess ? 0x100 + count : 0x200 + r.in), "IA mode");
            Job before{}, after{};
            for (int rep=0; rep<3; ++rep) {
               if (rep == 2) { before = {}; after = {}; }
               Packet a=draw(false,&pipeline,&dyn,&dev,&before);
               Packet b=draw(true,&pipeline,&dyn,&dev,&after);
               bool forward = !discard && (r.expected != T || (cull & 1)==0);
               bool reverse = !discard && (cull & 2)==0;
               bool point = v || (rep!=1 && r.expected==P);
               check(b.enable_forward_facing_primitive==forward, "forward");
               check(b.enable_reverse_facing_primitive==reverse, "reverse");
               check(b.clockwise_primitives==(!discard && !face), "winding");
               check(b.point_packets==unsigned(point), "point packet");
               check(a.enable_reverse_facing_primitive==reverse &&
                     a.clockwise_primitives==b.clockwise_primitives, "unchanged");
               if (v) check(a.point_packets==1 && b.point_packets==1, "4.2 flush");
               bool cfg_diff = a.enable_forward_facing_primitive != forward;
               bool ps_diff = a.point_packets != unsigned(point);
               if (r.gs) { gs_cfg+=cfg_diff; gs_point+=ps_diff; }
               else if (r.tess) { tes_cfg+=cfg_diff; tes_point+=ps_diff; }
               else { check(!cfg_diff && !ps_diff,"VS-only control"); ++plain; }
               ++checked;
            }
         }
      }
      check(tes_cfg && tes_point && gs_cfg && gs_point, "parent counterexamples");
      std::printf("patch_model=%d old_tes_cfg=%u old_tes_ps=%u old_gs_cfg=%u old_gs_ps=%u\n",
                  int(hypothetical),tes_cfg,tes_point,gs_cfg,gs_point);
   }
   std::printf("PASS mock_draws=%u vs_only=%u\n",checked,plain);
}
