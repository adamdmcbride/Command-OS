// SPDX-License-Identifier: MIT
// Build the emitted kernel as OpenCL C for AArch64, then link it here.
#include "halfscale.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>

#ifdef EMIT
int main() {
    if (!command_vision::halfscale(1, "bad").empty()) return 1;
    for (int n : {3, 5})
        std::puts(command_vision::halfscale(n, "filter" + std::to_string(n)).c_str());
}
#else
using Byte = unsigned char;
using Kernel = void(unsigned, unsigned, Byte *, unsigned, unsigned,
                    unsigned, unsigned, const Byte *, unsigned, unsigned);
extern "C" {
    Kernel filter3, filter5;
}

static size_t cursor[2];
size_t get_global_id(unsigned dim) { return cursor[dim]; }

// Explicit two-dimensional masks, independent of kernel generation.
static unsigned oracle(const Byte *origin, int w, int h, int stride, int x, int y, int n) {
    static constexpr int three[] = {1,2,1, 2,4,2, 1,2,1};
    static constexpr int five[] = {1,4,6,4,1, 4,16,24,16,4, 6,24,36,24,6,
                                   4,16,24,16,4, 1,4,6,4,1};
    const int *mask = n == 3 ? three : five;
    unsigned total = 0;
    for (int j = 0; j < n; ++j) {
        for (int i = 0; i < n; ++i) {
            int u = std::clamp(x * 2 + i - n/2, 0, w-1);
            int v = std::clamp(y * 2 + j - n/2, 0, h-1);
            total += mask[j*n+i] * origin[v*stride+u];
        }
    }
    return total / (n == 3 ? 16 : 256);
}

int main() {
    unsigned cases = 0, pixels = 0;
    uint32_t seed = 314159;
    for (int n : {3, 5})
    for (int w : {1,2,3,4,5,7,8,9,15,16,17,31,32,33,63,64,65,127,128,129,321})
    for (int h : {1,2,3,4,5,6,7,15,16,17,31,32,33,241})
    for (int pattern = 0; pattern < 5; ++pattern) {
        const int ow = (w+1)/2, oh = (h+1)/2;
        const int stride = w + 1 + pattern, pitch = ow + 1 + pattern;
        const int base = 5 + pattern, offset = 7 + pattern;
        std::vector<Byte> src(base + h*stride + 8, 0x6b);
        std::vector<Byte> dst(offset + oh*pitch + 8, 0xa5), gold(dst);
        for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            seed = seed * 1664525u + 1013904223u;
            src[base+y*stride+x] = pattern == 0 ? 0 : pattern == 1 ? 255 :
                pattern == 2 ? ((x+y)&1)*255 : pattern == 3 ? (x+7*y)%256 : seed>>24;
        }
        const auto pristine = src;
        for (int y = 0; y < oh; ++y)
        for (int x = 0; x < ow; ++x)
            gold[offset+y*pitch+x] = oracle(src.data()+base, w, h, stride, x, y, n);
        const auto kernel = n == 3 ? filter3 : filter5;
        // Padded launches also must leave the outer region and row padding intact.
        for (cursor[1]=0; cursor[1]<unsigned(oh+2); ++cursor[1])
        for (cursor[0]=0; cursor[0]<unsigned(ow+3); ++cursor[0])
            kernel(ow,oh,dst.data(),pitch,offset,w,h,src.data(),stride,base);
        if (dst != gold || src != pristine) {
            std::fprintf(stderr,"mismatch n=%d shape=%dx%d pattern=%d\n",n,w,h,pattern);
            return 1;
        }
        ++cases;
        pixels += ow * oh;
    }
    std::printf("HALF_PASS cases=%u pixels=%u\n",cases,pixels);
}
#endif
