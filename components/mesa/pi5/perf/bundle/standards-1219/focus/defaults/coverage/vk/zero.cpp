// C++17 host-only test. Link the same planner used by the private driver patch.
#include "v3dv_zero_divisor.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <limits>

static constexpr uint32_t u32 = std::numeric_limits<uint32_t>::max();
static constexpr uint64_t u64 = std::numeric_limits<uint64_t>::max();
static void require(bool ok, int line)
{
   if (!ok) {
      std::fprintf(stderr, "zero-divisor regression at line %d\n", line);
      std::exit(1);
   }
}
#define EXPECT(expression) require((expression), __LINE__)

// Compute the bound independently, using widened end addresses rather than
// subtracting the individual offsets from the remaining extent.
static void compare(uint32_t first, uint32_t stride, uint32_t offset,
                    uint32_t width, uint64_t range, uint64_t binding,
                    uint64_t mem, uint32_t length, uint32_t address)
{
   using W = __uint128_t;
   const W relative = W(first) * stride + offset;
   const W limit = stride ? range / stride * W(stride) : W(range);
   const W start = W(mem) + binding + relative;
   const bool valid = width && relative + width <= limit &&
                      start + width <= length &&
                      W(address) + start + width <= (W(1) << 32);
   auto plan = v3dv_zero_plan({first, false}, stride, offset, width, range,
                              binding, mem, length, address);
   EXPECT(plan.kind == (valid ? V3DV_ZERO_CONSTANT : V3DV_ZERO_NULL));
   EXPECT(plan.bo_offset == (valid ? uint32_t(start) : 0u));
}

// Reproduce vir.c lower_robust_vertex_input, including channel defaults.
// In a split tessellation draw shader_base can differ from the app's base.
static void check_mask(v3dv_zero_fetch plan, uint32_t channels,
                       uint32_t shader_base, uint32_t local)
{
   const uint32_t mode = v3dv_zero_bounds(plan, true, channels);
   const uint32_t count = v3dv_zero_bounds(plan, false, channels);
   const uint32_t divisor = mode & 65535u;
   EXPECT(!(mode >> 31) && !divisor);
   const uint32_t elem = shader_base + (divisor ? local / divisor : 0);
   for (uint32_t c = 0; c < 4; ++c) {
      const bool keep = elem < count || c >= ((mode >> 16) & 7);
      EXPECT(keep == (plan.kind == V3DV_ZERO_CONSTANT || c >= channels));
   }
}

int main()
{
   unsigned routes = 0, bounds = 0, samples = 0, counterexamples = 0;
   for (bool missing : {false, true})
      for (bool instance : {false, true})
         for (uint32_t divisor : {0u, 1u, 2u, 65535u}) {
            EXPECT(v3dv_is_zero_attribute(missing, instance, divisor) ==
                   (!missing && instance && divisor == 0));
            ++routes;
         }

   for (uint32_t first : {0u, 1u, 2u, 7u, 32768u, 65534u, 65535u, 65536u, u32})
      for (uint32_t stride : {0u, 1u, 3u, 4u, 16u, 2048u, u32})
         for (uint32_t offset : {0u, 1u, 4u, 17u, u32})
            for (uint32_t width : {0u, 1u, 2u, 4u, 8u, 12u, 16u})
               for (uint64_t range : std::initializer_list<uint64_t>{
                    0, 1, 3, 15, 16, 17, 31, 32, 33, 79, 80, 81, 4096, u32, u64}) {
                  compare(first, stride, offset, width, range, 12, 64, 4096, 0x4000);
                  compare(first, stride, offset, width, range, 0, 0, u32, 0);
                  compare(first, stride, offset, width, range, 0, 0, 64, u32 - 15);
                  compare(first, stride, offset, width, range, u64 - 5, 16, u32, 0);
                  compare(first, stride, offset, width, range, 16, u64 - 5, u32, 0);
                  bounds += 5;
               }

   // Simulate a static and dynamic stride change, repeated indexed fetches,
   // multiview replay and chunk bases. Distinct marked elements are easy to
   // distinguish by relative address even beyond the 16-bit boundary.
   for (uint32_t stride : {0u, 8u, 16u, 32u})
      for (uint32_t first : {0u, 2u, 7u, 65536u, u32}) {
         const auto plan = v3dv_zero_plan({first, false}, stride, 4, 4,
                                          1u << 22, 32, 128, 1u << 23, 0x4000);
         if (first == u32 && stride)
            EXPECT(plan.kind == V3DV_ZERO_NULL);
         else {
            EXPECT(plan.kind == V3DV_ZERO_CONSTANT);
            EXPECT(plan.bo_offset == 164u + uint64_t(first) * stride);
         }
         for (uint32_t i : {0u, 1u, 32767u, 32768u, 65534u, 65535u, 65536u,
                            131070u, u32}) {
            for (uint32_t c = 1; c <= 4; ++c) {
               check_mask(plan, c, first + (i & ~32767u), i & 32767u);
               check_mask({V3DV_ZERO_NULL, 0}, c, first, i);
               ++samples;
            }
            if (first == 2 && stride == 16 && i >= 65535u) {
               EXPECT(plan.bo_offset != 164u + (uint64_t(first) + i / 65535u) * stride);
               ++counterexamples;
            }
         }
      }
   EXPECT(counterexamples == 4);

   // FirstInstance is a GPU-owned field of both kinds of indirect record.
   // Never assume the contents at record time or the base of a preceding draw.
   const auto gpu = v3dv_zero_draw{777, true};
   EXPECT(v3dv_zero_plan(gpu, 16, 4, 4, 256, 0, 0, 512, 0).kind == V3DV_ZERO_NEEDS_GPU);
   EXPECT(v3dv_zero_plan(gpu, 16, 4, 4, 7, 0, 0, 512, 0).kind == V3DV_ZERO_NULL);
   const auto fixed = v3dv_zero_plan(gpu, 0, 4, 4, 8, 16, 32, 512, 0);
   EXPECT(fixed.kind == V3DV_ZERO_CONSTANT && fixed.bo_offset == 52);
   v3dv_zero_draw draw{};
   EXPECT(!v3dv_zero_set_draw(&draw, false, 3, false));
   EXPECT(draw.first == 3 && !draw.gpu_first);
   EXPECT(!v3dv_zero_set_draw(&draw, true, 3, false));
   EXPECT(v3dv_zero_set_draw(&draw, true, 4, false));
   EXPECT(v3dv_zero_set_draw(&draw, true, 0, true));
   EXPECT(draw.gpu_first);
   EXPECT(v3dv_zero_set_draw(&draw, true, 0, false));
   EXPECT(!v3dv_zero_set_draw(&draw, false, 9, false));

   std::printf("ZERO_PLAN_PASS routes=%u bounds=%u mask_pairs=%u "
               "large_divisor_counterexamples=%u indirect_nonzero_stride=refused\n",
               routes, bounds, samples, counterexamples);
}
