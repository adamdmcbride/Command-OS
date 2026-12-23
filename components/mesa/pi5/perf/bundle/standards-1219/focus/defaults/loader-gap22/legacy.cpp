// SPDX-License-Identifier: MIT
// Link against the older SONAME. A missing versioned import fails before main.
#define CL_TARGET_OPENCL_VERSION 310
#include <CL/cl_egl.h>
#include <CL/cl_ext.h>
#include <CL/cl_gl.h>
#include <dlfcn.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>

int main() {
    if (access("/dev/dri", F_OK) != -1 || errno != ENOENT) return 64;
    const char *path = "/usr/lib/libOpenCL.so.1";
    void *loader = dlopen(path, RTLD_NOW | RTLD_NOLOAD);
    struct stat file{};
    if (!loader || stat(path, &file)) return 1;
    auto same = [&](void *ptr) {
        Dl_info info{};
        struct stat origin{};
        return ptr && dladdr(ptr, &info) && info.dli_fname &&
               !stat(info.dli_fname, &origin) && file.st_dev == origin.st_dev &&
               file.st_ino == origin.st_ino;
    };
    FILE *input = std::fopen("/stock.abi", "r");
    if (!input) return 2;
    std::set<std::string> seen;
    char line[256];
    while (std::fgets(line, sizeof line, input)) {
        auto *sep = std::strstr(line, "@@OPENCL_");
        auto *end = std::strchr(line, '\n');
        if (!end || !sep || sep >= end) return 3;
        *end = *sep = 0;
        void *p = dlvsym(loader, line, sep + 2);
        if (!same(p) || p != dlsym(loader, line) || !seen.emplace(line).second)
            return 4;
    }
    if (std::ferror(input) || std::fclose(input) || seen.size() != 133) return 5;
    unsigned linked = 0;
#define VERIFY(fn) do { if (reinterpret_cast<void *>(&fn) != dlsym(loader, #fn)) return 6; ++linked; } while (0)
    VERIFY(clCreateEventFromEGLSyncKHR);
    VERIFY(clCreateEventFromGLsyncKHR);
    VERIFY(clCreateFromEGLImageKHR);
    VERIFY(clCreateSubDevicesEXT);
    VERIFY(clEnqueueAcquireEGLObjectsKHR);
    VERIFY(clEnqueueReleaseEGLObjectsKHR);
    VERIFY(clGetGLContextInfoKHR);
    VERIFY(clGetKernelSubGroupInfoKHR);
    VERIFY(clReleaseDeviceEXT);
    VERIFY(clRetainDeviceEXT);
#undef VERIFY
    cl_platform_id platform{};
    cl_uint count{};
    if (clGetPlatformIDs(1, &platform, &count) || count != 1 || !platform) return 7;
    char name[64]{};
    if (clGetPlatformInfo(platform, CL_PLATFORM_NAME, sizeof name, name, nullptr) ||
        std::strcmp(name, "rusticl")) return 8;
    std::printf("LEGACY_PASS versions=%zu imports=%u platform=%s\n", seen.size(), linked, name);
    return dlclose(loader) ? 9 : 0;
}
