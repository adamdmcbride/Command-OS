// SPDX-License-Identifier: MIT
// Offline regression for the Rusticl transfer API. Each oracle transfer
// addresses exactly one row on one layer, so no oracle stride is inferred.
#define CL_TARGET_OPENCL_VERSION 120
#include <CL/cl.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <dlfcn.h>

static void check(cl_int rc, int line) {
    if (rc != CL_SUCCESS) {
        std::fprintf(stderr, "OpenCL error %d at %d\n", rc, line);
        std::exit(2);
    }
}
#define CL_CHECK(call) check((call), __LINE__)

using Bytes = std::array<unsigned char, 1024>;
static constexpr size_t guard = 32, width = 4, row_bytes = width * 4;
static constexpr unsigned char pad = 0xe7;

struct Shape {
    cl_mem_object_type type;
    size_t row, slice;
};
static bool run(cl_context context, cl_command_queue queue, Shape s, bool write,
                unsigned trial) {
    const bool layers = s.type == CL_MEM_OBJECT_IMAGE1D_ARRAY;
    const bool volume = s.type == CL_MEM_OBJECT_IMAGE2D_ARRAY ||
                        s.type == CL_MEM_OBJECT_IMAGE3D;
    const size_t nz = volume ? 2 : 1;
    const size_t origin[] = {1, 1, volume ? 1u : 0u};
    const size_t region[] = {width, 3, nz};
    const size_t single[] = {width + 2, 1, 1};
    const size_t row = s.row ? s.row : row_bytes;
    const size_t slice = s.slice ? s.slice : row * (layers ? 1 : 3);
    cl_image_desc desc{};
    desc.image_type = s.type;
    desc.image_width = single[0];
    desc.image_height = layers ? 0 : 5;
    desc.image_array_size = layers ? 5 : (s.type == CL_MEM_OBJECT_IMAGE2D_ARRAY ? 4 : 0);
    desc.image_depth = s.type == CL_MEM_OBJECT_IMAGE3D ? 4 : 0;
    const cl_image_format format{CL_RGBA, CL_UNSIGNED_INT8};
    cl_int rc = CL_SUCCESS;
    cl_mem image = clCreateImage(context, CL_MEM_READ_WRITE, &format, &desc, nullptr, &rc);
    CL_CHECK(rc);

    Bytes input, expected, got, device;
    input.fill(pad);
    expected.fill(pad);
    got.fill(pad);
    device.fill(0x99);
    for (size_t z = 0; z < nz; ++z)
        for (size_t y = 0; y < 3; ++y)
            for (size_t b = 0; b < row_bytes; ++b) {
                const auto val = static_cast<unsigned char>(1 + b + 20*y + 64*z + trial);
                input.at(guard + z*slice + y*(layers ? slice : row) + b) = val;
                expected.at(((z + origin[2])*5 + y + 1)*24 + 4 + b) = val;
            }
    if (!write) device = expected;
    const size_t planes = volume ? 4 : 1;
    for (size_t z = 0; z < planes; ++z)
        for (size_t y = 0; y < 5; ++y) {
            const size_t position[] = {0, y, z};
            CL_CHECK(clEnqueueWriteImage(queue, image, CL_TRUE, position, single,
                                         0, 0, &device[(z*5+y)*24], 0, nullptr, nullptr));
        }
    if (write) {
        const Bytes original = input;
        CL_CHECK(clEnqueueWriteImage(queue, image, CL_TRUE, origin, region, s.row,
                                     s.slice, &input[guard], 0, nullptr, nullptr));
        if (original != input) std::exit(3);
        for (size_t z = 0; z < planes; ++z)
            for (size_t y = 0; y < 5; ++y) {
                const size_t position[] = {0, y, z};
                CL_CHECK(clEnqueueReadImage(queue, image, CL_TRUE, position, single,
                                            0, 0, &got[(z*5+y)*24], 0, nullptr, nullptr));
            }
        for (size_t k = 0; k < 24*5*planes; ++k)
            if (expected[k] == pad) expected[k] = 0x99;
    } else {
        CL_CHECK(clEnqueueReadImage(queue, image, CL_TRUE, origin, region, s.row,
                                    s.slice, &got[guard], 0, nullptr, nullptr));
        expected = input;
    }
    CL_CHECK(clReleaseMemObject(image));
    auto first = std::mismatch(got.begin(), got.end(), expected.begin()).first;
    std::printf("%02u %s type=%x row=%zu slice=%zu", trial, write ? "write" : "read",
                s.type, s.row, s.slice);
    if (first == got.end()) {
        std::puts(" OK");
        return true;
    }
    const auto offset = static_cast<size_t>(first - got.begin());
    std::printf(" mismatch=%zu expected=%u got=%u\n", offset,
                unsigned(expected[offset]), unsigned(got[offset]));
    return false;
}

int main(int argc, char **argv) {
    if (argc != 2 || access("/dev/dri", F_OK) == 0) return 2;
    cl_platform_id platform{};
    cl_device_id dev{};
    cl_uint count{};
    CL_CHECK(clGetPlatformIDs(1, &platform, &count));
    if (count != 1 || !dlopen(argv[1], RTLD_NOLOAD | RTLD_NOW)) return 2;
    CL_CHECK(clGetDeviceIDs(platform, CL_DEVICE_TYPE_ALL, 1, &dev, &count));
    if (count != 1) return 2;
    char name[512]{};
    CL_CHECK(clGetDeviceInfo(dev, CL_DEVICE_NAME, sizeof name, name, nullptr));
    std::printf("provider=%s\n", name);
    if (std::strncmp(name, "llvmpipe", 8) != 0) return 2;
    cl_int rc{};
    cl_context context = clCreateContext(nullptr, 1, &dev, nullptr, nullptr, &rc);
    CL_CHECK(rc);
    cl_command_queue queue = clCreateCommandQueue(context, dev, 0, &rc);
    CL_CHECK(rc);
    constexpr Shape cases[] = {
        {CL_MEM_OBJECT_IMAGE1D_ARRAY, 0, 0},
        {CL_MEM_OBJECT_IMAGE1D_ARRAY, 32, 0},
        {CL_MEM_OBJECT_IMAGE1D_ARRAY, 16, 16},
        {CL_MEM_OBJECT_IMAGE1D_ARRAY, 16, 32},
        {CL_MEM_OBJECT_IMAGE1D_ARRAY, 0, 64},
        {CL_MEM_OBJECT_IMAGE1D_ARRAY, 32, 96},
        {CL_MEM_OBJECT_IMAGE2D, 32, 0},
        {CL_MEM_OBJECT_IMAGE2D_ARRAY, 32, 128},
        {CL_MEM_OBJECT_IMAGE3D, 32, 128},
    };
    unsigned n = 0, failures = 0;
    for (const auto s : cases)
        for (bool write : {false, true})
            failures += !run(context, queue, s, write, ++n);
    CL_CHECK(clFinish(queue));
    CL_CHECK(clReleaseCommandQueue(queue));
    CL_CHECK(clReleaseContext(context));
    std::printf("cases=%u failures=%u\n", n, failures);
    return failures ? 1 : 0;
}
