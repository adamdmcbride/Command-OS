// SPDX-License-Identifier: MIT
// Only for a separately reviewed, isolated ARM64 Linux run with a trusted parent.
#if defined(REFERENCE) || defined(COMMAND_EGL_TRACE_ONLY)
#error This client has no trace or software mode.
#endif
#define CL_TARGET_OPENCL_VERSION 300
#include <CL/cl.h>
#include <link.h>
#include <dirent.h>
#include <array>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <sys/statvfs.h>
#include <unistd.h>
#define VOTE_STAMPS 10
#include "linux_probe.hpp"
#if defined(CLCHAIN_SOFTWARE)
#error The protected client has no reference mode.
#endif

namespace {
[[noreturn]] void stop(int line, cl_int rc = 0) {
    std::fprintf(stderr, "CL31_REFUSED line=%d rc=%d\n", line, rc);
    std::fflush(stderr);
    std::_Exit(2);
}
#define REQUIRE(expr) do { if (!(expr)) stop(__LINE__); } while (0)
#define CHECK(expr) do { cl_int status_ = (expr); if (status_ != CL_SUCCESS) stop(__LINE__, status_); } while (0)

constexpr char root[] = "/run/command-cl31";
constexpr char executable[] = "/run/command-cl31/device";
constexpr char vendors[] = "/etc/OpenCL/vendors";
constexpr char manifest[] = "/etc/OpenCL/vendors/rusticl.icd";

// The supervisor pins the complete boardup3 manifest, system loader closure
// and stage by digest, device and inode outside this unprivileged process.
// Here we check the same paths at entry, then match the loaded ELF objects
// and their actual mappings against the pre-discovery identities.
#define CLDIR "/opt/command-os/rusticl-de4ef02374f7/lib"
constexpr const char *objects[] = {
    "/usr/lib/libOpenCL.so.1", CLDIR "/command-rusticl.so",
    CLDIR "/libRusticlOpenCL.so.1", CLDIR "/libLLVM.so.19.1",
    CLDIR "/libLLVMSPIRVLib.so.19.1", CLDIR "/libclang-cpp.so.19.1",
    CLDIR "/libedit.so.2", CLDIR "/libtinfo.so.6", CLDIR "/libxml2.so.2",
    CLDIR "/libz3.so.4"
};
constexpr unsigned loader = 0, entry = 1;
constexpr size_t object_count = sizeof objects / sizeof objects[0];

void environment() {
    unsigned cache = 0;
    for (char **item = environ; *item; ++item) {
        const std::string_view value(*item);
        const auto key = value.substr(0, value.find('='));
        if (value == "MESA_SHADER_CACHE_DISABLE=true") {
            ++cache;
            continue;
        }
        for (auto prefix : {"LD_", "RUSTICL_", "MESA_", "GALLIUM_", "LIBGL_", "DRI_",
                            "V3D_", "OCL_", "OPENCL_", "DRM_", "CL_CONFIG_", "CL_LAYER",
                            "LIBCLC_", "CLOVER_", "POCL_", "DISPLAY", "WAYLAND_DISPLAY",
                            "EGL_", "VK_", "CL_ICD_", "LLVM_", "LIBGLVND_"})
            REQUIRE(key.find(prefix) != 0);
    }
    REQUIRE(cache == 1);
}

bool same(const struct stat &a, const struct stat &b) {
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino && a.st_size == b.st_size;
}

void readonly_mount(const char *path, bool executable_mount) {
    struct statvfs v{};
    REQUIRE(!statvfs(path, &v) && (v.f_flag & ST_RDONLY));
    if (executable_mount) REQUIRE(!(v.f_flag & ST_NOEXEC));
}

void only_file(const char *directory, const char *name) {
    auto *dir = opendir(directory);
    REQUIRE(dir);
    unsigned count = 0;
    for (;;) {
        errno = 0;
        auto *item = readdir(dir);
        if (!item) { REQUIRE(errno == 0); break; }
        if (!strcmp(item->d_name, ".") || !strcmp(item->d_name, "..")) continue;
        REQUIRE(!strcmp(item->d_name, name));
        ++count;
    }
    REQUIRE(!closedir(dir) && count == 1);
}

struct Mappings {
    struct stat pins[object_count]{};
    unsigned seen[object_count]{};
    std::uintptr_t point[object_count]{};

    static int object(dl_phdr_info *info, size_t, void *arg) {
        auto &m = *static_cast<Mappings *>(arg);
        const char *path = info->dlpi_name;
        if (!path || !*path || !strcmp(path, "linux-vdso.so.1")) return 0;
        struct stat actual{};
        REQUIRE(!stat(path, &actual));
        for (size_t i = 0; i < object_count; ++i) {
            if (!same(actual, m.pins[i])) {
                const char *base = std::strrchr(path, '/');
                REQUIRE(strcmp(base ? base + 1 : path, std::strrchr(objects[i], '/') + 1));
                continue;
            }
            REQUIRE(++m.seen[i] == 1);
            // The entry is a DT_NEEDED list and has no code of its own.
            for (unsigned j = 0; j < info->dlpi_phnum; ++j) {
                const auto &ph = info->dlpi_phdr[j];
                if (ph.p_type == PT_LOAD && ph.p_filesz &&
                    (ph.p_flags & (i == entry ? PF_R : PF_X))) {
                    m.point[i] = info->dlpi_addr + ph.p_vaddr;
                    break;
                }
            }
            REQUIRE(m.point[i]);
        }
        return 0;
    }

    void verify(bool loaded) {
        REQUIRE(!dl_iterate_phdr(object, this));
        std::ifstream maps("/proc/self/maps");
        std::string line;
        bool found[object_count]{};
        while (std::getline(maps, line)) {
            REQUIRE(line.find("shim") == std::string::npos && line.find("swrast") == std::string::npos);
            char perm[5]{};
            unsigned maj = 0, min = 0;
            unsigned long long lo = 0, hi = 0, inode = 0;
            REQUIRE(sscanf(line.c_str(), "%llx-%llx %4s %*s %x:%x %llu",
                           &lo, &hi, perm, &maj, &min, &inode) == 6 && lo < hi);
            for (size_t i = 0; i < object_count; ++i) {
                if (major(pins[i].st_dev) != maj || minor(pins[i].st_dev) != min ||
                    pins[i].st_ino != inode) continue;
                REQUIRE(loaded || i == loader);
                if (lo <= point[i] && point[i] < hi) {
                    REQUIRE(!found[i] && perm[0] == 'r' && perm[1] == '-' && perm[3] == 'p');
                    REQUIRE(i == entry || perm[2] == 'x');
                    found[i] = true;
                }
            }
        }
        REQUIRE(maps.eof() && !maps.bad());
        for (size_t i = 0; i < object_count; ++i) {
            const bool expected = loaded || i == loader;
            REQUIRE(seen[i] == unsigned(expected) && found[i] == expected);
        }
    }
};

void sealed(bool loaded) {
    struct stat s{};
    REQUIRE(!lstat("/run", &s) && S_ISDIR(s.st_mode));
    REQUIRE(!lstat(root, &s) && S_ISDIR(s.st_mode) && !(s.st_mode & 0222));
    readonly_mount(root, false);
    only_file(root, "device");
    static struct stat pins[object_count + 2]{};
    auto pin = [&](size_t i, const char *path, mode_t mode) {
        // The loader SONAME may be a symlink. Allow a canonical ancestor
        // alias such as /opt, never a symlink in the nine private files.
        REQUIRE(!(i == loader ? stat(path, &s) : lstat(path, &s)));
        REQUIRE(S_ISREG(s.st_mode) && s.st_size > 0 && (s.st_mode & 07777) == mode);
        if (i == object_count) REQUIRE(s.st_uid == 1000);
        else REQUIRE(s.st_uid == 0 && s.st_gid == 0);
        readonly_mount(path, i != object_count + 1);
        if (loaded) REQUIRE(same(s, pins[i]));
        else pins[i] = s;
    };
    pin(object_count, executable, 0555);
    REQUIRE(!stat("/proc/self/exe", &s) && same(s, pins[object_count]));
    for (auto dir : {vendors, CLDIR}) {
        REQUIRE(!lstat(dir, &s) && S_ISDIR(s.st_mode) && s.st_uid == 0 && s.st_gid == 0 &&
                (s.st_mode & 07777) == 0755);
        readonly_mount(dir, false);
    }
    only_file(vendors, "rusticl.icd");
    pin(object_count + 1, manifest, 0644);
    std::ifstream icd(manifest);
    std::string line;
    REQUIRE(pins[object_count + 1].st_size == static_cast<off_t>(strlen(objects[entry]) + 1) &&
            std::getline(icd, line) && line == objects[entry] && icd.peek() == EOF && !icd.bad());
    Mappings m{};
    for (size_t i = 0; i < object_count; ++i) {
        pin(i, objects[i], i == loader ? 0755 : 0644);
        for (size_t j = 0; j < i; ++j) REQUIRE(!same(pins[i], pins[j]));
        m.pins[i] = pins[i];
    }
    m.verify(loaded);
}
#undef CLDIR

template<class T> T field(cl_device_id d, cl_device_info key) {
    T value{};
    size_t bytes{};
    CHECK(clGetDeviceInfo(d, key, sizeof value, &value, &bytes));
    REQUIRE(bytes == sizeof value);
    return value;
}
cl_device_id identify() {
    cl_platform_id p{};
    cl_device_id d{};
    cl_uint count{};
    CHECK(clGetPlatformIDs(1, &p, &count));
    REQUIRE(count == 1 && p);
    auto platform = [p](cl_platform_info key) {
        char text[256]{};
        CHECK(clGetPlatformInfo(p, key, sizeof text, text, nullptr));
        return std::string(text);
    };
    REQUIRE(platform(CL_PLATFORM_NAME) == "rusticl" && platform(CL_PLATFORM_VENDOR) == "Mesa/X.org" &&
            platform(CL_PLATFORM_PROFILE) == "FULL_PROFILE" && platform(CL_PLATFORM_VERSION).find("OpenCL 3.1 ") == 0);
    CHECK(clGetDeviceIDs(p, CL_DEVICE_TYPE_ALL, 1, &d, &count));
    REQUIRE(count == 1 && d && field<cl_platform_id>(d, CL_DEVICE_PLATFORM) == p);
    auto device = [d](cl_device_info key) {
        char text[256]{};
        CHECK(clGetDeviceInfo(d, key, sizeof text, text, nullptr));
        return std::string(text);
    };
    REQUIRE(field<cl_device_type>(d, CL_DEVICE_TYPE) == CL_DEVICE_TYPE_GPU &&
            field<cl_uint>(d, CL_DEVICE_VENDOR_ID) == 0x14e4 && device(CL_DEVICE_VENDOR) == "Broadcom" &&
            device(CL_DEVICE_NAME) == "V3D 7.1.10.2" && device(CL_DEVICE_PROFILE) == "FULL_PROFILE" &&
            device(CL_DEVICE_VERSION).find("OpenCL 3.1 ") == 0 &&
            field<cl_bool>(d, CL_DEVICE_AVAILABLE) && field<cl_bool>(d, CL_DEVICE_COMPILER_AVAILABLE) &&
            (field<cl_device_device_enqueue_capabilities>(d, CL_DEVICE_DEVICE_ENQUEUE_CAPABILITIES) & CL_DEVICE_QUEUE_SUPPORTED));
    sealed(true);
    return d;
}

// Use the same single-client rule as the reset guard. Compare CSD time on this DRM file only.
struct Accounting { reset78::U client, ns; };
Accounting account() {
    reset78::Failure why;
    auto c = reset78::snapshot(why);
    REQUIRE(c && reset78::live(*c, why));
    std::ifstream info("/proc/thread-self/fdinfo/" + std::to_string(c->fd));
    std::string line;
    std::optional<reset78::U> ns;
    while (std::getline(info, line)) {
        constexpr std::string_view key = "drm-engine-csd:";
        std::string_view value(line);
        if (value.find(key) != 0) continue;
        value.remove_prefix(key.size());
        auto start = value.find_first_not_of(" \t");
        REQUIRE(!ns && start != value.npos);
        value.remove_prefix(start);
        reset78::U ticks{};
        const char *end = value.data() + value.size();
        auto result = std::from_chars(value.data(), end, ticks);
        REQUIRE(result.ec == std::errc{} && std::string_view(result.ptr, end - result.ptr) == " ns");
        ns = ticks;
    }
    REQUIRE(info.eof() && !info.bad() && ns && reset78::live(*c, why));
    return {c->number, *ns};
}

void queues(cl_context ctx, cl_device_id d) {
    constexpr cl_queue_properties ooo = CL_QUEUE_OUT_OF_ORDER_EXEC_MODE_ENABLE;
    constexpr cl_queue_properties dev = ooo | CL_QUEUE_ON_DEVICE;
    const cl_queue_properties modes[]{0, ooo, dev, dev | CL_QUEUE_ON_DEVICE_DEFAULT};
    for (auto flags : modes) {
        const cl_queue_properties props[]{CL_QUEUE_PROPERTIES, flags, 0};
        cl_int err{};
        auto q = clCreateCommandQueueWithProperties(ctx, d, props, &err);
        CHECK(err);
        REQUIRE(q);
        CHECK(clRetainCommandQueue(q));
        const cl_int expected = (flags & CL_QUEUE_ON_DEVICE) ? CL_INVALID_COMMAND_QUEUE : CL_SUCCESS;
        for (unsigned i = 0; i < 2; ++i) {
            cl_command_queue_properties actual{};
            CHECK(clGetCommandQueueInfo(q, CL_QUEUE_PROPERTIES, sizeof actual, &actual, nullptr));
            REQUIRE(actual == flags);
            const auto flush = clFlush(q);
            const auto finish = clFinish(q);
            REQUIRE(std::printf("CL31_QUEUE flags=%u round=%u flush=%d finish=%d\n",
                                unsigned(flags), i, flush, finish) > 0);
            REQUIRE(flush == expected && finish == expected);
            CHECK(clReleaseCommandQueue(q));
        }
    }
}

} // namespace
#include "chain.hpp"
namespace {

void compute(cl_context ctx, cl_device_id d) {
    static_assert(reset78::draws == 10);
    clchain::Source row{};
    row.fill(clchain::sentinel);
    cl_int err{};
    auto q = clCreateCommandQueueWithProperties(ctx, d, nullptr, &err);
    CHECK(err);
    REQUIRE(q);
    auto transfer = clCreateCommandQueueWithProperties(ctx, d, nullptr, &err);
    CHECK(err);
    REQUIRE(transfer && transfer != q);
    const char *src = clchain::source;
    auto program = clCreateProgramWithSource(ctx, 1, &src, nullptr, &err);
    CHECK(err);
    CHECK(clBuildProgram(program, 1, &d, "-cl-std=CL3.0", nullptr, nullptr));
    auto kernel = clCreateKernel(program, "tagged", &err);
    CHECK(err);
    auto output = clCreateBuffer(ctx, CL_MEM_READ_WRITE | CL_MEM_COPY_HOST_PTR, sizeof row, row.data(), &err);
    CHECK(err);
    auto stage = clCreateBuffer(ctx, CL_MEM_READ_WRITE, sizeof(clchain::Stage), nullptr, &err);
    CHECK(err);
    REQUIRE(output && stage && output != stage);
    CHECK(clSetKernelArg(kernel, 0, sizeof output, &output));
    CHECK(clFinish(q));
    sealed(true);
    const auto before = account();
    REQUIRE(std::printf("CL31_READY rusticl=3.1 device=V3D_7.1.10.2 client=%llu csd_ns=%llu\n",
                        static_cast<unsigned long long>(before.client), static_cast<unsigned long long>(before.ns)) > 0);
    REQUIRE(!sleep(2));
    reset78::Guard guard;
    for (cl_uint stamp = 1; stamp <= reset78::draws; ++stamp) {
        sealed(true);
        REQUIRE(reset78::check(guard, stamp, reset78::Stage::before));
        clchain::step(ctx, q, transfer, kernel, output, stage, stamp,
            [&] { REQUIRE(reset78::check(guard, stamp, reset78::Stage::finished)); },
            [&] { REQUIRE(reset78::check(guard, stamp, reset78::Stage::readback)); });
    }
    CHECK(clFinish(q));
    const auto after = account();
    REQUIRE(after.client == before.client && after.ns > before.ns);
    REQUIRE(std::printf("CL31_OBSERVE client=%llu csd_ns=%llu\n",
                        static_cast<unsigned long long>(after.client), static_cast<unsigned long long>(after.ns)) > 0);
    REQUIRE(!sleep(2));
    sealed(true);
    REQUIRE(reset78::check(guard, reset78::draws, reset78::Stage::closed) && guard.complete());
    CHECK(clReleaseMemObject(stage));
    CHECK(clReleaseCommandQueue(transfer));
    CHECK(clReleaseMemObject(output));
    CHECK(clReleaseKernel(kernel));
    CHECK(clReleaseProgram(program));
    CHECK(clReleaseCommandQueue(q));
}
}

int main(int argc, char **) {
    struct stat node{};
    if (argc != 1 || lstat("/dev/dri/renderD128", &node) || !S_ISCHR(node.st_mode) ||
        node.st_rdev != makedev(226, 128) || getuid() != 1000 || geteuid() != getuid() ||
        getgid() != 1000 || getegid() != getgid()) return 64;
    alarm(45);
    REQUIRE(!setvbuf(stdout, nullptr, _IOLBF, 0));
    environment();
    sealed(false);
    auto d = identify();
    cl_int err{};
    auto ctx = clCreateContext(nullptr, 1, &d, nullptr, nullptr, &err);
    CHECK(err);
    queues(ctx, d);
    compute(ctx, d);
    CHECK(clReleaseContext(ctx));
    REQUIRE(std::puts("CL31_CHAIN_PASS queue_modes=4 host_queues=2 dispatches=10 events=40 values=640 guards=160 resets=31") >= 0);
    REQUIRE(!std::fflush(stdout));
    return 0;
}
