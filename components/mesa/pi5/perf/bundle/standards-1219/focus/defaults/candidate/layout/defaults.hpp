// SPDX-License-Identifier: MIT
#pragma once
#include <initializer_list>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

static bool no_overrides() {
   for (auto v = environ; *v; ++v)
      for (const char *prefix : {"LD_", "RUSTICL_", "OCL_", "OPENCL_", "__EGL_",
                                  "VK_", "V3DV_", "GALLIUM_", "LIBGL_", "MESA_LOADER_"})
         if (!std::strncmp(*v, prefix, std::strlen(prefix))) return false;
   return true;
}
