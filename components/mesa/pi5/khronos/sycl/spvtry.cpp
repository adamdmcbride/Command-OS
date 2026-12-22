// Offline IL build probe. The operator must isolate and verify the GPU provider.
// This tool does not enqueue work or measure execution.
#define CL_TARGET_OPENCL_VERSION 300
#include <CL/cl.h>
#include <cstdio>
#include <fstream>
#include <vector>

namespace {
int build_all(int argc, char **argv) {
    if (argc < 2) return 2;
    cl_platform_id p{};
    cl_device_id device{};
    cl_uint count = 0;
    cl_int rc = clGetPlatformIDs(1, &p, &count);
    if (rc || count != 1 || !p) {
        std::fprintf(stderr, "platform count=%u rc=%d\n", count, rc);
        return 2;
    }
    rc = clGetDeviceIDs(p, CL_DEVICE_TYPE_GPU, 1, &device, &count);
    if (rc || count != 1 || !device) {
        std::fprintf(stderr, "GPU count=%u rc=%d\n", count, rc);
        return 2;
    }
    char il[512]{};
    if (clGetDeviceInfo(device, CL_DEVICE_IL_VERSION, sizeof il, il, nullptr) != CL_SUCCESS || !il[0])
        return 2;
    std::printf("IL: %.*s\n", int(sizeof il), il);
    cl_context ctx = clCreateContext(nullptr, 1, &device, nullptr, nullptr, &rc);
    if (rc || !ctx) return 2;
    unsigned failures = 0;
    for (int i = 1; i < argc; i++) {
        std::ifstream in(argv[i], std::ios::binary | std::ios::ate);
        const auto bytes = in.tellg();
        if (!in || bytes < 20 || bytes > 64*1024*1024 || bytes % 4) {
            std::printf("FAIL %s unreadable-or-length\n",argv[i]);
            ++failures;
            continue;
        }
        std::vector<cl_uint> words(bytes / 4);
        if (!in.seekg(0).read(reinterpret_cast<char *>(words.data()), bytes) || words[0] != 0x07230203u) {
            std::printf("FAIL %s unreadable-or-format\n",argv[i]);
            ++failures;
            continue;
        }
        cl_program pr = clCreateProgramWithIL(ctx, words.data(), bytes, &rc);
        if (rc || !pr) {
            std::printf("FAIL %s create=%d\n",argv[i],rc);
            ++failures;
            continue;
        }
        const auto build = clBuildProgram(pr, 1, &device, "", nullptr, nullptr);
        cl_build_status status = CL_BUILD_NONE;
        const auto info = clGetProgramBuildInfo(pr, device, CL_PROGRAM_BUILD_STATUS,
                                                 sizeof status, &status, nullptr);
        std::vector<char> log(65536);
        size_t n = 0;
        const auto log_rc = clGetProgramBuildInfo(pr, device, CL_PROGRAM_BUILD_LOG,
                                                   log.size(), log.data(), &n);
        const auto release = clReleaseProgram(pr);
        bool ok = !build && !info && status == CL_BUILD_SUCCESS && !release;
        if (!ok) ++failures;
        std::printf("%s %s build=%d status=%d info=%d release=%d log_rc=%d log: %.*s\n",
                    ok ? "OK" : "FAIL",argv[i],build,status,info,release,log_rc,
                    !log_rc && n <= log.size() ? int(n) : 0, log.data());
    }
    if (clReleaseContext(ctx) != CL_SUCCESS) return 2;
    std::printf("TOTAL modules=%d failures=%u\n",argc-1,failures);
    return failures ? 1 : 0;
}
}
#ifndef SPVTRY_TEST
int main(int argc, char **argv) { return build_all(argc, argv); }
#endif
