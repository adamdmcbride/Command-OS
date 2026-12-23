// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <cstring>

namespace grid {
constexpr uint32_t items = 4096 * 16;
constexpr uint32_t guard = 0xa5a5a5a5;
constexpr uint32_t bytes = (8u << 20) + 8192;
constexpr uint32_t words = bytes / 4;
inline uint32_t bits(float f) {
    uint32_t v;
    std::memcpy(&v, &f, sizeof v);
    return v;
}
// Derived from the pinned vkpeak recurrence. Both scalar chains start
// at 0 for g=0 and 1 for g=1. For g>=2 even the first chain overflows
// after at most 128 multiplications. In vec4 the z component grows
// with coefficient g+2 and bias >=5. For each later group's lane 0,
// dual w starts at zero with bias -7, scale >=13, so -Inf combines
// with +Inf. Compare quiet NaNs by class, preserving every other bit.
inline uint32_t expected(int op, uint32_t j) {
    if (op == 4) {
        if (j < items)
            return bits(float(j + ((j & 15u) + 1u) * 256u));
        if (j < 2 * items) {
            j -= items;
            return ((j / 16u) << 8) | (j & 15u);
        }
        if (j < 3 * items)
            return guard + 1;
    } else if (j < items) {
        if (op < 2 && j < 2)
            return !j ? 0 : bits(op ? 258.f : 257.f);
        if (op == 3 && j && !(j & 15u))
            return 0x7fc00000u;
        return 0x7f800000u;
    }
    return guard;
}
inline bool matches(uint32_t expected, uint32_t observed) {
    return expected == observed ||
           (expected == 0x7fc00000u && (observed & 0x7fc00000u) == 0x7fc00000u);
}
} // namespace grid
