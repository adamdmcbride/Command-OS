// SPDX-License-Identifier: MIT
// Compile with wl_color.cpp's flags. Simulate the wire, including negotiation,
// but run Mesa's actual EGL conversion, binding, swap and listener code.
#include <cstdio>
#include "eglcolorspace.cpp"
#include <wayland-client.h>
#include "color-management-v1-client-protocol.h"
#include "util/log.h"

namespace wire {
constexpr int absent = -1;
struct Hints {
   int low = absent, high = absent, cll = absent, fall = absent;
   bool operator==(const Hints &other) const {
      return low == other.low && high == other.high &&
             cll == other.cll && fall == other.fall;
   }
};
static Hints sent;
static unsigned token, bound, requests, releases, commits, surfaces;
static wl_interface iface{"wp_color_manager_v1", 2, 0, nullptr, 0, nullptr};
static const wp_image_description_v1_listener *listener;
static void *data;
static wp_image_description_creator_params_v1 *params() {
   sent = {};
   ++requests;
   return reinterpret_cast<wp_image_description_creator_params_v1 *>(&token);
}
static int dispatch() {
   listener->ready(data, nullptr, 42);
   return 0;
}
}

#undef mesa_log_once
#define mesa_log_once(...) ((void)0)
#define wp_color_manager_v1_interface wire::iface
#define wl_registry_bind(r, name, iface, v) (wire::bound = (v), static_cast<void *>(&wire::token))
#define wp_color_manager_v1_add_listener(...) ((void)0)
#define wp_color_manager_v1_destroy(...) ((void)0)
#define wl_proxy_create_wrapper(...) static_cast<void *>(&wire::token)
#define wl_proxy_set_queue(...) ((void)0)
#define wl_proxy_wrapper_destroy(...) ((void)0)
#define wl_display_dispatch_queue(...) wire::dispatch()
#define wp_color_manager_v1_get_surface(...) reinterpret_cast<wp_color_management_surface_v1 *>(&wire::token)
#define wp_color_manager_v1_create_windows_scrgb(...) nullptr
#define wp_color_manager_v1_create_parametric_creator(...) wire::params()
#define wp_image_description_creator_params_v1_set_primaries_named(...) ((void)0)
#define wp_image_description_creator_params_v1_set_tf_named(...) ((void)0)
#define wp_image_description_creator_params_v1_set_max_cll(p, v) (wire::sent.cll = int(v))
#define wp_image_description_creator_params_v1_set_max_fall(p, v) (wire::sent.fall = int(v))
#define wp_image_description_creator_params_v1_set_mastering_display_primaries(...) ((void)0)
#define wp_image_description_creator_params_v1_set_mastering_luminance(p, a, b) \
   (wire::sent.low = int(a), wire::sent.high = int(b))
#define wp_image_description_creator_params_v1_create(...) reinterpret_cast<wp_image_description_v1 *>(&wire::token)
#define wp_image_description_v1_add_listener(desc, cb, ptr) (wire::listener = (cb), wire::data = (ptr))
#define wp_image_description_v1_destroy(...) (++wire::releases)
#define wp_color_management_surface_v1_set_image_description(...) (++wire::commits)
#define wp_color_management_surface_v1_destroy(...) (++wire::surfaces)
#include "wl_color.cpp"

int main() {
   constexpr EGLint pq = EGL_GL_COLORSPACE_BT2020_PQ_EXT;
   constexpr EGLint hlg = EGL_GL_COLORSPACE_BT2020_HLG_EXT;
   constexpr EGLint rgb = EGL_GL_COLORSPACE_SCRGB_EXT;
   constexpr EGLint unit = EGL_METADATA_SCALING_EXT;
   constexpr EGLint na = EGL_DONT_CARE;
   constexpr _egl_xy unset{na, na};
   static_assert(unit == 50000);
   unsigned checks = 0, errors = 0;
   auto check = [&](const char *name, int client, unsigned server, EGLint cs,
                    EGLint low, EGLint high, EGLint cll, EGLint fall, wire::Hints expected) {
      ++checks;
      wire::iface.version = client;
      auto *c = dri2_wl_color_bind(nullptr, 1, wire::iface.name, server);
      if (!c) return false;
      c->parametric = c->mastering = c->extended = true;
      _egl_surface s{};
      s.GLColorspace = cs;
      s.HdrMetadata = {unset, unset, unset, unset, na, na, na, na};
      s.HdrMetadata.min_luminance = low;
      s.HdrMetadata.max_luminance = high;
      s.HdrMetadata.max_cll = cll;
      s.HdrMetadata.max_fall = fall;
      dri2_wl_color_surface *state = nullptr;
      bool ok = dri2_wl_color_update(c, &state, &s, nullptr, nullptr, nullptr);
      // A repeated identical swap must not create a second description.
      ok &= dri2_wl_color_update(c, &state, &s, nullptr, nullptr, nullptr);
      dri2_wl_color_surface_destroy(state);
      dri2_wl_color_destroy(c);
      const auto &w = wire::sent;
      ok &= wire::bound == std::min(unsigned(client), server) && w == expected &&
            wire::requests == checks && wire::releases == checks &&
            wire::commits == checks && wire::surfaces == checks;
      std::printf("%s v=%u low=%d high=%d cll=%d fall=%d ok=%d\n",
                  name, wire::bound, w.low, w.high, w.cll, w.fall, ok);
      errors += !ok;
      return true;
   };
   check("round_down", 2, 1, pq, 0, 24999, na, na, {});
   check("round_up", 2, 1, pq, 0, 25000, na, na, {0,1});
   check("round_equal", 2, 1, pq, unit-1, unit, na, na, {});
   check("strict_cll", 2, 1, pq, unit, 2*unit, unit, na, {});
   check("strict_fall", 2, 1, pq, unit, 2*unit, na, unit, {});
   check("exact_max", 2, 1, pq, unit, 2*unit, 2*unit, 2*unit, {10000,2,2,2});
   check("above_max", 2, 1, pq, unit, 2*unit, 3*unit, na, {});
   check("below_min", 2, 1, pq, 2*unit, 3*unit, unit, na, {});
   check("cll_round_zero", 2, 1, pq, na, na, 1, na, {});
   check("pq_default", 2, 1, pq, na, na, 10000*unit, na, {-1,-1,10000});
   check("pq_over", 2, 1, pq, na, na, 10001*unit, na, {});
   check("hlg_default", 2, 1, hlg, na, na, na, 1000*unit, {-1,-1,-1,1000});
   check("hlg_over", 2, 1, hlg, na, na, na, 1001*unit, {});
   check("rgb_default", 2, 1, rgb, na, na, 80*unit, na, {-1,-1,80});
   check("rgb_over", 2, 1, rgb, na, na, 81*unit, na, {});
   check("old_client", 1, 3, pq, unit, 2*unit, 3*unit, na, {});
   check("new_client", 2, 3, pq, unit, 2*unit, 3*unit, na, {10000,2,3});
   check("new_below_min", 3, 2, pq, 2*unit, 3*unit, unit, unit, {20000,3,1,1});
   check("new_bad_order", 3, 2, pq, 0, 3*unit, unit, 2*unit, {});
   check("new_zero_range", 3, 2, pq, 0, 1, na, na, {});
   check("new_equal_range", 3, 2, pq, unit, unit, na, na, {});
   std::printf("checks=%u errors=%u requests=%u releases=%u commits=%u surfaces=%u\n",
               checks, errors, wire::requests, wire::releases, wire::commits, wire::surfaces);
   return errors || checks != 21 || wire::requests != checks ? 1 : 0;
}
