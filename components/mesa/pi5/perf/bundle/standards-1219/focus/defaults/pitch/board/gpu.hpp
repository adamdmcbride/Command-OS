// SPDX-License-Identifier: MIT
#pragma once
#include "ref.hpp"
#include <CL/cl.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>

namespace pitch {
namespace detail {
constexpr char source[] = R"CLC(
__kernel void transfer(read_only image1d_array_t src, write_only image1d_array_t dst,
                       __global uint4 *result) {
    const sampler_t nearest = CLK_NORMALIZED_COORDS_FALSE | CLK_ADDRESS_NONE | CLK_FILTER_NEAREST;
    int i = (int)get_global_id(0);
    int2 location = (int2)(1 + i % 4, 1 + i / 4);
    uint4 rgba = read_imageui(src, nearest, location);
    result[4 + i] = rgba;
    write_imageui(dst, location, (uint4)(255u) - rgba);
}
)CLC";

inline bool ok(cl_int status, int line) {
    if (status == CL_SUCCESS) return true;
    std::fprintf(stderr, "PITCH_FAIL line=%d cl=%d\n", line, int(status));
    return false;
}

struct Objects {
    cl_mem src{}, dst{}, result{};
    cl_event dispatched{};
    Objects() = default;
    Objects(const Objects &) = delete;
    Objects &operator=(const Objects &) = delete;
    bool close() {
        bool success = true;
        if (dispatched) success &= ok(clReleaseEvent(dispatched), __LINE__);
        if (result) success &= ok(clReleaseMemObject(result), __LINE__);
        if (dst) success &= ok(clReleaseMemObject(dst), __LINE__);
        if (src) success &= ok(clReleaseMemObject(src), __LINE__);
        dispatched = nullptr;
        src = dst = result = nullptr;
        return success;
    }
    ~Objects() { close(); }
};
} // namespace detail

class Probe {
    cl_context context_{};
    cl_device_id device_{};
    cl_kernel kernel_{};

public:
    Probe() = default;
    Probe(const Probe &) = delete;
    Probe &operator=(const Probe &) = delete;
    ~Probe() { close(); }

    bool prepare(cl_context context, cl_device_id device) {
        if (!context || !device || kernel_) return false;
        const char *source = detail::source;
        cl_int rc{};
        cl_program p = clCreateProgramWithSource(context, 1, &source, nullptr, &rc);
        if (!detail::ok(rc, __LINE__) || !p) return false;
        bool success = detail::ok(clBuildProgram(p, 1, &device, "-cl-std=CL1.2",
                                                 nullptr, nullptr), __LINE__);
        if (success) {
            kernel_ = clCreateKernel(p, "transfer", &rc);
            success = detail::ok(rc, __LINE__) && kernel_;
        }
        success &= detail::ok(clReleaseProgram(p), __LINE__);
        context_ = context;
        device_ = device;
        return success;
    }

    bool close() {
        bool success = !kernel_ || detail::ok(clReleaseKernel(kernel_), __LINE__);
        kernel_ = nullptr;
        context_ = nullptr;
        device_ = nullptr;
        return success;
    }

    bool step(cl_command_queue queue, unsigned stamp, unsigned *words,
              void (*after_finish)(unsigned) = nullptr) {
        if (!kernel_ || !queue || !words || stamp < 1 || stamp > 10) return false;
        cl_command_queue_properties flags{};
        cl_context context{};
        cl_device_id device{};
        auto query = [&](cl_command_queue_info key, auto &value) {
            size_t size{};
            return detail::ok(clGetCommandQueueInfo(queue, key, sizeof value, &value, &size),
                              __LINE__) && size == sizeof value;
        };
        if (!query(CL_QUEUE_CONTEXT, context) || context != context_ ||
            !query(CL_QUEUE_DEVICE, device) || device != device_ ||
            !query(CL_QUEUE_PROPERTIES, flags) || (flags & CL_QUEUE_OUT_OF_ORDER_EXEC_MODE_ENABLE))
            return false;

        // The host guards include the bytes between consecutive layers.
        // The source and destination also have one untouched pixel on each
        // side of the transfer and two untouched outer layers.
        constexpr size_t origin[] = {1, 1, 0}, region[] = {4, 3, 1};
        struct Strides { size_t row, slice, effective; };
        constexpr Strides layouts[] = {{16,32,32}, {0,64,64}, {32,96,96},
                                       {32,0,32}, {0,0,16}};
        const auto in = layouts[(stamp - 1) % 5], out = layouts[(stamp + 1) % 5];
        alignas(128) std::array<cl_uchar, 384> upload{}, download{}, expected{};
        alignas(128) std::array<cl_uchar, 120> blank{};
        upload.fill(0xfd);
        blank.fill(0xfc);
        download.fill(0xfe);
        expected.fill(0xfe);
        for (unsigned layer = 0; layer < 3; ++layer) {
            for (unsigned b = 0; b < 16; ++b) {
                const unsigned value = 16u * (stamp + layer) + b + 1;
                upload[32 + in.effective * layer + b] = cl_uchar(value);
                expected[32 + out.effective * layer + b] = cl_uchar(255u - value);
            }
        }
        const auto input_copy = upload;
        std::array<cl_uint, 80> seed{};
        for (unsigned i = 0; i < seed.size(); ++i)
            seed[i] = 0xa5000000u + 256u * stamp + i;
        cl_image_desc desc{};
        desc.image_type = CL_MEM_OBJECT_IMAGE1D_ARRAY;
        desc.image_width = 6;
        desc.image_array_size = 5;
        const cl_image_format fmt{CL_RGBA, CL_UNSIGNED_INT8};
        detail::Objects obj;
        cl_int rc{};
        obj.src = clCreateImage(context_, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR,
                                &fmt, &desc, blank.data(), &rc);
        if (!detail::ok(rc, __LINE__) || !obj.src) return false;
        obj.dst = clCreateImage(context_, CL_MEM_WRITE_ONLY | CL_MEM_COPY_HOST_PTR,
                                &fmt, &desc, blank.data(), &rc);
        if (!detail::ok(rc, __LINE__) || !obj.dst) return false;
        obj.result = clCreateBuffer(context_, CL_MEM_WRITE_ONLY | CL_MEM_COPY_HOST_PTR,
                                    sizeof seed, seed.data(), &rc);
        if (!detail::ok(rc, __LINE__) || !obj.result) return false;
        if (!detail::ok(clEnqueueWriteImage(queue, obj.src, CL_TRUE, origin, region,
                                            in.row, in.slice, upload.data() + 32,
                                            0, nullptr, nullptr), __LINE__) ||
            upload != input_copy) return false;
        const cl_mem args[] = {obj.src, obj.dst, obj.result};
        for (cl_uint i = 0; i < 3; ++i)
            if (!detail::ok(clSetKernelArg(kernel_, i, sizeof(cl_mem), &args[i]), __LINE__))
                return false;
        const size_t count = 12;
        if (!detail::ok(clEnqueueNDRangeKernel(queue, kernel_, 1, nullptr, &count, nullptr,
                                               0, nullptr, &obj.dispatched), __LINE__) ||
            !detail::ok(clFinish(queue), __LINE__)) return false;
        if (after_finish) after_finish(stamp);
        cl_command_type type{};
        cl_int status = CL_QUEUED;
        if (!obj.dispatched ||
            !detail::ok(clGetEventInfo(obj.dispatched, CL_EVENT_COMMAND_TYPE, sizeof type,
                                       &type, nullptr), __LINE__) || type != CL_COMMAND_NDRANGE_KERNEL ||
            !detail::ok(clGetEventInfo(obj.dispatched, CL_EVENT_COMMAND_EXECUTION_STATUS,
                                       sizeof status, &status, nullptr), __LINE__) ||
            status != CL_COMPLETE) return false;
        std::array<cl_uint, 80> actual{};
        if (!detail::ok(clEnqueueReadBuffer(queue, obj.result, CL_TRUE, 0, sizeof actual,
                                             actual.data(), 0, nullptr, nullptr), __LINE__) ||
            !detail::ok(clEnqueueReadImage(queue, obj.dst, CL_TRUE, origin, region,
                                           out.row, out.slice, download.data() + 32,
                                           0, nullptr, nullptr), __LINE__)) return false;
        unsigned truth[80];
        reference(stamp, truth);
        if (!std::equal(actual.begin(), actual.end(), truth) || download != expected) {
            std::fprintf(stderr, "PITCH_MISMATCH stamp=%u buffer=%d image=%d\n", stamp,
                         int(!std::equal(actual.begin(), actual.end(), truth)), int(download != expected));
            return false;
        }
        // A single layer has no inter-layer stride. Check source and destination
        // independently, including pixels outside the transfer region.
        for (unsigned layer = 0; layer < 5; ++layer) {
            const size_t at[] = {0, layer, 0}, single[] = {6, 1, 1};
            for (cl_mem img : {obj.src, obj.dst}) {
                alignas(16) std::array<cl_uchar, 24> row{};
                if (!detail::ok(clEnqueueReadImage(queue, img, CL_TRUE, at, single,
                                                   0, 0, row.data(), 0, nullptr, nullptr),
                                __LINE__)) return false;
                for (unsigned b = 0; b < row.size(); ++b) {
                    unsigned want = 0xfc;
                    if (layer >= 1 && layer <= 3 && b >= 4 && b < 20) {
                        want = truth[16 * layer + b - 4];
                        if (img == obj.dst) want = 255u - want;
                    }
                    if (row[b] != want) {
                        std::fprintf(stderr, "PITCH_LAYER stamp=%u dst=%d layer=%u byte=%u\n",
                                     stamp, int(img == obj.dst), layer, b);
                        return false;
                    }
                }
            }
        }
        if (!obj.close()) return false;
        std::copy(actual.begin(), actual.end(), words);
        return true;
    }
};

inline bool run(cl_context context, cl_command_queue queue, cl_device_id device,
                unsigned stamp, unsigned *words, void (*after_finish)(unsigned) = nullptr) {
    Probe p;
    return p.prepare(context, device) &&
           p.step(queue, stamp, words, after_finish) && p.close();
}
} // namespace pitch
