// SPDX-License-Identifier: MIT
#pragma once
#include <string>

namespace command_vision {
// The AMD full-kernel ABI passes a byte offset and pitch for each image.
// One output per item avoids the former four-byte write on partial rows.
inline std::string halfscale(int n, const std::string &name) {
    if (n != 3 && n != 5) return {};
    const char *weights = n == 3 ? "{1,2,1}" : "{1,4,6,4,1}";
    return "#define N_TAPS " + std::to_string(n) + "\n"
           "#define TAPS " + weights + "\n__kernel void " + name + R"cl((
    uint width, uint height, __global uchar *dst, uint pitch, uint offset,
    uint sw, uint sh, __global const uchar *src, uint stride, uint base) {
    const size_t x = get_global_id(0), y = get_global_id(1);
    if (x >= width || y >= height || sw == 0 || sh == 0) return;
    const uint weights[N_TAPS] = TAPS;
    const uint radius = N_TAPS / 2;
    uint sum = 0;
    for (uint j = 0; j < N_TAPS; ++j) {
        size_t sy = 2*y + j;
        sy = sy < radius ? 0 : sy - radius;
        if (sy >= sh) sy = sh - 1;
        __global const uchar *row = src + base + sy * stride;
        uint horizontal = 0;
        for (uint i = 0; i < N_TAPS; ++i) {
            size_t sx = 2*x + i;
            sx = sx < radius ? 0 : sx - radius;
            if (sx >= sw) sx = sw - 1;
            horizontal += weights[i] * row[sx];
        }
        sum += horizontal * weights[j];
    }
    dst[offset + y*pitch + x] = (uchar)(sum >> (4*radius));
}
#undef N_TAPS
#undef TAPS
)cl";
}
} // namespace command_vision
