// SPDX-License-Identifier: MIT
#pragma once
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
struct hsw_packing {
   uint64_t peak_live, peak_end;
   uint32_t attempts, packed, failures;
   bool enabled, trace;
};
uint64_t hsw_alignment(const struct hsw_packing *policy, uint64_t size,
                       bool dedicated_image, bool replay);
void hsw_record(struct hsw_packing *policy, uint64_t capacity, uint64_t remaining,
                uint64_t pos, uint64_t size, uint64_t alignment);
void hsw_report(const struct hsw_packing *policy);
#ifdef __cplusplus
}
#endif
