// SPDX-License-Identifier: MIT
// Offline only. Compare CL image copies to byte-addressed host reference rows.
#define CL_TARGET_OPENCL_VERSION 200
#define CL_USE_DEPRECATED_OPENCL_1_2_APIS
#include <CL/cl.h>
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <numeric>
#include <unistd.h>
#include <vector>

static void check(cl_int rc, int line) {
    if (rc != CL_SUCCESS) {
        std::fprintf(stderr, "CL_ERROR code=%d line=%d\n", rc, line);
        std::exit(2);
    }
}
#define OK(call) check((call), __LINE__)

using Bytes = std::vector<unsigned char>;
static cl_context context;
static cl_command_queue queue;
static constexpr size_t height = 6;
static size_t width, alignment;
static unsigned checks, failures, packed;

struct Surface {
    cl_mem owner{}, sub{}, image{};
    const size_t pitch, offset;
    Bytes seed;

    Surface(size_t bpp, bool backed, size_t base, bool padded, bool src)
        : pitch((width + (backed && padded ? width : 0)) * bpp),
          offset(backed ? base : 0), seed(offset + height*pitch + (backed ? alignment : 0), 0xf1) {
        for (size_t y = 0; y < height; ++y)
            for (size_t x = 0; x < width*bpp; ++x)
                seed[offset + y*pitch+x] = src ? static_cast<unsigned char>(1 + (37*y+7*x)%199)
                                               : 0xe0;
        cl_int err{};
        cl_image_desc desc{};
        desc.image_type = CL_MEM_OBJECT_IMAGE2D;
        desc.image_width = width;
        desc.image_height = height;
        if (backed) {
            owner = clCreateBuffer(context, CL_MEM_READ_WRITE | CL_MEM_COPY_HOST_PTR,
                                   seed.size(), seed.data(), &err);
            OK(err);
            if (offset) {
                const cl_buffer_region span{offset, height*pitch};
                sub = clCreateSubBuffer(owner, CL_MEM_READ_WRITE, CL_BUFFER_CREATE_TYPE_REGION,
                                        &span, &err);
                OK(err);
            }
            desc.buffer = sub ? sub : owner;
            desc.image_row_pitch = pitch;
        }
        const cl_image_format fmt{CL_RGBA, bpp == 4 ? cl_channel_type(CL_UNSIGNED_INT8)
                                                   : cl_channel_type(CL_UNSIGNED_INT16)};
        image = clCreateImage(context, CL_MEM_READ_WRITE, &fmt, &desc, nullptr, &err);
        OK(err);
        if (backed) {
            size_t actual{};
            OK(clGetImageInfo(image, CL_IMAGE_ROW_PITCH, sizeof actual, &actual, nullptr));
            if (actual != pitch) std::exit(2);
        } else {
            const size_t row[]{width, 1, 1};
            for (size_t y = 0; y < height; ++y) {
                const size_t at[]{0,y,0};
                OK(clEnqueueWriteImage(queue, image, CL_TRUE, at, row, 0, 0,
                                       &seed[y*pitch], 0, nullptr, nullptr));
            }
        }
    }

    Bytes read() const {
        Bytes actual(seed.size(), 0xa6);
        if (owner) {
            OK(clEnqueueReadBuffer(queue, owner, CL_TRUE, 0, actual.size(), actual.data(),
                                   0, nullptr, nullptr));
        } else {
            const size_t row[]{width, 1, 1};
            for (size_t y = 0; y < height; ++y) {
                const size_t at[]{0,y,0};
                OK(clEnqueueReadImage(queue, image, CL_TRUE, at, row, 0, 0,
                                      &actual[y*pitch], 0, nullptr, nullptr));
            }
        }
        return actual;
    }
    ~Surface() {
        OK(clReleaseMemObject(image));
        if (sub) OK(clReleaseMemObject(sub));
        if (owner) OK(clReleaseMemObject(owner));
    }
    Surface(const Surface &) = delete;
    Surface &operator=(const Surface &) = delete;
};

enum class Shape { single, full, narrow, padded };
static void copy_case(size_t bpp, unsigned mask, size_t base, Shape shape) {
    const bool backed_src = mask & 1, backed_dst = mask & 2;
    const bool full = shape == Shape::full, padded = shape == Shape::padded;
    Surface src(bpp, backed_src, base, padded, true);
    Surface dst(bpp, backed_dst, 3*base, padded, false);
    const size_t from[]{full ? 0u : 2u, 1, 0}, to[]{full ? 0u : 4u, 2, 0};
    const size_t region[]{full ? width : 3, shape == Shape::single ? 1u : 3u, 1};
    const auto row_bytes = region[0]*bpp;
    const size_t s = src.offset + src.pitch*from[1] + bpp*from[0];
    const size_t d = dst.offset + dst.pitch*to[1] + bpp*to[0];
    auto want = dst.seed, legacy = dst.seed;
    for (size_t y = 0; y < region[1]; ++y) {
        std::copy_n(src.seed.data()+s+y*src.pitch, row_bytes, want.data()+d+y*dst.pitch);
        std::copy_n(src.seed.data()+s+y*(mask == 1 ? row_bytes : src.pitch), row_bytes,
                    legacy.data()+d+y*(mask == 2 ? row_bytes : dst.pitch));
    }
    cl_event done{};
    OK(clEnqueueCopyImage(queue, src.image, dst.image, from, to, region, 0, nullptr, &done));
    OK(clWaitForEvents(1,&done));
    cl_command_type type{};
    OK(clGetEventInfo(done, CL_EVENT_COMMAND_TYPE, sizeof type, &type, nullptr));
    if (type != CL_COMMAND_COPY_IMAGE) std::exit(2);
    OK(clReleaseEvent(done));
    OK(clFinish(queue));
    const auto actual = dst.read();
    const bool src_ok = src.read() == src.seed;
    const bool ok = src_ok && actual == want;
    const bool legacy_only = src_ok && actual != want && actual == legacy;
    ++checks;
    failures += !ok;
    packed += legacy_only;
    std::printf("bpp=%zu backed=%u base=%zu shape=%u pitch=%zu,%zu copied=%zux%zu src_ok=%d %s\n",
                bpp, mask, base, unsigned(shape), src.pitch, dst.pitch, row_bytes, region[1],
                int(src_ok), ok ? "PASS" : legacy_only ? "PACKED" : "OTHER");
}

int main(int argc, char **argv) {
    if (argc != 2 || access("/dev/dri", F_OK) == 0 || errno != ENOENT) return 2;
    cl_platform_id platform{};
    cl_device_id device{};
    cl_uint count{}, bits{}, pixels{}, address{};
    OK(clGetPlatformIDs(1, &platform, &count));
    if (count != 1 || !dlopen(argv[1], RTLD_NOLOAD | RTLD_NOW)) return 2;
    OK(clGetDeviceIDs(platform, CL_DEVICE_TYPE_ALL, 1, &device, &count));
    if (count != 1) return 2;
    char name[512]{};
    OK(clGetDeviceInfo(device, CL_DEVICE_NAME, sizeof name, name, nullptr));
    if (std::strncmp(name, "llvmpipe", 8)) return 2;
    OK(clGetDeviceInfo(device, CL_DEVICE_MEM_BASE_ADDR_ALIGN, sizeof bits, &bits, nullptr));
    OK(clGetDeviceInfo(device, CL_DEVICE_IMAGE_PITCH_ALIGNMENT, sizeof pixels, &pixels, nullptr));
    OK(clGetDeviceInfo(device, CL_DEVICE_IMAGE_BASE_ADDRESS_ALIGNMENT, sizeof address, &address, nullptr));
    std::printf("provider=%s bits=%u pitch=%u address=%u\n", name, bits, pixels, address);
    if (!pixels || !address) return 77;
    if (pixels > 4096 || address > 4096 || !bits || bits > 65536 || bits%8) return 2;
    width = std::lcm(size_t(16), size_t(pixels));
    alignment = std::lcm(std::lcm(size_t(128), size_t(bits/8)), size_t(address)*8);
    if (width > 4096 || alignment > (1u<<20)) return 2;
    cl_int err{};
    context = clCreateContext(nullptr, 1, &device, nullptr, nullptr, &err);
    OK(err);
    queue = clCreateCommandQueue(context, device, 0, &err);
    OK(err);
    for (size_t bpp : {4u,8u}) {
        copy_case(bpp, 0, 0, Shape::narrow);
        for (unsigned mask : {1u, 2u, 3u})
            for (size_t base : {size_t(0), alignment})
                for (Shape shape : {Shape::single, Shape::full, Shape::narrow, Shape::padded})
                    copy_case(bpp, mask, base, shape);
    }
    OK(clReleaseCommandQueue(queue));
    OK(clReleaseContext(context));
    std::printf("checks=%u failures=%u packed=%u\n", checks, failures, packed);
    return checks != 50 ? 2 : failures ? 1 : 0;
}
