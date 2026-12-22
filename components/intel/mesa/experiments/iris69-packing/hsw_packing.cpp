// SPDX-License-Identifier: MIT
#include "hsw_packing.h"
#include <algorithm>
#include <cinttypes>
#include <cstdio>

// Haswell has no aux map or Tile64. Normal X/Y/W tiles, linear surfaces
// and buffers fit the 4 KiB page alignment. Leave large objects, explicit
// image allocations and replay placement at the original granularity.
// The caller disables packing for sparse and descriptor heap devices.
uint64_t hsw_alignment(const hsw_packing *p, uint64_t size,
                       bool image, bool replay)
{
   return p->enabled && size && size < 65536 && !(size % 4096) &&
          !image && !replay ? 4096 : 65536;
}

// Called under the existing heap mutex. No walks of the free list or
// atomic counters in the allocation path. pos includes the VMA bias.
void hsw_record(hsw_packing *p, uint64_t capacity, uint64_t remaining,
                uint64_t pos, uint64_t size, uint64_t alignment)
{
   ++p->attempts;
   if (!pos) {
      if (!p->failures++)
         std::fprintf(stderr, "HSW_FIRST_MISS request=%" PRIu64 " free=%" PRIu64
                      " alignment=%" PRIu64 "\n", size, remaining, alignment);
      return;
   }
   p->packed += (pos % 65536 != 0);
   p->peak_live = std::max(p->peak_live, capacity - 65536 - remaining);
   p->peak_end = std::max(p->peak_end, pos - 65536 + size);
}

void hsw_report(const hsw_packing *p)
{
   if (p->trace)
      std::fprintf(stderr, "HSW_PACK enabled=%d attempts=%u packed=%u failures=%u"
                   " peak_live=%" PRIu64 " peak_end=%" PRIu64 "\n",
                   int(p->enabled), p->attempts, p->packed, p->failures,
                   p->peak_live, p->peak_end);
}
