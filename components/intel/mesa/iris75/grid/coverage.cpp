// SPDX-License-Identifier: MIT
// Independent oracle. Match each original grid-stride visit to one
// sliced invocation. Stream the indices only, never allocate the data.
#include "anv_hsw_grid.hpp"
#include <cstdio>
#include <cstdlib>
#include <array>
#include <inttypes.h>

static bool check(uint32_t width) {
    constexpr uint32_t lanes = 1024;
    constexpr uint64_t count = 1ull << 30;
    const hsw::Grid grid{count, lanes, width, 16, 4};
    std::array<uint32_t, lanes> original{};
    for (uint32_t id=0; id<lanes; ++id) original[id]=id;
    uint64_t visits=0, sum=0;
    bool ok = grid.walk(320u<<20, 1u<<30, 4096, 0, count,
        [&](const hsw::Grid::Slice &s) {
            for (uint32_t id=0; id<lanes; ++id) {
                uint32_t expected=original[id];
                for (uint32_t local=id; local<width; local+=lanes) {
                    if (expected>=count || s.inputOffset + local*16 != uint64_t(expected)*16 ||
                        s.outputOffset + local*4 != uint64_t(expected)*4) return false;
                    sum+=expected;
                    ++visits;
                    expected+=lanes;
                }
                original[id]=expected;
            }
            return true;
        });
    for (uint32_t id=0; id<lanes; ++id)
        if (original[id]!=id+count) return false;
    if (!ok || visits!=count || sum!=count*(count-1)/2) return false;
    std::printf("PASS indices abi=%zu width=%u windows=%" PRIu64
                " visits=%" PRIu64 " sum=%" PRIu64 "\n",
                sizeof(void*)*8, width, count/width, visits, sum);
    return true;
}

int main() {
    return check(1u<<24) && check(1u<<20) ? EXIT_SUCCESS : EXIT_FAILURE;
}
