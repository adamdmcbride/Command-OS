// SPDX-License-Identifier: MIT
// No queues or kernels. Compare initial buffer creation in the ARM64 DRM shim.
#define CL_TARGET_OPENCL_VERSION 300
#include <CL/cl.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <unistd.h>
#include <initializer_list>

int main(int argc, char **argv) {
    if (argc != 2 || access("/dev/dri", F_OK) != -1 || errno != ENOENT) return 2;
    cl_platform_id p{};
    cl_device_id d{};
    cl_uint n{};
    char name[256]{};
    if (clGetPlatformIDs(1, &p, &n) || n != 1 || !dlopen(argv[1], RTLD_NOW | RTLD_NOLOAD) ||
        clGetDeviceIDs(p, CL_DEVICE_TYPE_ALL, 1, &d, &n) || n != 1 ||
        clGetDeviceInfo(d, CL_DEVICE_NAME, sizeof name, name, nullptr) ||
        std::strcmp(name, "V3D 7.1.10.2")) return 2;
    alignas(4096) unsigned char bytes[8192]{};
    unsigned failures = 0;
    for (unsigned mode : {0u, 1u, 2u, 3u, 4u}) {
        cl_int err{};
        auto c = clCreateContext(nullptr, 1, &d, nullptr, nullptr, &err);
        if (!c || err) return 2;
        cl_mem_flags f = CL_MEM_READ_WRITE;
        if (mode == 1) f |= CL_MEM_ALLOC_HOST_PTR;
        if (mode == 2) f |= CL_MEM_COPY_HOST_PTR;
        if (mode > 2) f |= CL_MEM_USE_HOST_PTR;
        auto b = clCreateBuffer(c, f, 3584, mode > 1 ? bytes + (mode == 4) : nullptr, &err);
        std::printf("buffer=%u status=%d object=%d\n", mode, err, !!b);
        if (bool(b) != (err == CL_SUCCESS)) return 2;
        if (!b) ++failures;
        if ((b && clReleaseMemObject(b)) || clReleaseContext(c)) return 2;
    }
    return failures ? 1 : 0;
}
