// SPDX-License-Identifier: MIT
#define CL_TARGET_OPENCL_VERSION 300
#include <CL/cl.h>
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <unistd.h>

using Query = cl_int(CL_API_CALL *)(cl_context, const cl_mem_properties *, cl_mem_flags,
    const cl_image_format *, const cl_image_desc *, cl_uint, size_t, void *, size_t *);
constexpr cl_uint row = 0x1290, base = 0x1292, bytes = 0x12b2, width = 0x12b3,
                  height = 0x12b4, depth = 0x12b5, layers = 0x12b6;
static int checks;
#define CHECK(expr) do { ++checks; if (!(expr)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (false)
#define OK(expr) CHECK((expr) == CL_SUCCESS)

int main(int argc, char **argv) {
    CHECK(argc == 3 && access("/dev/dri", F_OK) == -1 && errno == ENOENT);
    cl_platform_id platform{};
    cl_device_id device{};
    cl_uint n{};
    OK(clGetPlatformIDs(1, &platform, &n));
    CHECK(n == 1 && dlopen(argv[1], RTLD_NOLOAD | RTLD_NOW));
    OK(clGetDeviceIDs(platform, CL_DEVICE_TYPE_ALL, 1, &device, &n));
    CHECK(n == 1);
    auto info = [&](cl_device_info key, auto &v) {
        OK(clGetDeviceInfo(device, key, sizeof v, &v, nullptr));
    };
    char name[512]{}, extensions[16384]{};
    info(CL_DEVICE_NAME, name);
#ifdef V3D_SHIM
    CHECK(std::strcmp(name, "V3D 7.1.10.2") == 0);
#else
    CHECK(std::strncmp(name, "llvmpipe", 8) == 0);
#endif
    info(CL_DEVICE_EXTENSIONS, extensions);
    bool advertised = std::strstr(extensions, "cl_ext_image_requirements_info") != nullptr;
    auto query = reinterpret_cast<Query>(clGetExtensionFunctionAddressForPlatform(
        platform, "clGetImageRequirementsInfoEXT"));
    if (std::strcmp(argv[2], "absent") == 0) {
        CHECK(!query && !advertised);
        std::puts("baseline extension and function absent");
        return 0;
    }
    CHECK(query && advertised && std::strcmp(argv[2], "present") == 0);
    cl_name_version versions[256]{};
    info(CL_DEVICE_EXTENSIONS_WITH_VERSION, versions);
    int found = 0;
    for (auto &v : versions)
        if (!std::strcmp(v.name, "cl_ext_image_requirements_info")) {
            CHECK(v.version == CL_MAKE_VERSION(0, 5, 0));
            ++found;
        }
    CHECK(found == 1);
    cl_int err{};
    cl_context c = clCreateContext(nullptr, 1, &device, nullptr, nullptr, &err);
    OK(err);
    const cl_mem_properties empty[]{0}, invalid[]{1234, 0, 0};
    auto ask = [&](cl_uint p, const cl_image_format *fmt, const cl_image_desc *d, cl_mem_flags flags = 0) {
        size_t result_size{}, expected = p >= width ? sizeof(cl_uint) : sizeof(size_t);
        OK(query(c, nullptr, flags, fmt, d, p, 0, nullptr, &result_size));
        CHECK(result_size == expected);
        size_t data[2]{~size_t{}, ~size_t{}};
        CHECK(query(c, empty, flags, fmt, d, p, expected - 1, data, nullptr) == CL_INVALID_VALUE);
        CHECK(data[0] == ~size_t{} && data[1] == ~size_t{});
        result_size = 0;
        OK(query(c, empty, flags, fmt, d, p, sizeof data, data, &result_size));
        CHECK(result_size == expected && data[1] == ~size_t{});
        if (p >= width) {
            cl_uint u{};
            std::memcpy(&u, data, sizeof u);
            for (size_t i = sizeof u; i < sizeof(size_t); ++i)
                CHECK(reinterpret_cast<unsigned char *>(data)[i] == 255);
            return size_t(u);
        }
        return data[0];
    };
    size_t max2{}, max3{}, maxbuf{}, maxarr{};
    cl_uint pa{}, ba{};
    info(CL_DEVICE_IMAGE2D_MAX_WIDTH, max2);
    info(CL_DEVICE_IMAGE3D_MAX_WIDTH, max3);
    info(CL_DEVICE_IMAGE_MAX_BUFFER_SIZE, maxbuf);
    info(CL_DEVICE_IMAGE_MAX_ARRAY_SIZE, maxarr);
    info(CL_DEVICE_IMAGE_PITCH_ALIGNMENT, pa);
    info(CL_DEVICE_IMAGE_BASE_ADDRESS_ALIGNMENT, ba);
    CHECK(ask(width, nullptr, nullptr) == std::min({max2, max3, maxbuf}));
    CHECK(ask(height, nullptr, nullptr) == std::min(max2, max3));
    CHECK(ask(depth, nullptr, nullptr) == max3);
    CHECK(ask(layers, nullptr, nullptr) == maxarr);
    cl_image_desc d{};
    d.image_type = CL_MEM_OBJECT_IMAGE2D;
    d.image_width = 64;
    d.image_height = 7;
    cl_image_format f{CL_RGBA, CL_UNSIGNED_INT8}, bad{CL_INTENSITY, CL_UNORM_SHORT_555};
    CHECK(query(nullptr, nullptr, 0, &f, &d, row, 0, nullptr, nullptr) == CL_INVALID_CONTEXT);
    CHECK(query(c, invalid, 0, &f, &d, row, 0, nullptr, nullptr) == CL_INVALID_PROPERTY);
    CHECK(query(c, nullptr, ~cl_mem_flags{}, &f, &d, row, 0, nullptr, nullptr) == CL_INVALID_VALUE);
    auto reject = [&](cl_uint p, const cl_image_format *fmt, const cl_image_desc *desc, cl_int error) {
        CHECK(query(c, nullptr, 0, fmt, desc, p, 0, nullptr, nullptr) == error);
    };
    reject(bytes, nullptr, &d, CL_INVALID_VALUE);
    reject(bytes, &f, nullptr, CL_INVALID_VALUE);
    reject(row, &bad, &d, CL_INVALID_IMAGE_FORMAT_DESCRIPTOR);
    reject(0x1291, &f, &d, CL_INVALID_VALUE);
    reject(depth, &f, &d, CL_INVALID_IMAGE_DESCRIPTOR);
    reject(layers, &f, &d, CL_INVALID_IMAGE_DESCRIPTOR);
    d.image_width = 0;
    reject(row, &f, &d, CL_INVALID_IMAGE_DESCRIPTOR);
    d.image_width = SIZE_MAX;
    CHECK(ask(width, &f, &d) == max2);
    d.image_width = 64;
    d.image_row_pitch = SIZE_MAX - 3;
    reject(bytes, &f, &d, CL_INVALID_IMAGE_DESCRIPTOR);
    d.image_row_pitch = 252;
    reject(bytes, &f, &d, CL_INVALID_IMAGE_DESCRIPTOR);
    d.image_row_pitch = 0;
    d.num_samples = 4;
    reject(row, &f, &d, CL_INVALID_IMAGE_DESCRIPTOR);
    d.num_samples = 0;
    d.image_type = CL_MEM_OBJECT_BUFFER;
    reject(width, nullptr, &d, CL_INVALID_IMAGE_DESCRIPTOR);
    d.image_type = 0;
    CHECK(ask(depth, nullptr, &d) == max3);
    unsigned created = 0;
    for (auto format : {cl_image_format{CL_R, CL_UNSIGNED_INT8}, f, cl_image_format{CL_RGBA, CL_FLOAT}}) {
        const size_t pixel = format.image_channel_order == CL_R ? 1 : format.image_channel_data_type == CL_FLOAT ? 16 : 4;
        for (auto t : {CL_MEM_OBJECT_IMAGE1D, CL_MEM_OBJECT_IMAGE1D_BUFFER, CL_MEM_OBJECT_IMAGE1D_ARRAY,
                       CL_MEM_OBJECT_IMAGE2D, CL_MEM_OBJECT_IMAGE2D_ARRAY, CL_MEM_OBJECT_IMAGE3D}) {
            cl_image_desc desc{};
            desc.image_type = t;
            desc.image_width = 64;
            bool array = t == CL_MEM_OBJECT_IMAGE1D_ARRAY || t == CL_MEM_OBJECT_IMAGE2D_ARRAY;
            bool volume = t == CL_MEM_OBJECT_IMAGE3D;
            bool tall = t == CL_MEM_OBJECT_IMAGE2D || t == CL_MEM_OBJECT_IMAGE2D_ARRAY || volume;
            if (tall) desc.image_height = 7;
            if (array) desc.image_array_size = 3;
            if (volume) desc.image_depth = 3;
            CHECK(ask(width, &format, &desc) == (volume ? max3 : t == CL_MEM_OBJECT_IMAGE1D_BUFFER ? maxbuf : max2));
            if (tall) CHECK(ask(height, &format, &desc) == (volume ? max3 : max2));
            else reject(height, &format, &desc, CL_INVALID_IMAGE_DESCRIPTOR);
            if (array) CHECK(ask(layers, &format, &desc) == maxarr);
            if (volume) CHECK(ask(depth, &format, &desc) == max3);
            for (auto flag : {CL_MEM_READ_WRITE, CL_MEM_READ_ONLY, CL_MEM_WRITE_ONLY, CL_MEM_KERNEL_READ_AND_WRITE}) {
                size_t align = ask(row, &format, &desc, flag), start = ask(base, &format, &desc, flag);
                CHECK(align && !(align & (align - 1)) && start && !(start & (start - 1)));
                CHECK(align >= pixel * pa && start >= pixel * ba);
                CHECK(ask(row, nullptr, nullptr) % align == 0 && ask(base, nullptr, nullptr) % start == 0);
                CHECK(ask(bytes, &format, &desc, flag) == pixel * 64 * (tall ? 7 : 1) * (array || volume ? 3 : 1));
            }
            if (t == CL_MEM_OBJECT_IMAGE1D_BUFFER || (t == CL_MEM_OBJECT_IMAGE2D && pa && ba)) {
                const auto sz = ask(bytes, &format, &desc);
                cl_mem buf = clCreateBuffer(c, CL_MEM_READ_WRITE, sz, nullptr, &err);
                OK(err);
                desc.buffer = buf;
                cl_mem img = clCreateImage(c, CL_MEM_READ_WRITE, &format, &desc, nullptr, &err);
                OK(err);
                size_t actual{};
                OK(clGetMemObjectInfo(img, CL_MEM_SIZE, sizeof actual, &actual, nullptr));
                CHECK(actual == sz);
                OK(clReleaseMemObject(img));
                OK(clReleaseMemObject(buf));
                ++created;
                desc.buffer = nullptr;
            }
            if (tall) {
                desc.image_row_pitch = 128 * pixel;
                if (array || volume) desc.image_slice_pitch = 8 * desc.image_row_pitch;
                CHECK(ask(bytes, &format, &desc) == desc.image_row_pitch * (array || volume ? 24 : 7));
            }
        }
    }
    d.image_type = CL_MEM_OBJECT_IMAGE2D;
    d.image_width = 64;
    d.image_height = 7;
    d.num_mip_levels = 3;
    CHECK(ask(bytes, &f, &d) == (64 * 7 + 32 * 3 + 16) * 4);
    CHECK(ask(row, &f, &d) != 0);
    d.num_mip_levels = 8;
    reject(row, &f, &d, CL_INVALID_IMAGE_DESCRIPTOR);
    d.num_mip_levels = 0;
    CHECK(pa && ba);
#ifdef V3D_SHIM
    CHECK(pa == 16 && ba == 64);
    CHECK(ask(row, &f, &d) == 64 && ask(base, &f, &d) == 256);
#endif
    d.image_row_pitch = 512;
    const size_t needed = ask(bytes, &f, &d);
    CHECK(needed == 3584);
    CHECK(ask(width, &f, &d) == 128);
    alignas(4096) unsigned char storage[8192]{};
    const size_t alignment = ask(base, &f, &d);
    CHECK(alignment >= 4 && alignment <= 4096);
    const int scenarios = std::getenv("TEST_BUFFER_ONLY") ? 2 : 4;
    for (int scenario = 0; scenario != scenarios; ++scenario) {
        const bool small = scenario == 1;
        const bool host = scenario >= 2;
        cl_mem buf = clCreateBuffer(c, CL_MEM_READ_WRITE | (host ? CL_MEM_USE_HOST_PTR : 0),
            needed - small, host ? storage + (scenario == 3) : nullptr, &err);
        if (err) std::fprintf(stderr,"create-buffer scenario=%d err=%d\n",scenario,err);
        OK(err);
        d.buffer = buf;
        if (small) reject(bytes, &f, &d, CL_INVALID_IMAGE_DESCRIPTOR);
        else if (scenario != 3) {
            CHECK(ask(bytes, &f, &d) == needed);
            CHECK(ask(height, &f, &d) == 7);
            CHECK(ask(width, &f, &d) == 128);
        }
        cl_mem img = clCreateImage(c, CL_MEM_READ_WRITE, &f, &d, nullptr, &err);
        if (small || scenario == 3) {
            CHECK(!img && err == (small ? CL_INVALID_IMAGE_DESCRIPTOR : CL_INVALID_IMAGE_FORMAT_DESCRIPTOR));
        } else {
            OK(err);
            size_t actual{}, pitch{};
            OK(clGetMemObjectInfo(img, CL_MEM_SIZE, sizeof actual, &actual, nullptr));
            OK(clGetImageInfo(img, CL_IMAGE_ROW_PITCH, sizeof pitch, &pitch, nullptr));
            CHECK(actual == needed && pitch == 512);
            OK(clReleaseMemObject(img));
            ++created;
        }
        d.buffer = nullptr;
        OK(clReleaseMemObject(buf));
    }
    OK(clReleaseContext(c));
    CHECK(created == unsigned(scenarios == 2 ? 7 : 8));
    std::printf("IMAGE provider=%s checks=%d formats=3 types=6 allocations=%u pitch=%u base=%u\n", name, checks, created, pa, ba);
}
