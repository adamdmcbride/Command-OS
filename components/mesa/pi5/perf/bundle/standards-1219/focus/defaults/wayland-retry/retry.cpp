// SPDX-License-Identifier: MIT
// Compile in the Mesa build directory using wl_color.cpp's include paths.
// Retain Mesa's target conversion, state machine and protocol callbacks.
// Only replace the Wayland transport with deterministic replies.
#include <cstdio>
#include <cstdlib>
#include "eglcolorspace.cpp"
#include <wayland-client.h>
#include "color-management-v1-client-protocol.h"
#include "util/log.h"

namespace wire {
static unsigned token;
static unsigned created, destroyed, installed, failures, light;
static unsigned refuse;
static const wp_image_description_v1_listener *listener;
static void *userdata;

static wp_image_description_creator_params_v1 *params() {
   light = 0;
   return reinterpret_cast<wp_image_description_creator_params_v1 *>(&token);
}
static int dispatch() {
   ++created;
   if (refuse) {
      --refuse;
      ++failures;
      listener->failed(userdata, nullptr, 0, "fixture refusal");
   } else {
      listener->ready(userdata, nullptr, 1);
   }
   return 0;
}
} // namespace wire

#undef mesa_log_once
#define mesa_log_once(...) ((void)0)
#define wl_proxy_create_wrapper(...) static_cast<void *>(&wire::token)
#define wl_proxy_set_queue(...) ((void)0)
#define wl_proxy_wrapper_destroy(...) ((void)0)
#define wl_display_dispatch_queue(...) wire::dispatch()
#define wp_color_manager_v1_get_surface(...) reinterpret_cast<wp_color_management_surface_v1 *>(&wire::token)
#define wp_color_manager_v1_create_windows_scrgb(...) nullptr
#define wp_color_manager_v1_create_parametric_creator(...) wire::params()
#define wp_image_description_creator_params_v1_set_primaries_named(...) ((void)0)
#define wp_image_description_creator_params_v1_set_tf_named(...) ((void)0)
#define wp_image_description_creator_params_v1_set_max_cll(p, n) (wire::light = (n))
#define wp_image_description_creator_params_v1_set_max_fall(...) ((void)0)
#define wp_image_description_creator_params_v1_set_mastering_display_primaries(...) ((void)0)
#define wp_image_description_creator_params_v1_set_mastering_luminance(...) ((void)0)
#define wp_image_description_creator_params_v1_create(...) reinterpret_cast<wp_image_description_v1 *>(&wire::token)
#define wp_image_description_v1_add_listener(desc, cb, ptr) (wire::listener = (cb), wire::userdata = (ptr))
#define wp_image_description_v1_destroy(...) (++wire::destroyed)
#define wp_color_management_surface_v1_set_image_description(...) (++wire::installed)
#define wp_color_management_surface_v1_destroy(...) ((void)0)
#include "wl_color.cpp"

int main() {
   dri2_wl_color color{};
   dri2_wl_color_surface *state = nullptr;
   _egl_surface surface{};
   color.parametric = true;
   constexpr _egl_xy unspecified{EGL_DONT_CARE, EGL_DONT_CARE};
   surface.HdrMetadata = {unspecified, unspecified, unspecified, unspecified,
                          EGL_DONT_CARE, EGL_DONT_CARE, EGL_DONT_CARE, EGL_DONT_CARE};
   surface.GLColorspace = EGL_GL_COLORSPACE_BT2020_PQ_EXT;
   unsigned errors = 0;
   auto send = [&](unsigned value, unsigned refuse, bool success, unsigned requests,
                   unsigned commits, unsigned cll) {
      wire::refuse = refuse;
      surface.HdrMetadata.max_cll = value ? EGLint(value * EGL_METADATA_SCALING_EXT) : EGL_DONT_CARE;
      bool result = dri2_wl_color_update(&color, &state, &surface, nullptr, nullptr, nullptr);
      bool ok = result == success && wire::created == requests &&
                wire::destroyed == requests && wire::installed == commits &&
                wire::light == cll && wire::refuse == 0;
      std::printf("target=%u requests=%u released=%u commits=%u light=%u ok=%d\n",
                  value, wire::created, wire::destroyed, wire::installed, wire::light, ok);
      errors += !ok;
   };
   send(800, 1, true, 2, 1, 0);
   send(800, 0, true, 2, 1, 0);
   send(900, 0, true, 3, 2, 900);
   send(900, 0, true, 3, 2, 900);
   send(950, 2, false, 5, 2, 0);
   send(950, 0, true, 6, 3, 950);
   send(0, 0, true, 7, 4, 0);
   send(800, 0, true, 8, 5, 800);
   dri2_wl_color_surface_destroy(state);
   std::printf("checks=8 errors=%u refusals=%u\n", errors, wire::failures);
   return errors ? 1 : 0;
}
