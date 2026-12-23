// SPDX-License-Identifier: MIT
// Rusticl CPU regression. Observe the implementation's USE_HOST_PTR image
// mirror before any map/read can refresh it. This is not a portability test.
#define CL_TARGET_OPENCL_VERSION 300
#include <CL/cl.h>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <sys/stat.h>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "REFUSE %d %s\n", __LINE__, #x); return 1; } } while (0)

int main(int argc, char **argv) {
    CHECK(argc == 3 && argv[1][0] == '/');
    bool fixed = !std::strcmp(argv[2], "updated");
    CHECK(fixed || !std::strcmp(argv[2], "parent"));
    struct stat st{};
    CHECK(lstat("/dev/dri", &st) < 0 && errno == ENOENT);
    cl_platform_id platform{};
    cl_device_id dev{};
    cl_uint n{};
    CHECK(!clGetPlatformIDs(1, &platform, &n) && n == 1);
    void *driver = dlopen(argv[1], RTLD_NOLOAD | RTLD_NOW);
    CHECK(driver);
    CHECK(!clGetDeviceIDs(platform, CL_DEVICE_TYPE_ALL, 1, &dev, &n) && n == 1);
    char name[512]{};
    CHECK(!clGetDeviceInfo(dev, CL_DEVICE_NAME, sizeof name, name, nullptr));
    CHECK(!std::strncmp(name, "llvmpipe", 8));
    cl_int err{};
    auto c = clCreateContext(nullptr, 1, &dev, nullptr, nullptr, &err);
    CHECK(!err && c);
    auto q = clCreateCommandQueueWithProperties(c, dev, nullptr, &err);
    CHECK(!err && q);
    cl_image_format fmt{CL_RGBA, CL_UNSIGNED_INT8};
    cl_image_desc desc{};
    desc.image_type = CL_MEM_OBJECT_IMAGE2D;
    desc.image_width = 32;
    desc.image_height = 7;
    desc.image_row_pitch = 256;
    alignas(4096) std::array<unsigned char, 256*7> mirror{};
    std::array<unsigned char, 128*7> src{}, dst{};
    mirror.fill(0xed);
    for (size_t i=0; i<src.size(); ++i)
        src[i] = static_cast<unsigned char>((i*19+5)%227);
    auto image = clCreateImage(c, CL_MEM_USE_HOST_PTR, &fmt, &desc, mirror.data(), &err);
    CHECK(!err && image);
    const size_t origin[]{0,0,0}, region[]{32,7,1};
    CHECK(!clEnqueueWriteImage(q, image, CL_TRUE, origin, region, 128, 0,
                               src.data(), 0, nullptr, nullptr));
    CHECK(!clEnqueueMigrateMemObjects(q, 1, &image, CL_MIGRATE_MEM_OBJECT_HOST,
                                      0, nullptr, nullptr));
    CHECK(!clFinish(q));
    size_t stale=0;
    for (size_t i=0; i<mirror.size(); ++i) {
        if (i%256 >= 128) CHECK(mirror[i] == 0xed);
        else if (mirror[i] != src[(i/256)*128+i%256]) {
            CHECK(mirror[i] == 0xed);
            ++stale;
        }
    }
    CHECK(!clEnqueueReadImage(q, image, CL_TRUE, origin, region, 128, 0,
                              dst.data(), 0, nullptr, nullptr));
    CHECK(dst == src);
    CHECK(!clReleaseMemObject(image));
    CHECK(!clReleaseCommandQueue(q));
    CHECK(!clReleaseContext(c));
    CHECK(!dlclose(driver));
    std::printf("CORE_MIRROR stale=%zu payload=%zu guard=%zu readback=%zu\n",
                stale, src.size(), mirror.size()-src.size(), dst.size());
    CHECK(stale == (fixed ? 0 : src.size()));
}
