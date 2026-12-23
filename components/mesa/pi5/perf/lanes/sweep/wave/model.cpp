// SPDX-License-Identifier: MIT
// No-device use with the V3D noop DRM shim only.
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
#include <sys/ioctl.h>
#include <xf86drm.h>
#include "v3d_drm.h"
extern "C" int ioctl(int fd, unsigned long request, ...) noexcept {
    va_list args;
    va_start(args, request);
    void *data = va_arg(args, void *);
    va_end(args);
    static auto next = reinterpret_cast<int (*)(int, unsigned long, ...)>(dlsym(RTLD_NEXT, "ioctl"));
    if (!next) std::abort();
    if (request == DRM_IOCTL_V3D_SUBMIT_CSD) {
        const auto *s = static_cast<const drm_v3d_submit_csd *>(data);
        const auto v = s->cfg[3], n = (v >> 8) & 15;
        std::fprintf(stderr, "SUBMIT groups=%u,%u,%u cfg3=%08x wg=%u per_sg=%u batches=%u cfg4=%u flags=%x\n",
                     s->cfg[0] >> 16, s->cfg[1] >> 16, s->cfg[2] >> 16,
                     v, v & 255, n ? n : 16, ((v >> 12) & 255) + 1, s->cfg[4], s->cfg[5] & 7);
    }
    int rc = next(fd, request, data);
    if (!rc && request == DRM_IOCTL_V3D_GET_PARAM) {
        auto *gp = static_cast<drm_v3d_get_param *>(data);
        if (gp->param == DRM_V3D_PARAM_V3D_CORE0_IDENT1) {
            std::fprintf(stderr, "MODEL_IDENT1 %llx\n", (unsigned long long)gp->value);
            if ((gp->value & 0xff0) != 0x440)
                std::abort();
            gp->value -= 0x10; // Four slices to three, four QPUs each.
        }
    }
    return rc;
}
