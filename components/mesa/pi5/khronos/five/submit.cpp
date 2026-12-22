// SPDX-License-Identifier: MIT
// Linked only to the no-device trace executable. No submission edits.
#include <cerrno>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <xf86drm.h>
#include "v3d_drm.h"

extern "C" int ioctl(int fd, unsigned long request, ...) noexcept {
    using Next = int (*)(int, unsigned long, ...);
    static const auto next=reinterpret_cast<Next>(dlsym(RTLD_NEXT,"ioctl"));
    if (!next) std::abort();
    va_list args;
    va_start(args, request);
    void *data=va_arg(args,void *);
    va_end(args);
    const bool alloc=request==DRM_IOCTL_V3D_CREATE_BO;
    const bool submit=request==DRM_IOCTL_V3D_SUBMIT_CSD;
    if(!alloc && !submit) return next(fd,request,data);
    const char *preload=std::getenv("LD_PRELOAD");
    if(!preload || !std::strstr(preload,"libv3d_noop_drm_shim.so") ||
       access("/dev/dri",F_OK)!=-1 || errno!=ENOENT) std::abort();
    if(submit) {
        const auto *s=static_cast<const drm_v3d_submit_csd *>(data);
        if(!s || !s->bo_handles || !s->bo_handle_count || s->bo_handle_count>32) std::abort();
        auto ids=reinterpret_cast<const uint32_t *>(s->bo_handles);
        std::printf("CSD %u,%u,%u,%u",s->cfg[0]>>16,s->cfg[1]>>16,s->cfg[2]>>16,s->cfg[3]&255u);
        for(unsigned j=0;j<s->bo_handle_count;++j) std::printf(" %u",ids[j]);
        std::putchar('\n');
    }
    int rc=next(fd,request,data);
    int saved=errno;
    if(alloc && !rc) std::printf("BO %u\n",static_cast<drm_v3d_create_bo *>(data)->handle);
    errno=saved;
    return rc;
}
