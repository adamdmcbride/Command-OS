// SPDX-License-Identifier: MIT
// Link against the real C++ packing entry point. No DRM access.
#include "patches/dispatch.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
static unsigned checks, wide;
static void expect(const pipe_stream_output_info &src, bool native, capture_plan standard,
                   bool eligible = false) {
    pipe_stream_output_info dst{};
    auto wanted = standard;
#ifdef NATIVE_DENSE
    if (native && eligible) wanted = CAPTURE_DIRECT;
    const auto got = v3d_pack_stream_output(&src, &dst, native);
#else
    const auto got = v3d_pack_stream_output(&src, &dst);
#endif
    if (got != wanted) {
        std::fprintf(stderr, "FAIL check=%u tes=%d stride=%u n=%u wanted=%d actual=%d\n",
                     checks, native, unsigned(src.stride[0]), unsigned(src.num_outputs), wanted, got);
        std::exit(1);
    }
    if (got == CAPTURE_PACK) {
        unsigned cursor[PIPE_MAX_SO_BUFFERS]{};
        for (unsigned i = 0; i < dst.num_outputs; ++i) {
            const auto &v = dst.output[i];
            if (v.dst_offset != cursor[v.output_buffer]) std::exit(2);
            cursor[v.output_buffer] += v.num_components;
        }
        if (dst.num_outputs != src.num_outputs) std::exit(2);
        for (unsigned i = 0; i < PIPE_MAX_SO_BUFFERS; ++i)
            if (cursor[i] != dst.stride[i]) std::exit(2);
    }
    wide += eligible && got == CAPTURE_DIRECT;
    ++checks;
}
static pipe_stream_output_info make(unsigned n, unsigned slot, unsigned unit) {
    pipe_stream_output_info s{};
    for (unsigned offset = 0; offset < n;) {
        if (s.num_outputs >= PIPE_MAX_SO_OUTPUTS) std::exit(3);
        auto &v = s.output[s.num_outputs++];
        v.register_index = offset / 4;
        v.start_component = offset % 4;
        v.output_buffer = slot;
        v.dst_offset = offset;
        unsigned len = 4 - offset % 4;
        if (unit < len) len = unit;
        if (n - offset < len) len = n - offset;
        v.num_components = len;
        offset += len;
    }
    s.stride[slot] = n;
    return s;
}
int main() {
    for (unsigned unit = 1; unit <= 4; ++unit) {
        for (unsigned n = 1; n <= 128; ++n) {
            for (unsigned native = 0; native <= 1; ++native) {
                for (unsigned slot = 0; slot < PIPE_MAX_SO_BUFFERS; ++slot) {
                    auto s = make(n, slot, unit);
                    expect(s, native, n > 64 ? CAPTURE_BAD : slot ? CAPTURE_PACK : CAPTURE_DIRECT,
                           n > 64 && slot == 0);
                    ++s.stride[slot];
                    expect(s, native, n >= 64 ? CAPTURE_BAD : CAPTURE_PACK);
                    ++s.output[0].dst_offset;
                    expect(s, native, n < 64 && s.num_outputs == 1 ? CAPTURE_PACK : CAPTURE_BAD);
                    s = make(n, slot, unit);
                    s.output[0].stream = 1;
                    expect(s, native, CAPTURE_BAD);
                    s.output[0].stream = 0;
                    s.output[0].num_components = 0;
                    expect(s, native, CAPTURE_BAD);
                }
            }
        }
    }
    for (unsigned n = 65; n <= 128; ++n) {
        auto s = make(n, 0, 4);
        s.stride[1] = 1;
        expect(s, true, CAPTURE_BAD);
        auto &v = s.output[s.num_outputs-1];
        s.stride[1] = v.num_components;
        s.stride[0] = v.dst_offset;
        v.output_buffer = 1;
        v.dst_offset = 0;
        expect(s, true, CAPTURE_BAD);
    }
    expect(make(129, 0, 4), true, CAPTURE_BAD);
    std::printf("PASS checks=%u wide=%u\n", checks, wide);
}
