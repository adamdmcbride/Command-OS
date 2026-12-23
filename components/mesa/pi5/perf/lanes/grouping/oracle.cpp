// SPDX-License-Identifier: MIT
#include "grid.hpp"
#include <cstdio>
int main() {
    unsigned checked = 0;
    for (uint32_t g = 0; g < grid::items; ++g) {
        float lane = float(g % 16);
        for (int op = 0; op < 4; ++op) {
            float c[4]{};
            const int k[] = {0,1,2,-3};
            const int m[] = {2,3,5,-7};
            for (int i = 0; i < (op < 2 ? 1 : 4); ++i) {
                float a = float(g) + (op < 2 ? 0 : k[i]);
                float b = lane + (op < 2 ? 0 : m[i]);
                float x = float(g), y = lane;
                for (int r = 0; r < (op & 1 ? 128 : 256); ++r) {
                    x = a*x+b;
                    if (op & 1) y = a*y+b;
                }
                c[i] = op & 1 ? x+y : x;
            }
            auto result = grid::bits((c[0]+c[1])+(c[2]+c[3]));
            if (!grid::matches(grid::expected(op, g), result)) {
                printf("MISMATCH %u %d %08x\n",g,op,result);
                return 1;
            }
            ++checked;
        }
        float v = float(g);
        for (int i = 0; i < 256; ++i) v += lane + 1;
        if (grid::bits(v) != grid::expected(4,g) ||
            (g/16*256 + g%16) != grid::expected(4,grid::items+g) ||
            1+grid::guard != grid::expected(4,2*grid::items+g)) return 2;
    }
    printf("CPU_PASS exact=%u finite=%u\n",checked,grid::items);
}
