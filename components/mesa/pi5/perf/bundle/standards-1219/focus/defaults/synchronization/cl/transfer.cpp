// SPDX-License-Identifier: MIT
// OpenCL 1.2 copy tests for a private Rusticl llvmpipe build.
#define CL_TARGET_OPENCL_VERSION 120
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
        std::fprintf(stderr, "API_FAILURE line=%d code=%d\n", line, rc);
        std::exit(2);
    }
}
#define OK(call) check((call), __LINE__)

using Bytes = std::vector<unsigned char>;
static constexpr unsigned char pad = 0xe7;
static constexpr size_t zero[3]{};
static cl_context context;
static cl_command_queue queue;
static unsigned cases, failures;

static void verify(const char *tag, const Bytes &actual, const Bytes &expected) {
    ++cases;
    if (actual == expected) {
        std::printf("%s bytes=%zu OK\n", tag, expected.size());
        return;
    }
    ++failures;
    const auto n = std::mismatch(actual.begin(), actual.end(), expected.begin()).first
                   - actual.begin();
    std::printf("%s first=%td expected=%u actual=%u FAIL\n", tag, n,
                unsigned(expected.at(n)), unsigned(actual.at(n)));
}

static Bytes sequence(size_t n) {
    Bytes data(n);
    for (size_t i = 0; i < n; ++i) data[i] = 1 + (i * 13) % 211;
    return data;
}

static cl_mem buffer(const Bytes &data) {
    cl_int err{};
    auto mem = clCreateBuffer(context, CL_MEM_READ_WRITE, data.size(), nullptr, &err);
    OK(err);
    OK(clEnqueueWriteBuffer(queue, mem, CL_TRUE, 0, data.size(), data.data(),
                            0, nullptr, nullptr));
    return mem;
}

static void read_buffer(const char *tag, cl_mem mem, const Bytes &want) {
    Bytes got(want.size());
    OK(clEnqueueReadBuffer(queue, mem, CL_TRUE, 0, got.size(), got.data(),
                           0, nullptr, nullptr));
    verify(tag, got, want);
}

static void event_done(cl_event event, cl_command_type kind) {
    OK(clWaitForEvents(1, &event));
    cl_command_type type{};
    OK(clGetEventInfo(event, CL_EVENT_COMMAND_TYPE, sizeof type, &type, nullptr));
    if (type != kind) std::exit(2);
    OK(clReleaseEvent(event));
}

// Check the actual backing buffer after upload. Test the reverse direction
// independently by seeding the backing buffer from a different host pattern.
static void backed(cl_image_format format, size_t bpp, const char *tag) {
    constexpr size_t start = 32, left = 3, pixels = 4, width = 11;
    const size_t origin[]{left, 0, 0}, region[]{pixels, 1, 1};
    const auto input = sequence(128);
    Bytes expected(160, pad);
    auto src = buffer(input);
    auto backing = buffer(expected);
    cl_image_desc desc{};
    desc.image_type = CL_MEM_OBJECT_IMAGE1D_BUFFER;
    desc.image_width = width;
    desc.buffer = backing;
    cl_int err{};
    auto image = clCreateImage(context, CL_MEM_READ_WRITE, &format, &desc, nullptr, &err);
    OK(err);
    size_t size{};
    OK(clGetImageInfo(image, CL_IMAGE_ELEMENT_SIZE, sizeof size, &size, nullptr));
    if (size != bpp) std::exit(2);

    cl_event ev{};
    OK(clEnqueueCopyBufferToImage(queue, src, image, start, origin, region,
                                  0, nullptr, &ev));
    event_done(ev, CL_COMMAND_COPY_BUFFER_TO_IMAGE);
    std::copy_n(input.begin() + start, pixels * bpp, expected.begin() + left * bpp);
    read_buffer(tag, backing, expected);
    read_buffer("source-intact", src, input);

    const auto seed = sequence(expected.size());
    OK(clEnqueueWriteBuffer(queue, backing, CL_TRUE, 0, seed.size(), seed.data(),
                            0, nullptr, nullptr));
    Bytes reverse(160, pad);
    auto out = buffer(reverse);
    OK(clEnqueueCopyImageToBuffer(queue, image, out, origin, region, start,
                                  0, nullptr, &ev));
    event_done(ev, CL_COMMAND_COPY_IMAGE_TO_BUFFER);
    std::copy_n(seed.begin() + left * bpp, pixels * bpp, reverse.begin() + start);
    read_buffer("reverse", out, reverse);
    read_buffer("backing-intact", backing, seed);
    OK(clReleaseMemObject(out));
    OK(clReleaseMemObject(image));
    OK(clReleaseMemObject(backing));
    OK(clReleaseMemObject(src));
}

// Eight rows with an eight-byte pitch used to take the contiguous path even
// for a three-byte region. Include an independent gap between two slices.
static void rect(size_t width, size_t to_pitch, const char *tag, bool host = false) {
    constexpr size_t rows = 8, from_pitch = 8, from_slice = 96;
    const size_t to_slice = to_pitch * 13;
    const size_t from[]{width == from_pitch ? 0u : 1u, 1, 1};
    const size_t to[]{width == to_pitch ? 0u : 2u, 2, 1};
    const size_t region[]{width, rows, 2};
    const auto input = sequence(512);
    Bytes expected(512, pad);
    auto src = buffer(input);
    auto dst = buffer(expected);
    cl_event ev{};
    if (host) {
        OK(clEnqueueWriteBufferRect(queue, dst, CL_FALSE, to, from, region,
                                    to_pitch, to_slice, from_pitch, from_slice,
                                    input.data(), 0, nullptr, &ev));
        event_done(ev, CL_COMMAND_WRITE_BUFFER_RECT);
    } else {
        OK(clEnqueueCopyBufferRect(queue, src, dst, from, to, region,
                                   from_pitch, from_slice, to_pitch, to_slice, 0, nullptr, &ev));
        event_done(ev, CL_COMMAND_COPY_BUFFER_RECT);
    }
    for (size_t z = 0; z < 2; ++z) {
        for (size_t y = 0; y < rows; ++y) {
            const size_t s = from[0] + (from[1] + y) * from_pitch + (from[2] + z) * from_slice;
            const size_t d = to[0] + (to[1] + y) * to_pitch + (to[2] + z) * to_slice;
            std::copy_n(input.begin() + s, width, expected.begin() + d);
        }
    }
    read_buffer(tag, dst, expected);
    read_buffer("rect-source", src, input);
    OK(clReleaseMemObject(dst));
    OK(clReleaseMemObject(src));
}

// Both the intended and erroneous doubled bases are inside the parent.
// The latter points entirely at sentinel bytes. Read back through ReadImage.
static void texture(size_t base) {
    constexpr size_t offset = 16, width = 8, height = 5;
    const size_t all[]{width, height, 1}, origin[]{1, 1, 0}, region[]{4, 3, 1};
    Bytes input(2 * base + 128, pad);
    const auto payload = sequence(48);
    std::copy(payload.begin(), payload.end(), input.begin() + base + offset);
    auto parent = buffer(input);
    cl_int err{};
    auto source = parent;
    if (base) {
        const cl_buffer_region sub{base, 128};
        source = clCreateSubBuffer(parent, CL_MEM_READ_WRITE, CL_BUFFER_CREATE_TYPE_REGION,
                                   &sub, &err);
        OK(err);
    }
    cl_image_desc desc{};
    desc.image_type = CL_MEM_OBJECT_IMAGE2D;
    desc.image_width = width;
    desc.image_height = height;
    const cl_image_format format{CL_RGBA, CL_UNSIGNED_INT8};
    auto image = clCreateImage(context, CL_MEM_READ_WRITE, &format, &desc, nullptr, &err);
    OK(err);
    Bytes expected(width * height * 4, pad), got(expected.size());
    OK(clEnqueueWriteImage(queue, image, CL_TRUE, zero, all, 0, 0, expected.data(),
                           0, nullptr, nullptr));
    cl_event ev{};
    OK(clEnqueueCopyBufferToImage(queue, source, image, offset, origin, region,
                                  0, nullptr, &ev));
    event_done(ev, CL_COMMAND_COPY_BUFFER_TO_IMAGE);
    OK(clEnqueueReadImage(queue, image, CL_TRUE, zero, all, 0, 0, got.data(),
                          0, nullptr, nullptr));
    for (size_t y = 0; y < 3; ++y)
        std::copy_n(payload.begin() + y * 16, 16, expected.begin() + ((1 + y) * width + 1) * 4);
    verify(base ? "sub-buffer" : "whole-buffer", got, expected);
    read_buffer("parent-intact", parent, input);
    OK(clReleaseMemObject(image));
    if (base) OK(clReleaseMemObject(source));
    OK(clReleaseMemObject(parent));
}

static cl_mem view(cl_mem parent, size_t base) {
    cl_int err{};
    const cl_buffer_region sub{base, 128};
    auto result = clCreateSubBuffer(parent, CL_MEM_READ_WRITE, CL_BUFFER_CREATE_TYPE_REGION,
                                    &sub, &err);
    OK(err);
    return result;
}

static cl_mem image_view(cl_mem backing) {
    cl_image_desc desc{};
    desc.image_type = CL_MEM_OBJECT_IMAGE1D_BUFFER;
    desc.image_width = 24;
    desc.buffer = backing;
    const cl_image_format format{CL_RGBA, CL_UNSIGNED_INT8};
    cl_int err{};
    auto result = clCreateImage(context, CL_MEM_READ_WRITE, &format, &desc, nullptr, &err);
    OK(err);
    return result;
}

// Independent parents. Both the correct destination and the old erroneous
// destination are within the observed allocation and have disjoint guards.
static void offsets(size_t base, size_t dst_base, cl_command_type kind, const char *tag) {
    Bytes input(4 * base, pad), expected(4 * base, pad);
    constexpr size_t read_start = 12, write_start = 20, length = 16;
    const auto data = sequence(length);
    std::copy(data.begin(), data.end(), input.begin() + base + read_start);
    auto in_parent = buffer(input);
    auto out_parent = buffer(expected);
    auto src = view(in_parent, base);
    auto dst = view(out_parent, dst_base);
    const size_t from[]{read_start / 4, 0, 0}, to[]{write_start / 4, 0, 0};
    const size_t extent[]{length / 4, 1, 1};
    cl_event ev{};
    cl_mem a{}, b{};
    switch (kind) {
    case CL_COMMAND_COPY_BUFFER_RECT: {
        const size_t ro[]{read_start, 0, 0}, wo[]{write_start, 0, 0}, count[]{length, 1, 1};
        OK(clEnqueueCopyBufferRect(queue, src, dst, ro, wo, count, 64, 0, 64, 0,
                                   0, nullptr, &ev));
        break;
    }
    case CL_COMMAND_COPY_BUFFER_TO_IMAGE:
        b = image_view(dst);
        OK(clEnqueueCopyBufferToImage(queue, src, b, read_start, to, extent, 0, nullptr, &ev));
        break;
    case CL_COMMAND_COPY_IMAGE_TO_BUFFER:
        a = image_view(src);
        OK(clEnqueueCopyImageToBuffer(queue, a, dst, from, extent, write_start, 0, nullptr, &ev));
        break;
    case CL_COMMAND_COPY_IMAGE:
        a = image_view(src);
        b = image_view(dst);
        OK(clEnqueueCopyImage(queue, a, b, from, to, extent, 0, nullptr, &ev));
        break;
    case CL_COMMAND_COPY_BUFFER:
        OK(clEnqueueCopyBuffer(queue, src, dst, read_start, write_start, length,
                               0, nullptr, &ev));
        break;
    default:
        std::exit(2);
    }
    event_done(ev, kind);
    std::copy(data.begin(), data.end(), expected.begin() + dst_base + write_start);
    Bytes actual(expected.size());
    OK(clEnqueueReadBuffer(queue, out_parent, CL_TRUE, 0, actual.size(), actual.data(),
                           0, nullptr, nullptr));
    if (actual != expected && base != dst_base) {
        Bytes wrong(expected.size(), pad);
        std::copy(data.begin(), data.end(), wrong.begin() + base + write_start);
        if (actual == wrong) std::printf("source-base-reused %s\n", tag);
    }
    verify(tag, actual, expected);
    read_buffer("offset-source", in_parent, input);
    if (a) OK(clReleaseMemObject(a));
    if (b) OK(clReleaseMemObject(b));
    OK(clReleaseMemObject(src));
    OK(clReleaseMemObject(dst));
    OK(clReleaseMemObject(in_parent));
    OK(clReleaseMemObject(out_parent));
}

int main(int argc, char **argv) {
    if (argc != 2 || access("/dev/dri", F_OK) == 0 || errno != ENOENT) return 2;
    cl_platform_id platform{};
    cl_device_id device{};
    cl_uint count{}, bits{};
    OK(clGetPlatformIDs(1, &platform, &count));
    if (count != 1 || !dlopen(argv[1], RTLD_NOLOAD | RTLD_NOW)) return 2;
    OK(clGetDeviceIDs(platform, CL_DEVICE_TYPE_ALL, 1, &device, &count));
    if (count != 1) return 2;
    char name[512]{};
    OK(clGetDeviceInfo(device, CL_DEVICE_NAME, sizeof name, name, nullptr));
    OK(clGetDeviceInfo(device, CL_DEVICE_MEM_BASE_ADDR_ALIGN, sizeof bits, &bits, nullptr));
    if (std::strncmp(name, "llvmpipe", 8) || !bits || bits > 65536 || bits % 8) return 2;
    const auto base = std::lcm(size_t(128), size_t(bits / 8));
    std::printf("provider=%s base=%zu\n", name, base);
    cl_int err{};
    context = clCreateContext(nullptr, 1, &device, nullptr, nullptr, &err);
    OK(err);
    queue = clCreateCommandQueue(context, device, 0, &err);
    OK(err);
    backed({CL_RGBA, CL_UNSIGNED_INT8}, 4, "backed-rgba8");
    backed({CL_RGBA, CL_UNSIGNED_INT16}, 8, "backed-rgba16");
    backed({CL_R, CL_UNSIGNED_INT8}, 1, "backed-r8");
    rect(3, 8, "padded");
    rect(8, 8, "tight");
    rect(3, 12, "unequal");
    rect(3, 8, "write-padded", true);
    rect(8, 8, "write-tight", true);
    rect(3, 12, "write-unequal", true);
    texture(0);
    texture(base);
    offsets(base, base, CL_COMMAND_COPY_BUFFER_RECT, "same-base");
    offsets(base, 3 * base, CL_COMMAND_COPY_BUFFER, "linear");
    offsets(base, 3 * base, CL_COMMAND_COPY_BUFFER_RECT, "rect-offset");
    offsets(base, 3 * base, CL_COMMAND_COPY_BUFFER_TO_IMAGE, "upload-offset");
    offsets(base, 3 * base, CL_COMMAND_COPY_IMAGE_TO_BUFFER, "download-offset");
    offsets(base, 3 * base, CL_COMMAND_COPY_IMAGE, "image-offset");
    OK(clFinish(queue));
    OK(clReleaseCommandQueue(queue));
    OK(clReleaseContext(context));
    std::printf("checks=%u failures=%u\n", cases, failures);
    return cases != 40 ? 2 : failures ? 1 : 0;
}
