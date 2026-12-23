// SPDX-License-Identifier: MIT
#include <cassert>
#include <initializer_list>
#include <cstdint>
#include <cstdio>
int main() {
    unsigned checks = 0;
    for (unsigned lanes = 0; lanes <= 0xffff; ++lanes) {
        unsigned sum = 0;
        for (unsigned j=0; j<16; ++j) sum += (lanes >> j) & 1;
        for (uint32_t counter : {0u, 1u, UINT32_MAX-7u, UINT32_MAX}) {
            for (bool enabled : {false,true}) {
                const uint32_t expect = counter + (enabled ? sum : 0);
                const uint32_t counted = enabled && lanes ?
                    counter + __builtin_popcount(lanes) : counter;
                assert(counted == expect);
                ++checks;
            }
        }
    }
    std::printf("MASK_PASS checks=%u\n",checks);
}
