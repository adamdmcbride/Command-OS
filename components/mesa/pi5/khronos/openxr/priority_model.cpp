// SPDX-License-Identifier: MIT
// Test fixture for Mesa's V3D no-device DRM shim. Run only without /dev/dri.
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <xf86drm.h>
#include "v3d_drm.h"

extern "C" int ioctl(int fd, unsigned long request, ...) noexcept {
    va_list args;
    va_start(args, request);
    auto *data = va_arg(args, void *);
    va_end(args);
    static auto next = reinterpret_cast<int (*)(int, unsigned long, ...)>(dlsym(RTLD_NEXT, "ioctl"));
    if (!next) std::abort();
    if (request == DRM_IOCTL_V3D_GET_PARAM) {
        auto *param = static_cast<drm_v3d_get_param *>(data);
        if (param->param == 0x1000) {
            const auto *mask = std::getenv("TEST_PRIORITY_MASK");
            if (!mask || std::strlen(mask) != 1 || *mask < '0' || *mask > '7' || !access("/dev/dri", F_OK))
                std::abort();
            param->value = *mask - '0';
            std::fprintf(stderr, "TEST_PRIORITY_MASK=%s\n", mask);
            return 0;
        }
    }
    if (request == DRM_IOCTL_V3D_SUBMIT_CSD || request == DRM_IOCTL_V3D_SUBMIT_CL ||
        request == DRM_IOCTL_V3D_SUBMIT_TFU) std::abort();
    return next(fd, request, data);
}
