// SPDX-License-Identifier: MIT
#include <cstdio>
#include <cstddef>
#include <sys/ioctl.h>
#ifdef KERNEL_SIDE
#include "r28_userptr.h"
#else
#include "v3dv_userptr.h"
#endif
int main() {
   using Arg=drm_v3d_userptr;
   static_assert(sizeof(Arg)==32 && alignof(Arg)==8);
   static_assert(offsetof(Arg,user_ptr)==0 && offsetof(Arg,user_size)==8);
   static_assert(offsetof(Arg,flags)==16 && offsetof(Arg,handle)==20);
   static_assert(offsetof(Arg,offset)==24 && offsetof(Arg,pad)==28);
   static_assert(DRM_V3D_PARAM_SUPPORTS_USERPTR==256 && DRM_V3D_USERPTR==32);
   static_assert(DRM_V3D_USERPTR_READ_ONLY==1);
   static_assert(_IOC_SIZE(DRM_IOCTL_V3D_USERPTR)==32);
   std::printf("ABI_OK param=%x ioctl=%lx bytes=%zu\n",unsigned(DRM_V3D_PARAM_SUPPORTS_USERPTR),
               static_cast<unsigned long>(DRM_IOCTL_V3D_USERPTR),sizeof(Arg));
}
