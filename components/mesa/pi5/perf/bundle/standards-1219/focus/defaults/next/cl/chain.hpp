// SPDX-License-Identifier: MIT
// Include at file scope after the caller's fail-closed CHECK and REQUIRE macros.
#pragma once
#include <CL/cl.h>
#include <array>
#include <cstdio>

namespace clchain {
constexpr char source[] = R"CLC(
kernel void tagged(global uint *out, uint stamp) {
    uint i = (uint)get_global_id(0);
    out[4 + i] = (stamp << 24) | (i << 8) | ((i * 37u + stamp) & 255u);
}
)CLC";
constexpr size_t global = 64, local = 16;
constexpr cl_uint sentinel = 0xa5a5a5a5u;
using Source = std::array<cl_uint, 72>;
using Stage = std::array<cl_uint, 80>;
static_assert(sizeof(Source) == 288 && sizeof(Stage) == 320);

constexpr cl_uint poison(cl_uint stamp, unsigned j) {
    return 0x5a000000u | (stamp << 8) | j;
}
inline bool valid(const Stage &row, cl_uint stamp) {
    if (stamp < 1 || stamp > 10) return false;
    for (unsigned j = 0; j < row.size(); ++j) {
        const unsigned i = j - 8;
        const cl_uint x = j < 4 || j >= 76 ? poison(stamp, j) :
            i < global ? stamp * 16777216u + i * 256u + (37u * i + stamp) % 256u : sentinel;
        if (row[j] != x) return false;
    }
    return true;
}

struct Info {
    cl_context context;
    cl_command_queue queue;
    cl_command_type command;
    cl_int status;
};
constexpr cl_command_type commands[]{CL_COMMAND_NDRANGE_KERNEL, CL_COMMAND_WRITE_BUFFER,
                                     CL_COMMAND_COPY_BUFFER, CL_COMMAND_READ_BUFFER};
inline bool accepts(const Info &v, cl_context ctx, cl_command_queue a, cl_command_queue b, unsigned n) {
    return ctx && a && b && a != b && n < 4 && v.context == ctx && v.status == CL_COMPLETE &&
           v.queue == ((n == 0 || n == 3) ? a : b) && v.command == commands[n];
}

template<class T> T query(cl_event e, cl_event_info key) {
    T value{};
    size_t size{};
    CHECK(clGetEventInfo(e, key, sizeof value, &value, &size));
    REQUIRE(size == sizeof value);
    return value;
}

// The waiting thread owns both host arrays until every queued access completes.
// Errors must terminate the client immediately, without unwinding in-flight memory.
template<class Finished, class Readback>
void step(cl_context ctx, cl_command_queue a, cl_command_queue b, cl_kernel kernel,
          cl_mem output, cl_mem stage, cl_uint stamp, Finished finished, Readback readback) {
    Stage seed{}, row{};
    for (unsigned j = 0; j < seed.size(); ++j) seed[j] = poison(stamp, j);
    cl_event events[4]{};
    CHECK(clSetKernelArg(kernel, 1, sizeof stamp, &stamp));
    CHECK(clEnqueueNDRangeKernel(a, kernel, 1, nullptr, &global, &local, 0, nullptr, &events[0]));
    REQUIRE(events[0]);
    CHECK(clFlush(a));
    CHECK(clEnqueueWriteBuffer(b, stage, CL_FALSE, 0, sizeof seed, seed.data(), 0, nullptr, &events[1]));
    REQUIRE(events[1]);
    CHECK(clEnqueueCopyBuffer(b, output, stage, 0, 4 * sizeof(cl_uint), sizeof(Source), 2, events, &events[2]));
    REQUIRE(events[2]);
    CHECK(clFlush(b));
    CHECK(clEnqueueReadBuffer(a, stage, CL_FALSE, 0, sizeof row, row.data(), 1, &events[2], &events[3]));
    REQUIRE(events[3]);
    CHECK(clFlush(a));
    CHECK(clWaitForEvents(1, &events[2]));
    CHECK(clFinish(b));
    finished();
    CHECK(clWaitForEvents(1, &events[3]));
    CHECK(clFinish(a));
    readback();
    for (unsigned n = 0; n < 4; ++n) {
        for (unsigned j = 0; j < n; ++j) REQUIRE(events[n] != events[j]);
        const Info info{query<cl_context>(events[n], CL_EVENT_CONTEXT),
                        query<cl_command_queue>(events[n], CL_EVENT_COMMAND_QUEUE),
                        query<cl_command_type>(events[n], CL_EVENT_COMMAND_TYPE),
                        query<cl_int>(events[n], CL_EVENT_COMMAND_EXECUTION_STATUS)};
        REQUIRE(accepts(info, ctx, a, b, n));
    }
    for (auto e : events) CHECK(clReleaseEvent(e));
    REQUIRE(valid(row, stamp));
    REQUIRE(std::printf("CL31_WORDS stamp=%u", stamp) > 0);
    for (auto x : row) REQUIRE(std::printf(" %08x", unsigned(x)) == 9);
    REQUIRE(std::printf("\nCL31_ROW stamp=%u values=64 guards=16 events=4\n", stamp) > 0);
}
} // namespace clchain
