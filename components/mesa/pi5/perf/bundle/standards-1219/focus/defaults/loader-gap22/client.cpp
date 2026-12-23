// SPDX-License-Identifier: MIT
// One process per loader. Compile and query only. The supervisor checks
// hashes, the private vendor view, actual mappings and reset counters.
#if defined(OFFLINE_ONLY) == defined(PHYSICAL_ONLY)
#error Choose exactly one test environment.
#endif
#define CL_TARGET_OPENCL_VERSION 310
#include <CL/cl.h>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <poll.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

namespace {
[[noreturn]] void fail(int line, cl_int error = 0) {
    std::fprintf(stderr, "LOCAL_REFUSED line=%d rc=%d\n", line, error);
    std::exit(2);
}
#define REQUIRE(expr) do { if (!(expr)) fail(__LINE__); } while (false)
#define CHECK(expr) do { cl_int r_ = (expr); if (r_ != CL_SUCCESS) fail(__LINE__, r_); } while (false)

bool allowed() {
#ifdef OFFLINE_ONLY
    struct stat s{};
    return lstat("/dev/dri", &s) < 0 && errno == ENOENT;
#else
    for (char **v = environ; *v; ++v)
        for (const char *key : {"LD_", "RUSTICL_", "OCL_", "OPENCL_", "MESA_",
                                "GALLIUM_", "LIBGL_", "DRI_", "V3D_", "V3DV_"})
            if (!std::strncmp(*v, key, std::strlen(key))) return false;
    struct stat node{}, input{};
    return getuid() == 1000 && geteuid() == getuid() &&
           getgid() == 1000 && getegid() == getgid() &&
           !lstat("/dev/dri/renderD128", &node) && S_ISCHR(node.st_mode) &&
           node.st_rdev == makedev(226,128) &&
           !fstat(STDIN_FILENO, &input) && S_ISFIFO(input.st_mode);
#endif
}

struct Loader {
    struct stat file{};
    void *handle{};
    explicit Loader(const char *path) {
        REQUIRE(!stat(path, &file) && S_ISREG(file.st_mode));
        handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
        REQUIRE(handle);
    }
    // A dependency's export must not be mistaken for a loader entry point.
    void *symbol(const char *name, bool optional = false) const {
        void *addr = dlsym(handle, name);
        if (!addr && optional) return nullptr;
        Dl_info info{};
        struct stat origin{};
        REQUIRE(addr && dladdr(addr, &info) && info.dli_fname &&
                !stat(info.dli_fname, &origin) && file.st_dev == origin.st_dev &&
                file.st_ino == origin.st_ino);
        return addr;
    }
};
using Suggest = decltype(&clGetKernelSuggestedLocalWorkSize);
using Shape = std::array<size_t, 4>;
constexpr Shape global{128,16,8,1};
constexpr Shape offset{1,3,7,0};
constexpr size_t guard = 0x5a57cafe;

Shape query(Suggest fn, const char *route, cl_command_queue q, cl_kernel k,
            cl_uint dim, size_t bound, const Shape &limits) {
    Shape result{guard,guard,guard,guard};
    CHECK(fn(q, k, dim, offset.data(), global.data(), result.data()));
    size_t product = 1;
    for (size_t j = 0; j < dim; ++j) {
        REQUIRE(result[j] && result[j] <= limits[j] && result[j] <= global[j] &&
                global[j] % result[j] == 0 && result[j] <= bound / product);
        product *= result[j];
    }
    for (size_t j = dim; j < result.size(); ++j) REQUIRE(result[j] == guard);
    std::printf("SUGGEST route=%s dims=%u result=%zu,%zu,%zu\n", route, dim,
                result[0], dim >= 2 ? result[1] : 0, dim >= 3 ? result[2] : 0);
    return result;
}

void negatives(Suggest fn, cl_command_queue q, cl_kernel k) {
    Shape out{};
    REQUIRE(fn(q, k, 4, offset.data(), global.data(), out.data()) == CL_INVALID_WORK_DIMENSION);
    REQUIRE(fn(q, k, 1, offset.data(), global.data(), nullptr) == CL_INVALID_VALUE);
}
} // namespace

int main(int argc, char **argv) {
    if (argc != 3 || argv[1][0] != '/' ||
        (std::strcmp(argv[2], "installed") && std::strcmp(argv[2], "private")) ||
        !allowed()) return 64;
    const bool integrated = !std::strcmp(argv[2], "private");
#ifdef PHYSICAL_ONLY
    if (std::strcmp(argv[1], integrated ? "/run/command-cl31/libOpenCL.so.1" :
                                        "/usr/lib/libOpenCL.so.1.0.0")) return 64;
#endif
    const Loader loader(argv[1]);
#define LOAD(func) const auto func = reinterpret_cast<decltype(&::func)>(loader.symbol(#func))
    LOAD(clGetPlatformIDs);
    LOAD(clGetPlatformInfo);
    LOAD(clGetDeviceIDs);
    LOAD(clGetDeviceInfo);
    LOAD(clGetExtensionFunctionAddressForPlatform);
    LOAD(clCreateContext);
    LOAD(clCreateCommandQueueWithProperties);
    LOAD(clCreateProgramWithSource);
    LOAD(clBuildProgram);
    LOAD(clCreateKernel);
    LOAD(clCreateBuffer);
    LOAD(clSetKernelArg);
    LOAD(clGetKernelWorkGroupInfo);
    LOAD(clReleaseMemObject);
    LOAD(clReleaseKernel);
    LOAD(clReleaseProgram);
    LOAD(clReleaseCommandQueue);
    LOAD(clReleaseContext);
#undef LOAD
    const char *name = "clGetKernelSuggestedLocalWorkSize";
    const char *alias = "clGetKernelSuggestedLocalWorkSizeKHR";
    auto direct = reinterpret_cast<Suggest>(loader.symbol(name, true));
    const auto versioned = dlvsym(loader.handle, name, "OPENCL_3.1");
    const auto direct_khr = loader.symbol(alias, true);
    std::printf("LOOKUP loader=%s core=%u versioned=%u direct_khr=%u\n",
                argv[2], unsigned(direct != nullptr), unsigned(versioned != nullptr),
                unsigned(direct_khr != nullptr));
    cl_uint count{};
    cl_platform_id p{};
    cl_device_id d{};
    CHECK(clGetPlatformIDs(1, &p, &count));
    REQUIRE(p && count == 1);
    CHECK(clGetDeviceIDs(p, CL_DEVICE_TYPE_ALL, 1, &d, &count));
    REQUIRE(d && count == 1);
    char text[256]{};
    CHECK(clGetPlatformInfo(p, CL_PLATFORM_NAME, sizeof text, text, nullptr));
    REQUIRE(!std::strcmp(text, "rusticl"));
    CHECK(clGetDeviceInfo(d, CL_DEVICE_NAME, sizeof text, text, nullptr));
    REQUIRE(!std::strcmp(text, "V3D 7.1.10.2"));
    CHECK(clGetDeviceInfo(d, CL_DEVICE_VERSION, sizeof text, text, nullptr));
    REQUIRE(!std::strncmp(text, "OpenCL 3.1 ", 11));
    cl_device_type type{};
    cl_bool compiler{};
    CHECK(clGetDeviceInfo(d, CL_DEVICE_TYPE, sizeof type, &type, nullptr));
    CHECK(clGetDeviceInfo(d, CL_DEVICE_COMPILER_AVAILABLE, sizeof compiler, &compiler, nullptr));
    REQUIRE(type == CL_DEVICE_TYPE_GPU && compiler == CL_TRUE);
    auto khr = reinterpret_cast<Suggest>(clGetExtensionFunctionAddressForPlatform(p, alias));
    std::printf("PLATFORM rusticl=3.1 gpu=V3D_7.1.10.2 platform_khr=%u\n", unsigned(khr != nullptr));
#ifdef OFFLINE_ONLY
    std::puts("OFFLINE_ONLY");
#else
    std::puts("READY");
    REQUIRE(!std::fflush(stdout));
    pollfd input{STDIN_FILENO, POLLIN, 0};
    char go{};
    if (poll(&input, 1, 15000) != 1 || !(input.revents & POLLIN) ||
        read(STDIN_FILENO, &go, 1) != 1 || go != 'G') return 64;
#endif
    if (!direct && !khr) {
        std::puts("LOCAL_GAP reason=no_entry submissions=0");
        return 4;
    }
    cl_int rc{};
    auto ctx = clCreateContext(nullptr, 1, &d, nullptr, nullptr, &rc);
    CHECK(rc); REQUIRE(ctx);
    auto q = clCreateCommandQueueWithProperties(ctx, d, nullptr, &rc);
    CHECK(rc); REQUIRE(q);
    const char *src = "__kernel void point(__global int *dst){dst[get_global_id(0)]=11;}";
    auto prog = clCreateProgramWithSource(ctx, 1, &src, nullptr, &rc);
    CHECK(rc); REQUIRE(prog);
    CHECK(clBuildProgram(prog, 1, &d, nullptr, nullptr, nullptr));
    auto k = clCreateKernel(prog, "point", &rc);
    CHECK(rc); REQUIRE(k);
    auto b = clCreateBuffer(ctx, CL_MEM_WRITE_ONLY, 1u << 18, nullptr, &rc);
    CHECK(rc); REQUIRE(b);
    CHECK(clSetKernelArg(k, 0, sizeof b, &b));
    size_t bound{};
    Shape limits{};
    CHECK(clGetKernelWorkGroupInfo(k, d, CL_KERNEL_WORK_GROUP_SIZE, sizeof bound, &bound, nullptr));
    CHECK(clGetDeviceInfo(d, CL_DEVICE_MAX_WORK_ITEM_SIZES, sizeof limits, limits.data(), nullptr));
    REQUIRE(bound);
    for (cl_uint dim = 1; dim <= 3; ++dim) {
        Shape ext{};
        if (khr) ext = query(khr, "khr", q, k, dim, bound, limits);
        if (direct) {
            auto core = query(direct, "core", q, k, dim, bound, limits);
            if (khr) REQUIRE(core == ext);
        }
    }
    if (khr) negatives(khr, q, k);
    if (direct) negatives(direct, q, k);
    CHECK(clReleaseMemObject(b));
    CHECK(clReleaseKernel(k));
    CHECK(clReleaseProgram(prog));
    CHECK(clReleaseCommandQueue(q));
    CHECK(clReleaseContext(ctx));
    if (!direct || !khr) {
        std::printf("LOCAL_GAP reason=%s queries=3 rejections=2 submissions=0\n",
                    direct ? "no_platform_khr" : "no_core");
        return direct ? 5 : 3;
    }
    if (integrated) REQUIRE(versioned && reinterpret_cast<Suggest>(versioned) == direct);
    std::puts("LOCAL_SIZE_PASS core=3 alias=3 rejections=4 submissions=0");
}
