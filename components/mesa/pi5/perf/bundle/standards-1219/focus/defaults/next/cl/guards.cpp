// SPDX-License-Identifier: MIT
// Header-only validation tests. No OpenCL API calls.
#define CL_TARGET_OPENCL_VERSION 300
#include <cstdlib>
#define REQUIRE(expr) do { if (!(expr)) std::abort(); } while (0)
#define CHECK(expr) REQUIRE((expr) == CL_SUCCESS)
#include "chain.hpp"

int main() {
    using namespace clchain;
    Stage row{};
    for (unsigned stamp = 1; stamp <= 10; ++stamp) {
        REQUIRE(!valid(row, stamp));
        for (unsigned j = 0; j < 80; ++j) {
            if (j < 4 || j >= 76) row[j] = 0x5a000000u + stamp * 256 + j;
            else if (j < 8 || j >= 72) row[j] = 0xa5a5a5a5u;
            else {
                const unsigned i = j - 8;
                row[j] = (stamp << 24) | (i << 8) | ((37 * i + stamp) & 255);
            }
        }
        REQUIRE(valid(row, stamp));
        for (auto &word : row) {
            word ^= 1;
            REQUIRE(!valid(row, stamp));
            word ^= 1;
        }
    }
    REQUIRE(!valid(row, 0) && !valid(row, 11));
    int tokens[3]{};
    const auto ctx = reinterpret_cast<cl_context>(&tokens[0]);
    const auto a = reinterpret_cast<cl_command_queue>(&tokens[1]);
    const auto b = reinterpret_cast<cl_command_queue>(&tokens[2]);
    constexpr cl_command_type expected[]{CL_COMMAND_NDRANGE_KERNEL, CL_COMMAND_WRITE_BUFFER,
                                         CL_COMMAND_COPY_BUFFER, CL_COMMAND_READ_BUFFER};
    for (unsigned i = 0; i < 4; ++i) {
        const auto q = i == 1 || i == 2 ? b : a;
        const Info v{ctx, q, expected[i], CL_COMPLETE};
        REQUIRE(accepts(v, ctx, a, b, i));
        REQUIRE(!accepts(v, ctx, b, a, i));
        REQUIRE(!accepts(v, ctx, q, q, i));
        REQUIRE(!accepts(v, ctx, a, b, 4));
        REQUIRE(!accepts({nullptr, q, expected[i], CL_COMPLETE}, ctx, a, b, i));
        REQUIRE(!accepts({ctx, q, expected[(i+1)%4], CL_COMPLETE}, ctx, a, b, i));
        REQUIRE(!accepts({ctx, q, expected[i], CL_RUNNING}, ctx, a, b, i));
        REQUIRE(!accepts({ctx, q, expected[i], CL_OUT_OF_RESOURCES}, ctx, a, b, i));
    }
    std::puts("CHAIN_GUARDS_OK words=800 stale_or_blank=10 stamp=2 events=28");
}
