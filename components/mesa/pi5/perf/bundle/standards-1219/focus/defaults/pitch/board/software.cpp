// SPDX-License-Identifier: MIT
// Offline isolated CPU reference only. Never stage this executable on the Pi.
#if !defined(CLCHAIN_SOFTWARE)
#error Build separately with -DCLCHAIN_SOFTWARE in the no-device SDK.
#endif
#define CL_TARGET_OPENCL_VERSION 300
#include <CL/cl.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

[[noreturn]] static void reject(int line, cl_int code = 0) {
    std::fprintf(stderr, "CPU_CHAIN_REFUSED line=%d rc=%d\n", line, code);
    std::_Exit(2);
}
#define CHECK(expr) do { cl_int result_ = (expr); if (result_ != CL_SUCCESS) reject(__LINE__, result_); } while (0)
#define REQUIRE(expr) do { if (!(expr)) reject(__LINE__); } while (0)
#include "gpu.hpp"
int main(int argc, char **) {
    alarm(45);
    struct stat st{};
    REQUIRE(argc == 1 && lstat("/dev/dri", &st) < 0 && errno == ENOENT);
    REQUIRE(!std::getenv("LD_PRELOAD") && !std::getenv("RUSTICL_DEVICE_TYPE"));
    cl_platform_id platform{};
    cl_device_id d{};
    cl_uint count{};
    CHECK(clGetPlatformIDs(1, &platform, &count));
    REQUIRE(count == 1 && platform);
    CHECK(clGetDeviceIDs(platform, CL_DEVICE_TYPE_ALL, 1, &d, &count));
    REQUIRE(count == 1 && d);
    cl_device_type type{};
    CHECK(clGetDeviceInfo(d, CL_DEVICE_TYPE, sizeof type, &type, nullptr));
    REQUIRE(type == CL_DEVICE_TYPE_CPU);
    char name[512]{}, provider[128]{};
    CHECK(clGetDeviceInfo(d, CL_DEVICE_NAME, sizeof name, name, nullptr));
    CHECK(clGetPlatformInfo(platform, CL_PLATFORM_NAME, sizeof provider, provider, nullptr));
#ifdef CLCHAIN_POCL
    REQUIRE(!std::strcmp(provider, "Portable Computing Language"));
#else
    REQUIRE(!std::strcmp(provider, "rusticl") && !std::strncmp(name, "llvmpipe", 8));
#endif
    REQUIRE(std::printf("CPU_PITCH_REFERENCE platform=%s device=%s\n", provider, name) > 0);
    cl_int err{};
    auto ctx = clCreateContext(nullptr, 1, &d, nullptr, nullptr, &err);
    CHECK(err);
    REQUIRE(ctx);
    auto a = clCreateCommandQueueWithProperties(ctx, d, nullptr, &err);
    CHECK(err);
    pitch::Probe probe;
    REQUIRE(a && probe.prepare(ctx, d));
    for (unsigned stamp = 1; stamp <= 10; ++stamp) {
        unsigned words[80]{};
        REQUIRE(probe.step(a, stamp, words));
        std::printf("CL31_WORDS stamp=%u", stamp);
        for (unsigned w : words) std::printf(" %08x", w);
        std::puts("");
    }
    REQUIRE(probe.close());
    CHECK(clReleaseCommandQueue(a));
    CHECK(clReleaseContext(ctx));
    return 0;
}
