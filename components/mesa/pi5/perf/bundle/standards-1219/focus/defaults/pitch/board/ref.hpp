// SPDX-License-Identifier: MIT
#pragma once

namespace pitch {
static_assert(sizeof(unsigned) == 4);

// Stamps 1 through 10. The twelve RGBA pixels occupy words [16,64).
inline void reference(unsigned stamp, unsigned *words) {
    for (unsigned j = 0; j < 80; ++j)
        words[j] = (j >= 16 && j < 64) ? j - 15u + 16u * stamp
                                       : 0xa5000000u | (stamp << 8) | j;
}
} // namespace pitch
