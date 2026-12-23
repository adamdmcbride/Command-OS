// C++17. Extracted Mesa prepack and draw statements. Only the target fields
// in the 24-bit payload of CFG_BITS are modelled, without the opcode.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

enum : unsigned {
   VK_SAMPLE_COUNT_1_BIT = 1, VK_POLYGON_MODE_FILL = 0, VK_POLYGON_MODE_POINT = 2,
   VK_PROVOKING_VERTEX_MODE_FIRST_VERTEX_EXT = 0,
   VK_LINE_RASTERIZATION_MODE_BRESENHAM_EXT = 2,
   V3D_LINE_RASTERIZATION_DIAMOND_EXIT = 0,
   V3D_LINE_RASTERIZATION_PERP_END_CAPS = 1,
   V3D_Z_CLIP_MODE_NONE = 0, V3D_Z_CLIP_MODE_MIN_ONE_TO_ONE = 1,
   V3D_Z_CLIP_MODE_ZERO_TO_ONE = 2
};
struct vk_rasterization_state {
   struct {unsigned mode;} line;
   unsigned polygon_mode, provoking_vertex;
   bool depth_clamp_enable, depth_clip_enable;
};
struct vk_multisample_state { unsigned rasterization_samples; };
struct Dyn {
   vk_rasterization_state rs;
   struct {bool depth_clip_negative_one_to_one;} vp;
};
static bool vk_rasterization_state_depth_clip_enable(const vk_rasterization_state *rs) {
   return rs->depth_clip_enable;
}
struct Bits {
   unsigned line_rasterization{}, rasterizer_oversample_mode{}, z_clipping_mode{};
   bool direct3d_wireframe_triangles_mode{}, direct3d_point_fill_mode{};
   bool direct3d_provoking_vertex{}, blend_enable{}, z_clamp_mode{};
   uint32_t pack() const {
      return (line_rasterization<<4) | (rasterizer_oversample_mode<<6) |
         (uint32_t(z_clamp_mode)<<10) | (uint32_t(direct3d_wireframe_triangles_mode)<<11) |
         (uint32_t(blend_enable)<<19) | (uint32_t(direct3d_point_fill_mode)<<20) |
         (uint32_t(direct3d_provoking_vertex)<<21) | (z_clipping_mode<<22);
   }
};
struct v3dv_pipeline {
   bool msaa, negative_one_to_one;
   struct {unsigned enables; bool use_software;} blend;
   Bits cfg_bits;
};

#define cl_packet_length(packet) sizeof(Bits)
#define v3dvx_pack(dst,packet,name) if (auto &name=(dst); true)
namespace before42 {
#define V3D_VERSION 42
static void
#include "extract/base-pack.inc"
static uint32_t draw(const v3dv_pipeline *pipeline, const Dyn *dyn) {
   Bits config{};
#include "extract/runtime.inc"
   return config.pack();
}
#undef V3D_VERSION
}
namespace before71 {
#define V3D_VERSION 71
static void
#include "extract/base-pack.inc"
static uint32_t draw(const v3dv_pipeline *pipeline, const Dyn *dyn) {
   Bits config{};
#include "extract/runtime.inc"
   return config.pack();
}
#undef V3D_VERSION
}
static void
#include "extract/fix-pack.inc"
#undef cl_packet_length
#undef v3dvx_pack

static void require(bool ok) {
   if (!ok) {std::fputs("CFG_BITS mismatch\n",stderr); std::exit(1);}
}
static Dyn decode(unsigned k) {
   return {{{k & 1 ? 2u : 0u}, k/32, (k>>1)&1, bool(k&4),bool(k&8)}, {bool(k&16)}};
}
static uint32_t wanted(unsigned k, bool v71, bool msaa, unsigned blend) {
   uint32_t w = blend==1 ? 1u<<19 : 0;
   if (!(k&1)) w |= 16u | (msaa ? 64u : 0u);
   if (!(k&2)) w |= 1u<<21;
   if (k>=32) w |= 1u<<11;
   if (k>=64) w |= 1u<<20;
   if (v71 && (k&4)) w |= 1u<<10;
   if (v71 && (k&8)) w |= 1u << ((k&16) ? 22 : 23);
   return w;
}
int main() {
   unsigned tested=0, same=0, stale=0, reserved=0;
   for (unsigned gen=0;gen<2;++gen)
   for (unsigned msaa=0;msaa<2;++msaa)
   for (unsigned blend=0;blend<4;++blend)
   for (unsigned a=0;a<96;++a) {
      const Dyn initial=decode(a);
      vk_multisample_state ms{msaa ? 4u : 1u};
      v3dv_pipeline old{false,initial.vp.depth_clip_negative_one_to_one,
                        {blend&1u,bool(blend&2u)},{}};
      auto fixed=old;
      (gen ? before71::pack_cfg_bits : before42::pack_cfg_bits)(&old,&initial.rs,&ms);
      pack_cfg_bits(&fixed,&ms);
      require(old.msaa == fixed.msaa && old.msaa == bool(msaa));
      require(fixed.cfg_bits.pack() == (blend==1 ? 1u<<19 : 0u));
      for (unsigned b=0;b<96;++b) {
         const Dyn current=decode(b);
         auto draw=gen ? before71::draw : before42::draw;
         const auto prior=old.cfg_bits.pack() | draw(&old,&current);
         const auto now=fixed.cfg_bits.pack() | draw(&fixed,&current);
         const auto expected=wanted(b,gen,msaa,blend);
         require(now==expected);
         if (a==b) {require(prior==now);++same;}
         stale+=prior!=now;
         reserved+=(prior>>22)==3;
         // Single-field default FIRST to dynamic LAST, leaving all else alone.
         if (a==0 && b==2) require((prior^now)==(1u<<21));
         // Default rectangular to Bresenham must clear the MSAA selector too.
         if (a==0 && b==1) require((prior^now)==(msaa ? 80u : 16u));
         // Clip range [0,1] to [-1,1] must replace both bits.
         if (gen && a==8 && b==24) require((prior>>22)==3 && (now>>22)==1);
         ++tested;
      }
   }
   require(tested==147456 && same==1536 && stale>0 && reserved>0);
   std::printf("CFG_PASS pairs=%u static=%u old_or_mismatches=%u old_z3=%u\n",
               tested,same,stale,reserved);
}
