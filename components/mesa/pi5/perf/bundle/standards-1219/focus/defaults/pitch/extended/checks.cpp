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

static bool command(cl_event event, cl_command_type kind) {
    cl_command_type got{};
    CL_CHECK(clWaitForEvents(1, &event));
    CL_CHECK(clGetEventInfo(event, CL_EVENT_COMMAND_TYPE, sizeof got, &got, nullptr));
    CL_CHECK(clReleaseEvent(event));
    std::printf("command=%x expected=%x %s\n", got, kind, got == kind ? "OK" : "FAIL");
    return got == kind;
}

static unsigned mapped(cl_context context, cl_command_queue queue) {
    alignas(128) Bytes host;
    host.fill(pad);
    for (size_t layer = 0; layer < 5; ++layer)
        for (size_t b = 0; b < 24; ++b)
            host[layer*96+b] = static_cast<unsigned char>(layer*32+b);
    Bytes expected = host;
    cl_image_desc desc{};
    desc.image_type = CL_MEM_OBJECT_IMAGE1D_ARRAY;
    desc.image_width = 6;
    desc.image_array_size = 5;
    desc.image_row_pitch = 32;
    desc.image_slice_pitch = 96;
    const cl_image_format format{CL_RGBA, CL_UNSIGNED_INT8};
    cl_int rc{};
    cl_mem image = clCreateImage(context, CL_MEM_READ_WRITE | CL_MEM_USE_HOST_PTR,
                                 &format, &desc, host.data(), &rc);
    CL_CHECK(rc);
    const size_t origin[] = {1, 1, 0}, region[] = {4, 3, 1};
    size_t row{}, slice{};
    cl_event event{};
    auto *ptr = static_cast<unsigned char *>(clEnqueueMapImage(
        queue, image, CL_TRUE, CL_MAP_READ | CL_MAP_WRITE, origin, region, &row,
        &slice, 0, nullptr, &event, &rc));
    CL_CHECK(rc);
    unsigned errors = !command(event, CL_COMMAND_MAP_IMAGE);
    bool ok = row == 32 && slice == 96 && ptr == host.data() + 100 && host == expected;
    if (ok) {
        for (size_t layer = 0; layer < 3; ++layer)
            for (size_t b = 0; b < row_bytes; ++b)
                ptr[layer*slice+b] = expected[100+layer*slice+b] = 0xd1;
    }
    CL_CHECK(clEnqueueUnmapMemObject(queue, image, ptr, 0, nullptr, &event));
    errors += !command(event, CL_COMMAND_UNMAP_MEM_OBJECT);
    for (size_t layer = 0; layer < 5; ++layer) {
        size_t at[] = {0, layer, 0}, single[] = {6, 1, 1};
        unsigned char actual[24]{};
        CL_CHECK(clEnqueueReadImage(queue, image, CL_TRUE, at, single,
                                    0, 0, actual, 0, nullptr, nullptr));
        ok &= !std::memcmp(actual, &expected[layer*96], sizeof actual);
    }
    std::printf("host offset100 row=%zu slice=%zu %s\n", row, slice, ok ? "OK" : "FAIL");
    errors += !ok;

    const size_t single[] = {4, 1, 1};
    std::array<cl_uchar, row_bytes> values{};
    CL_CHECK(clEnqueueWriteImage(queue, image, CL_TRUE, origin, single,
                                 0, 0, values.data(), 0, nullptr, &event));
    errors += !command(event, CL_COMMAND_WRITE_IMAGE);
    CL_CHECK(clEnqueueReadImage(queue, image, CL_TRUE, origin, single,
                                0, 0, values.data(), 0, nullptr, &event));
    errors += !command(event, CL_COMMAND_READ_IMAGE);
    const cl_uint color[] = {1, 2, 3, 4};
    CL_CHECK(clEnqueueFillImage(queue, image, color, origin, single, 0, nullptr, &event));
    errors += !command(event, CL_COMMAND_FILL_IMAGE);
    CL_CHECK(clReleaseMemObject(image));
    return errors;
}

static unsigned dimensions(cl_context context) {
    struct ShapeInfo { cl_mem_object_type kind; size_t height, depth, layers; };
    constexpr ShapeInfo shapes[] = {
        {CL_MEM_OBJECT_IMAGE1D, 0, 0, 0},
        {CL_MEM_OBJECT_IMAGE1D_ARRAY, 0, 0, 4},
        {CL_MEM_OBJECT_IMAGE2D, 3, 0, 0},
        {CL_MEM_OBJECT_IMAGE2D_ARRAY, 3, 0, 4},
        {CL_MEM_OBJECT_IMAGE3D, 3, 2, 0}
    };
    const cl_image_format format{CL_RGBA, CL_UNSIGNED_INT8};
    unsigned failures = 0;
    for (auto s : shapes) {
        for (size_t unused : {0u, 1u}) {
            cl_image_desc desc{};
            desc.image_type = s.kind;
            desc.image_width = 6;
            desc.image_height = s.height ? s.height : unused;
            desc.image_depth = s.depth ? s.depth : unused;
            desc.image_array_size = s.layers ? s.layers : unused;
            cl_int rc{};
            cl_mem image = clCreateImage(context, CL_MEM_READ_WRITE, &format, &desc, nullptr, &rc);
            CL_CHECK(rc);
            auto get = [&](cl_image_info what) {
                size_t n{}, bytes{};
                CL_CHECK(clGetImageInfo(image, what, sizeof n, &n, &bytes));
                if (bytes != sizeof n) std::exit(4);
                return n;
            };
            const auto w = get(CL_IMAGE_WIDTH), h = get(CL_IMAGE_HEIGHT);
            const auto d = get(CL_IMAGE_DEPTH), a = get(CL_IMAGE_ARRAY_SIZE);
            bool ok = w == 6 && h == s.height && d == s.depth && a == s.layers;
            failures += !ok;
            std::printf("type=%x unused=%zu width=%zu height=%zu depth=%zu layers=%zu %s\n",
                        s.kind, unused, w, h, d, a, ok ? "OK" : "FAIL");
            CL_CHECK(clReleaseMemObject(image));
        }
    }
    return failures;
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
    if (std::strncmp(name, "llvmpipe", 8) != 0 && std::strncmp(name, "V3D ", 4) != 0) return 2;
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
    failures += dimensions(context);
    failures += mapped(context, queue);
    CL_CHECK(clFinish(queue));
    CL_CHECK(clReleaseCommandQueue(queue));
    CL_CHECK(clReleaseContext(context));
    std::printf("transfers=%u dimensions=10 mapped=1 events=5 failures=%u\n", n, failures);
    return failures ? 1 : 0;
}
