// SPDX-License-Identifier: MIT
// Private no-DRM Rusticl descriptor and migration comparison.
#define CL_TARGET_OPENCL_VERSION 300
#include <CL/cl.h>
#include <CL/cl_ext.h>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <initializer_list>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "REFUSED %d %s\n", __LINE__, #x); std::exit(2); } } while (false)
using Query = cl_int(CL_API_CALL *)(cl_context, const cl_mem_properties *, cl_mem_flags,
    const cl_image_format *, const cl_image_desc *, cl_uint, size_t, void *, size_t *);

int main(int argc, char **argv) {
    CHECK(argc == 3 && argv[1][0] == '/' && access("/dev/dri", F_OK) == -1 && errno == ENOENT);
    const bool fixed = std::strcmp(argv[2], "fixed") == 0;
    CHECK(fixed || std::strcmp(argv[2], "parent") == 0);
    cl_platform_id p{};
    cl_device_id dev{};
    cl_uint n{};
    CHECK(!clGetPlatformIDs(1, &p, &n) && n == 1);
    void *lib = dlopen(argv[1], RTLD_NOLOAD | RTLD_NOW);
    CHECK(lib && !clGetDeviceIDs(p, CL_DEVICE_TYPE_ALL, 1, &dev, &n) && n == 1);
    char name[512]{};
    CHECK(!clGetDeviceInfo(dev, CL_DEVICE_NAME, sizeof name, name, nullptr));
#ifdef V3D_SHIM
    CHECK(!std::strcmp(name, "V3D 7.1.10.2"));
#else
    CHECK(!std::strncmp(name, "llvmpipe", 8));
#endif
    auto query = reinterpret_cast<Query>(clGetExtensionFunctionAddressForPlatform(
        p, "clGetImageRequirementsInfoEXT"));
    auto migrate = reinterpret_cast<clEnqueueMigrateMemObjectEXT_fn>(
        clGetExtensionFunctionAddressForPlatform(p, "clEnqueueMigrateMemObjectEXT"));
    CHECK(query && migrate);
    cl_int err{};
    cl_context c = clCreateContext(nullptr, 1, &dev, nullptr, nullptr, &err);
    CHECK(c && !err);
    const cl_image_format f{CL_RGBA, CL_UNSIGNED_INT8};
    cl_image_desc d{};
    d.image_type = CL_MEM_OBJECT_IMAGE1D_ARRAY;
    d.image_width = 32;
    d.image_array_size = 3;
    auto info = [&](cl_mem image, cl_image_info key) {
        size_t v{}, len{};
        CHECK(!clGetImageInfo(image, key, sizeof v, &v, &len) && len == sizeof v);
        return v;
    };
    auto size = [&](size_t expected) {
        size_t bytes{}, len{};
        CHECK(!query(c, nullptr, CL_MEM_READ_WRITE, &f, &d, 0x12b2, sizeof bytes, &bytes, &len));
        CHECK(len == sizeof bytes && bytes == expected);
    };
    unsigned metadata = 0, different = 0, transfers = 0, rejected = 0;
    for (unsigned ignored : {0u, 1u, 3u, 5u}) {
        d.image_height = ignored;
        d.image_depth = ignored;
        size(384);
        auto image = clCreateImage(c, CL_MEM_READ_WRITE, &f, &d, nullptr, &err);
        CHECK(image && !err);
        CHECK(!info(image, CL_IMAGE_HEIGHT) && !info(image, CL_IMAGE_DEPTH));
        CHECK(info(image, CL_IMAGE_ARRAY_SIZE) == 3 && info(image, CL_IMAGE_ROW_PITCH) == 128);
        const size_t slice = info(image, CL_IMAGE_SLICE_PITCH);
        std::printf("ignored=%u slice=%zu\n", ignored, slice);
        CHECK(slice == (fixed || ignored < 2 ? 128u : 128u * ignored));
        different += slice != 128;
        ++metadata;
        CHECK(!clReleaseMemObject(image));
    }
    CHECK(different == (fixed ? 0u : 2u));
    // A real 2D height must still contribute to each layer's stride.
    d.image_type = CL_MEM_OBJECT_IMAGE2D_ARRAY;
    d.image_height = 5;
    d.image_depth = 0;
    size(1920);
    cl_mem control = clCreateImage(c, CL_MEM_READ_WRITE, &f, &d, nullptr, &err);
    CHECK(control && !err && info(control, CL_IMAGE_SLICE_PITCH) == 640);
    ++metadata;
    CHECK(!clReleaseMemObject(control));
#ifndef V3D_SHIM
    auto q = clCreateCommandQueueWithProperties(c, dev, nullptr, &err);
    CHECK(q && !err);
    d.image_type = CL_MEM_OBJECT_IMAGE1D_ARRAY;
    d.image_row_pitch = 128;
    d.image_slice_pitch = 256;
    for (bool ext : {false, true}) for (unsigned ignored : {0u, 3u}) {
        d.image_height = ignored;
        size(768);
        alignas(4096) std::array<unsigned char, 768> host{};
        host.fill(0xf1);
        auto image = clCreateImage(c, CL_MEM_USE_HOST_PTR | CL_MEM_READ_WRITE,
                                   &f, &d, host.data(), &err);
        if (!fixed && ignored == 3) {
            CHECK(!image && err == CL_INVALID_IMAGE_DESCRIPTOR);
            ++rejected;
            continue;
        }
        CHECK(image && !err && info(image, CL_IMAGE_SLICE_PITCH) == 256);
        std::array<unsigned char,384> payload{}, readback{};
        for (size_t j=0; j<payload.size(); ++j)
            payload[j] = static_cast<unsigned char>((j * 29 + ignored + ext) % 233);
        const size_t origin[]{0,0,0}, extent[]{32,3,1};
        CHECK(!clEnqueueWriteImage(q,image,CL_TRUE,origin,extent,128,128,
                                   payload.data(),0,nullptr,nullptr));
        cl_event event{};
        auto rc = ext ? migrate(q,1,&image,CL_MIGRATE_MEM_OBJECT_HOST,0,nullptr,&event)
                      : clEnqueueMigrateMemObjects(q,1,&image,CL_MIGRATE_MEM_OBJECT_HOST,0,nullptr,&event);
        CHECK(!rc && event && !clWaitForEvents(1,&event));
        cl_command_type kind{};
        CHECK(!clGetEventInfo(event, CL_EVENT_COMMAND_TYPE, sizeof kind, &kind, nullptr));
        CHECK(kind == cl_command_type(ext ? CL_COMMAND_MIGRATE_MEM_OBJECT_EXT : CL_COMMAND_MIGRATE_MEM_OBJECTS));
        CHECK(!clReleaseEvent(event));
        // Implementation-specific shadow check before API readback.
        for (size_t j=0; j<host.size(); ++j) {
            const auto expected = j%256 < 128 ? payload[j/256*128+j%256] : 0xf1;
            CHECK(host[j] == expected);
        }
        CHECK(!clEnqueueReadImage(q,image,CL_TRUE,origin,extent,128,128,
                                  readback.data(),0,nullptr,nullptr));
        CHECK(payload == readback);
        CHECK(!clReleaseMemObject(image));
        ++transfers;
    }
    CHECK(transfers == (fixed ? 4u : 2u) && rejected == (fixed ? 0u : 2u));
    CHECK(!clFinish(q) && !clReleaseCommandQueue(q));
#endif
    CHECK(!clReleaseContext(c) && !dlclose(lib));
    std::printf("AXES mode=%s metadata=%u different=%u transfers=%u rejected=%u\n",
                argv[2], metadata, different, transfers, rejected);
}
