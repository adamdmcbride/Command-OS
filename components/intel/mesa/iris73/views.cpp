// SPDX-License-Identifier: MIT
// Link the same anv_command_nir.cpp.o as the ICD with --gc-sections.
// No Vulkan calls, resident buffers, shader emulation or CTS substitutions.
#include "anv_hsw_regions.h"
#include <array>
#include <cinttypes>
#include <cstdio>

int main() {
    static_assert(HSW_REGIONS == 16 && HSW_REGION_SLOTS == 17);
    unsigned checks = 0;
    for (unsigned bits = 26; bits <= 30; ++bits) {
        const uint64_t size = UINT64_C(1) << bits;
        const unsigned tag = (bits - 25) * 32;
        for (unsigned n = 0; n <= HSW_REGIONS; ++n) {
            const uint64_t end = n * size;
            const std::array<uint64_t, 6> ranges{
                end, end ? end - 1 : 0, end + 1, end + size / 2,
                end + size - 1, UINT64_MAX
            };
            for (uint64_t bytes : ranges) {
                uint64_t cursor = 0;
                for (unsigned i = 0; i < 32; ++i) {
                    uint64_t offset = UINT64_MAX, length = UINT64_MAX;
                    const bool present = anv_hsw_region_view(
                        uint8_t(tag + i), bytes, &offset, &length);
                    const bool expected = i < HSW_REGIONS && cursor < bytes;
                    if (present != expected ||
                        (present && (offset != cursor || !length || length > size ||
                                     length > bytes - cursor ||
                                     (length < size && cursor + length != bytes))) ||
                        (!present && (offset != UINT64_MAX || length != UINT64_MAX))) {
                        std::fprintf(stderr, "bad range bits=%u bytes=%" PRIu64 " i=%u\n",
                                     bits, bytes, i);
                        return 1;
                    }
                    ++checks;
                    if (present) cursor += length;
                }
                if (cursor != (bytes < size * HSW_REGIONS ? bytes : size * HSW_REGIONS))
                    return 2;
            }
        }
    }
    for (unsigned tag : {0u, 6u, 7u}) {
        for (unsigned i = 0; i < 32; ++i) {
            uint64_t offset = 0, length = 0;
            if (anv_hsw_region_view(uint8_t(tag * 32 + i), UINT64_MAX, &offset, &length))
                return 3;
            ++checks;
        }
    }
    uint64_t off = 0, size = 0;
    if (!anv_hsw_region_view(5 * 32 + 15, UINT64_C(16) << 30, &off, &size) ||
        off != (UINT64_C(15) << 30) || size != (UINT64_C(1) << 30)) return 4;
    std::printf("abi=%zu view_checks=%u last_byte=%" PRIu64 " dispatch=0\n",
                8 * sizeof(void *), checks + 1, off + size - 1);
}
