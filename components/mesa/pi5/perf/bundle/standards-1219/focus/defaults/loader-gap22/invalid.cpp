// SPDX-License-Identifier: MIT
// Link using the archived loader, then run only against the ABI candidate.
#define CL_TARGET_OPENCL_VERSION 310
#include <CL/cl_egl.h>
#include <CL/cl_ext.h>
#include <CL/cl_gl.h>
#include <cerrno>
#include <cstdio>
#include <unistd.h>

int main() {
    if (access("/dev/dri", F_OK) != -1 || errno != ENOENT) return 64;
    cl_platform_id p{};
    cl_uint n{};
    if (clGetPlatformIDs(1, &p, &n) || !p || n != 1) return 1;
    unsigned passed{};
#define EXPECT(expr) do { if (!(expr)) { std::fprintf(stderr, "failed line %d\n", __LINE__); return 2; } ++passed; } while (0)
    cl_int error = CL_SUCCESS;
    EXPECT(!clCreateEventFromEGLSyncKHR(nullptr, nullptr, nullptr, &error)
           && error == CL_INVALID_CONTEXT);
    error = CL_SUCCESS;
    EXPECT(!clCreateEventFromGLsyncKHR(nullptr, nullptr, &error)
           && error == CL_INVALID_CONTEXT);
    error = CL_SUCCESS;
    EXPECT(!clCreateFromEGLImageKHR(nullptr, nullptr, nullptr, CL_MEM_READ_ONLY, nullptr, &error)
           && error == CL_INVALID_CONTEXT);
    EXPECT(clCreateSubDevicesEXT(nullptr, nullptr, 0, nullptr, nullptr) == CL_INVALID_DEVICE);
    EXPECT(clEnqueueAcquireEGLObjectsKHR(nullptr, 0, nullptr, 0, nullptr, nullptr) == CL_INVALID_COMMAND_QUEUE);
    EXPECT(clEnqueueReleaseEGLObjectsKHR(nullptr, 0, nullptr, 0, nullptr, nullptr) == CL_INVALID_COMMAND_QUEUE);
    const cl_context_properties props[] = {CL_CONTEXT_PLATFORM, 0, 0};
    EXPECT(clGetGLContextInfoKHR(props, CL_DEVICES_FOR_GL_CONTEXT_KHR, 0, nullptr, nullptr) == CL_INVALID_PLATFORM);
    EXPECT(clGetKernelSubGroupInfoKHR(nullptr, nullptr, CL_KERNEL_SUB_GROUP_COUNT_FOR_NDRANGE_KHR,
                                     0, nullptr, 0, nullptr, nullptr) == CL_INVALID_KERNEL);
    EXPECT(clRetainDeviceEXT(nullptr) == CL_INVALID_DEVICE);
    EXPECT(clReleaseDeviceEXT(nullptr) == CL_INVALID_DEVICE);
    std::printf("ENTRY_ERRORS_PASS checks=%u\n", passed);
    return passed == 10 ? 0 : 3;
}
