/*
 * Copyright 2020 Red Hat.
 * SPDX-License-Identifier: MIT
 *
 * Which Gallium drivers to use. Ported from rusticl mesa/pipe/device.rs.
 */
#include "core.h"

#include <cstdlib>
#include <map>

#include <cerrno>
#include <fcntl.h>
#include <sys/ioctl.h>

#include "drm-uapi/drm.h"
#include "pipe-loader/pipe_loader.h"

#include "semaphore.h"

/* --- DRM sync objects, without libdrm --------------------------------------------------------- */

static bool
drm_call(int fd, unsigned long request, void *arg)
{
   int r;
   do
      r = ioctl(fd, request, arg);
   while (r < 0 && (errno == EINTR || errno == EAGAIN));
   return !r;
}

uint32_t
syncobj_create(int fd)
{
   drm_syncobj_create a = {};
   return drm_call(fd, DRM_IOCTL_SYNCOBJ_CREATE, &a) ? a.handle : 0;
}

int
syncobj_export(int fd, uint32_t syncobj)
{
   drm_syncobj_handle a = {};
   a.handle = syncobj;
   a.fd = -1;
   if (!drm_call(fd, DRM_IOCTL_SYNCOBJ_HANDLE_TO_FD, &a))
      return -1;
   fcntl(a.fd, F_SETFD, FD_CLOEXEC);
   return a.fd;
}

uint32_t
syncobj_import(int fd, int file)
{
   drm_syncobj_handle a = {};
   a.fd = file;
   return drm_call(fd, DRM_IOCTL_SYNCOBJ_FD_TO_HANDLE, &a) ? a.handle : 0;
}

bool
syncobj_wait(int fd, uint32_t syncobj)
{
   drm_syncobj_wait a = {};
   a.handles = reinterpret_cast<uintptr_t>(&syncobj);
   a.count_handles = 1;
   /* Without a flag and without time: EINVAL says that there is no signal yet, ETIME that its work runs. */
   if (drm_call(fd, DRM_IOCTL_SYNCOBJ_WAIT, &a) || errno == ETIME)
      return true;
   if (errno != EINVAL)
      return false;
   /* A wait for the signal alone needs timelines, and not every kernel has them for V3D. */
   a.timeout_nsec = INT64_MAX;
   a.flags = DRM_SYNCOBJ_WAIT_FLAGS_WAIT_FOR_SUBMIT;
   return drm_call(fd, DRM_IOCTL_SYNCOBJ_WAIT, &a);
}

void
syncobj_reset(int fd, uint32_t syncobj)
{
   drm_syncobj_array a = {};
   a.handles = reinterpret_cast<uintptr_t>(&syncobj);
   a.count_handles = 1;
   drm_call(fd, DRM_IOCTL_SYNCOBJ_RESET, &a);
}

void
syncobj_destroy(int fd, uint32_t syncobj)
{
   drm_syncobj_destroy a = {};
   a.handle = syncobj;
   drm_call(fd, DRM_IOCTL_SYNCOBJ_DESTROY, &a);
}

/* --- drivers ---------------------------------------------------------------------------------- */

/* GALLIUM_CL_DEVICES=driver[:number][,number...],... replaces the default choice. */
static std::map<std::string, uint32_t>
wanted_devices(const char *list)
{
   std::map<std::string, uint32_t> r;
   uint32_t *last = nullptr;
   std::string word;
   for (const char *p = list;; p++) {
      if (*p && *p != ',') {
         word += *p;
         continue;
      }
      char *end = nullptr;
      const unsigned long n = strtoul(word.c_str(), &end, 10);
      if (!word.empty() && !*end) {
         if (last && n < 32)
            *last |= 1u << n;
      } else if (!word.empty()) {
         const size_t colon = word.find(':');
         uint32_t mask = ~0u;
         if (colon != std::string::npos) {
            const unsigned long k = strtoul(word.c_str() + colon + 1, nullptr, 10);
            mask = k < 32 ? 1u << k : 0;
            word.resize(colon);
         }
         if (word == "llvmpipe" || word == "lp")
            word = "swrast";
         last = &(r[word] = mask);
      }
      word.clear();
      if (!*p)
         return r;
   }
}

std::vector<ScreenDesc>
load_screens()
{
   std::vector<pipe_loader_device *> devs(pipe_loader_probe(nullptr, 0, true));
   if (!devs.empty())
      devs.resize(pipe_loader_probe(devs.data(), devs.size(), true));

   std::vector<ScreenDesc> r;
   const char *env = getenv("GALLIUM_CL_DEVICES");
   auto want = wanted_devices(env ? env : "v3d");
   auto open = [&](bool software) {
      for (pipe_loader_device *&d : devs) {
         if (!d || (d->type == PIPE_LOADER_DEVICE_SOFTWARE) != software)
            continue;
         auto w = want.find(d->driver_name);
         if (w == want.end())
            continue;
         const bool take = w->second & 1;
         w->second >>= 1;
         pipe_screen *s = take ? pipe_loader_create_screen(d, false) : nullptr;
         if (!s)
            continue;
         r.push_back({s, d->driver_name, software, d->type == PIPE_LOADER_DEVICE_PCI});
         d = nullptr; /* lives as long as the screen, which is never destroyed */
      }
   };
   open(false);
   /* Without a GPU the processor serves, unless the user has made a choice. */
   if (r.empty() && !env)
      want["swrast"] = 1;
   open(true);
   for (pipe_loader_device *&d : devs)
      if (d)
         pipe_loader_release(&d, 1);
   return r;
}
