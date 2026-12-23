// SPDX-License-Identifier: MIT
// Rusticl lifetime test in a single-device isolated ICD, without DRM nodes.
#define CL_TARGET_OPENCL_VERSION 300
#include <CL/cl.h>
#include <CL/cl_ext.h>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "REFUSE %d %s\n", __LINE__, #x); std::_Exit(1); } } while (0)

struct Watch {
    std::atomic<cl_event> live{nullptr};
    std::atomic<unsigned> released{0}, reentered{0}, callbacks{0};
    std::atomic<unsigned> at_callback{0};
    cl_int expected{};
    struct Object { Watch *owner; cl_mem handle; unsigned bit; } objects[3]{};
};

static cl_int status(cl_event event) {
    cl_int result{};
    CHECK(clGetEventInfo(event, CL_EVENT_COMMAND_EXECUTION_STATUS,
                         sizeof result, &result, nullptr) == CL_SUCCESS);
    return result;
}

static void CL_CALLBACK destroyed(cl_mem mem, void *p) {
    auto &obj = *static_cast<Watch::Object *>(p);
    CHECK(mem == obj.handle);
    auto &w = *obj.owner;
    // Query only while the application still owns an event reference.
    // A failed event must not hold its mutex while deleting the objects.
    if (auto event = w.live.load()) {
        const cl_int during_cleanup = w.expected < 0 ? w.expected : CL_RUNNING;
        CHECK(status(event) == during_cleanup);
        ++w.reentered;
    }
    CHECK(!(w.released.fetch_or(obj.bit) & obj.bit));
}

static void CL_CALLBACK completed(cl_event event, cl_int result, void *p) {
    auto &w = *static_cast<Watch *>(p);
    CHECK(event == w.live.load() && result == w.expected && status(event) == result);
    w.at_callback.store(w.released.load());
    ++w.callbacks;
}

static void await_value(const std::atomic<unsigned> &v, unsigned expected) {
    for (int i = 0; i < 2500 && v.load() != expected; ++i)
        usleep(1000);
    CHECK(v.load() == expected);
}

int main(int argc, char **argv) {
    alarm(30);
    CHECK(argc == 3 && argv[1][0] == '/');
    const bool fixed = !std::strcmp(argv[2], "fixed");
    CHECK(fixed || !std::strcmp(argv[2], "parent"));
    struct stat st{};
    CHECK(lstat("/dev/dri", &st) == -1 && errno == ENOENT);
    cl_platform_id platform{};
    cl_device_id device{};
    cl_uint count{};
    CHECK(!clGetPlatformIDs(1, &platform, &count) && count == 1);
    void *driver = dlopen(argv[1], RTLD_NOLOAD | RTLD_NOW);
    CHECK(driver);
    char name[512]{};
    CHECK(!clGetPlatformInfo(platform, CL_PLATFORM_NAME, sizeof name, name, nullptr));
    CHECK(!std::strcmp(name, "rusticl"));
    CHECK(!clGetDeviceIDs(platform, CL_DEVICE_TYPE_ALL, 1, &device, &count) && count == 1);
    CHECK(!clGetDeviceInfo(device, CL_DEVICE_NAME, sizeof name, name, nullptr));
#ifdef V3D_SHIM
    CHECK(!std::strcmp(name, "V3D 7.1.10.2"));
    constexpr cl_int submitted = CL_OUT_OF_RESOURCES;
#else
    CHECK(!std::strncmp(name, "llvmpipe", 8));
    constexpr cl_int submitted = CL_COMPLETE;
#endif
    auto ext = reinterpret_cast<clEnqueueMigrateMemObjectEXT_fn>(
        clGetExtensionFunctionAddressForPlatform(platform, "clEnqueueMigrateMemObjectEXT"));
    CHECK(ext);
    cl_int err{};
    auto c = clCreateContext(nullptr, 1, &device, nullptr, nullptr, &err);
    CHECK(c && !err);
    static Watch watches[18];
    unsigned n = 0, held = 0, reentries = 0;
    // Each mode gets a fresh queue. An in-order queue may propagate an earlier error.
    for (unsigned mode = 0; mode < 6; ++mode) {
        const bool core = mode >= 2;
        const cl_mem_migration_flags flags = core ? mode-2 : mode;
        for (unsigned phase = 0; phase < 3; ++phase) {
            Watch &w = watches[n++];
            w.expected = phase == 2 ? submitted : -81;
            auto q = clCreateCommandQueueWithProperties(c, device, nullptr, &err);
            CHECK(q && !err);
            auto gate = clCreateUserEvent(c, &err);
            CHECK(gate && !err);
            auto b = clCreateBuffer(c, CL_MEM_READ_WRITE, 8192, nullptr, &err);
            CHECK(b && !err);
            const cl_buffer_region region{4096, 1024};
            auto sub = clCreateSubBuffer(b, 0, CL_BUFFER_CREATE_TYPE_REGION, &region, &err);
            CHECK(sub && !err);
            const cl_image_format format{CL_RGBA, CL_UNORM_INT8};
            cl_image_desc desc{};
            desc.image_type = CL_MEM_OBJECT_IMAGE2D;
            desc.image_width = 31;
            desc.image_height = 2;
            auto img = clCreateImage(c, CL_MEM_READ_WRITE, &format, &desc, nullptr, &err);
            CHECK(img && !err);
            const cl_mem objects[]{b, sub, img, sub};
            for (unsigned j = 0; j < 3; ++j) {
                w.objects[j] = {&w, objects[j], 1u << j};
                CHECK(!clSetMemObjectDestructorCallback(objects[j], destroyed, &w.objects[j]));
            }
            if (phase == 0) CHECK(!clSetUserEventStatus(gate, -81));
            cl_event event{};
            const auto rc = core
                ? clEnqueueMigrateMemObjects(q, 4, objects, flags, 1, &gate, &event)
                : ext(q, 4, objects, flags, 1, &gate, &event);
            CHECK(!rc && event);
            w.live.store(event);
            cl_command_type command{};
            CHECK(!clGetEventInfo(event, CL_EVENT_COMMAND_TYPE, sizeof command, &command, nullptr));
            CHECK(command == cl_command_type(core ? CL_COMMAND_MIGRATE_MEM_OBJECTS :
                                            CL_COMMAND_MIGRATE_MEM_OBJECT_EXT));
            CHECK(!clSetEventCallback(event, CL_COMPLETE, completed, &w));
            for (unsigned j = 0; j < 3; ++j) CHECK(!clReleaseMemObject(objects[j]));
            CHECK(!w.released.load());
            CHECK(!clFlush(q));
            if (phase != 0) {
                CHECK(status(event) > 0 && !w.released.load());
                CHECK(!clSetUserEventStatus(gate, phase == 1 ? -81 : CL_COMPLETE));
            }
            CHECK(clWaitForEvents(1, &event) == (w.expected < 0
                  ? CL_EXEC_STATUS_ERROR_FOR_EVENTS_IN_WAIT_LIST : CL_SUCCESS));
            // A waiter can wake before callbacks run. Use the callback snapshot.
            await_value(w.callbacks, 1);
            CHECK(status(event) == w.expected);
            const bool retained = !fixed && w.expected < 0;
            const unsigned mask = retained ? 0u : 7u;
            std::printf("LIFETIME mode=%u phase=%u status=%d mask=%u queries=%u\n",
                        mode, phase, w.expected, w.at_callback.load(), w.reentered.load());
            std::fflush(stdout);
            CHECK(w.at_callback.load() == mask && w.released.load() == mask);
            CHECK(w.reentered.load() == (retained ? 0u : 3u));
            held += retained ? 3u : 0u;
            reentries += w.reentered.load();
            w.live.store(nullptr);
            CHECK(!clReleaseEvent(event));
            CHECK(!clReleaseEvent(gate));
            CHECK(!clReleaseCommandQueue(q));
            await_value(w.released, 7);
            CHECK(w.callbacks.load() == 1);
        }
    }
    CHECK(!clReleaseContext(c));
    CHECK(!dlclose(driver));
    std::printf("LIFETIME_OK events=%u objects=%u held=%u queries=%u\n", n, 3*n, held, reentries);
}
