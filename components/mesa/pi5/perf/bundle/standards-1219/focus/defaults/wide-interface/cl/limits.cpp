// SPDX-License-Identifier: MIT
// Isolated Rusticl descriptor checks. No command queue, dispatch or host pointer.
#define CL_TARGET_OPENCL_VERSION 300
#include <CL/cl.h>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <initializer_list>
#include <unistd.h>

using Query = cl_int(CL_API_CALL *)(cl_context, const cl_mem_properties *, cl_mem_flags,
    const cl_image_format *, const cl_image_desc *, cl_uint, size_t, void *, size_t *);
constexpr cl_uint bytes = 0x12b2, width = 0x12b3, height = 0x12b4;
constexpr int64_t invalid = CL_INVALID_IMAGE_DESCRIPTOR;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #x); std::exit(2); } } while (false)

int main(int argc, char **argv) {
    CHECK(argc == 3 && access("/dev/dri", F_OK) == -1 && errno == ENOENT);
    const bool fixed = !std::strcmp(argv[2], "fixed");
    CHECK(fixed || !std::strcmp(argv[2], "parent"));
    cl_platform_id p{};
    cl_device_id dev{};
    cl_uint n{}, pa{};
    char name[256]{};
    CHECK(!clGetPlatformIDs(1, &p, &n) && n == 1);
    CHECK(dlopen(argv[1], RTLD_NOLOAD | RTLD_NOW));
    CHECK(!clGetDeviceIDs(p, CL_DEVICE_TYPE_ALL, 1, &dev, &n) && n == 1);
    auto info = [&](cl_device_info key, auto &out) {
        CHECK(!clGetDeviceInfo(dev, key, sizeof out, &out, nullptr));
    };
    info(CL_DEVICE_NAME, name);
    info(CL_DEVICE_IMAGE_PITCH_ALIGNMENT, pa);
#ifdef V3D_SHIM
    CHECK(!std::strcmp(name, "V3D 7.1.10.2") && pa == 16);
#else
    CHECK(!std::strncmp(name, "llvmpipe", 8) && pa == 1);
#endif
    size_t max2{}, max3{};
    info(CL_DEVICE_IMAGE2D_MAX_HEIGHT, max2);
    info(CL_DEVICE_IMAGE3D_MAX_HEIGHT, max3);
    auto query = reinterpret_cast<Query>(clGetExtensionFunctionAddressForPlatform(
        p, "clGetImageRequirementsInfoEXT"));
    CHECK(query);
    cl_int err{};
    auto c = clCreateContext(nullptr, 1, &dev, nullptr, nullptr, &err);
    CHECK(c && !err);
    const cl_image_format f{CL_RGBA, CL_UNSIGNED_INT8};
    cl_image_desc d{};
    unsigned rows = 0, failures = 0, changes = 0;
    auto compare = [&](const char *label, int64_t actual, int64_t before, int64_t after) {
        ++rows;
        changes += before != after;
        if (actual != (fixed ? after : before)) {
            ++failures;
            std::fprintf(stderr, "%s actual=%lld expected=%lld\n", label,
                (long long)actual, (long long)(fixed ? after : before));
        }
    };
    auto ask = [&](const char *label, cl_uint key, int64_t before, int64_t after) {
        size_t len = 0, words[2]{SIZE_MAX, SIZE_MAX};
        const size_t size = key == bytes ? sizeof(size_t) : sizeof(cl_uint);
        cl_int status = query(c, nullptr, CL_MEM_READ_WRITE, &f, &d, key, size, words, &len);
        CHECK(words[1] == SIZE_MAX);
        if (status) {
            CHECK(words[0] == SIZE_MAX);
            compare(label, status, before, after);
        } else {
            CHECK(len == size);
            cl_uint u{};
            std::memcpy(&u, words, sizeof u);
            compare(label, key == bytes ? words[0] : u, before, after);
        }
    };
    auto make = [&]() {
        auto img = clCreateImage(c, CL_MEM_READ_WRITE, &f, &d, nullptr, &err);
        if (!img || err) std::fprintf(stderr, "create type=%u levels=%u status=%d\n",
            d.image_type, d.num_mip_levels, err);
        CHECK(img && !err);
        return img;
    };
    auto buf = clCreateBuffer(c, CL_MEM_READ_WRITE, 3583, nullptr, &err);
    CHECK(buf && !err);
    d.buffer = buf;
    d.image_type = CL_MEM_OBJECT_IMAGE1D_BUFFER;
    d.image_width = SIZE_MAX;
    ask("1d capacity", width, 895, 895);
    d.image_width = 895;
    ask("1d fits", bytes, 3580, 3580);
    d.image_width = 896;
    ask("1d too wide", bytes, invalid, invalid);
    d.image_type = CL_MEM_OBJECT_IMAGE2D;
    d.image_width = 64;
    d.image_height = 7;
    d.image_row_pitch = 512;
    ask("fixed stride short", width, 127, invalid);
    ask("height ignores itself", height, 6, 6);
    ask("short bytes", bytes, invalid, invalid);
    d.image_width = 129;
    ask("row too short", height, 6, invalid);
    d.image_row_pitch = 0;
    ask("implicit stride", width, 127, pa == 16 ? 112 : 127);
    d.image_width = 63;
    ask("implicit alignment", height, 14, pa == 16 ? invalid : 14);
    d.image_width = 112;
    ask("aligned bytes", bytes, 3136, 3136);
    auto view = make();
    d.buffer = view;
    d.image_width = SIZE_MAX;
    d.image_height = 0;
    ask("view wildcard height", width, invalid, 112);
    d.image_width = 0;
    d.image_height = SIZE_MAX;
    ask("view wildcard width", height, invalid, 7);
    d.image_width = 113;
    ask("view mismatch", height, invalid, invalid);
    CHECK(!clReleaseMemObject(view));
    CHECK(!clReleaseMemObject(buf));

    for (bool array : {false, true}) {
        d = {};
        d.image_type = array ? CL_MEM_OBJECT_IMAGE2D_ARRAY : CL_MEM_OBJECT_IMAGE3D;
        d.image_width = 64;
        d.image_height = 7;
        if (array) d.image_array_size = 3;
        else d.image_depth = 3;
        d.image_row_pitch = 512;
        d.image_slice_pitch = 4096;
        ask("fixed slice", height, array ? max2 : max3, 8);
        ask("padded volume", bytes, 12288, 12288);
        d.image_slice_pitch = 4095;
        ask("partial row", height, array ? max2 : max3, invalid);
        d.image_slice_pitch = 2048;
        d.image_row_pitch = 0;
        ask("implicit slice", height, array ? max2 : max3, 8);
        ask("whole rows", width, array ? max2 : max3, 64);
        d.image_slice_pitch = 0;
        d.num_mip_levels = 3;
        const int64_t total = array ? 6720 : 5824;
        ask("mip volume", bytes, total, total);
    }
    d = {};
    d.image_type = CL_MEM_OBJECT_IMAGE2D;
    d.image_width = 64;
    d.image_height = 7;
    d.num_mip_levels = 3;
    ask("three levels", bytes, 2240, 2240);
    auto mip = make();
    size_t actual = 0;
    CHECK(!clGetMemObjectInfo(mip, CL_MEM_SIZE, sizeof actual, &actual, nullptr));
    compare("mip object", actual, 1792, 2240);
    CHECK(!clReleaseMemObject(mip));
    d.num_mip_levels = 8;
    ask("excess levels", bytes, invalid, invalid);
    CHECK(!clReleaseContext(c));
    std::printf("LIMITS provider=%s mode=%s rows=%u differences=%u failures=%u\n",
        name, argv[2], rows, changes, failures);
    CHECK(rows == 28 && changes == (pa == 16 ? 15u : 13u));
    return failures ? 1 : 0;
}
