// SPDX-License-Identifier: BSD-2-Clause
#include "../h264gpu/src/h264vk/capacity.h"
#include <cassert>
#include <cstdio>

int main() {
  using namespace h264vk;
  static_assert(!SlotWords(0,1,1) && !SlotWords(1,0,1) && !SlotWords(1,1,0));
  static_assert(!SlotWords(UINT32_MAX, UINT32_MAX, 1));
  static_assert(!SlotWords(65536, 1, 65536));
  static_assert(SlotWords(240,135,8) == 3840 * 2160 * 3 / 8);
  static_assert(Growth(SIZE_MAX, UINT32_MAX) == SIZE_MAX);
  unsigned trials = 0;
  for (uint32_t slots=1; slots<=32; ++slots) {
    for (uint32_t w=1; w<=512; ++w) {
      uint32_t h = UINT32_MAX / slots / w / 96;
      assert(SlotWords(w,h,slots) == uint64_t(w)*h*96);
      assert(!SlotWords(w,h+1,slots));
      trials += 2;
    }
  }
  unsigned saved = 0;
  for (size_t max = 256; max <= 65536; max += 257) {
    for (size_t n = 1; n <= (max & ~size_t(255)); n += 7) {
      size_t request = Growth(n,max);
      assert(n <= request && request <= n+n/2 && ((request+255)&~size_t(255)) <= max);
      saved += ((n+n/2+255)&~size_t(255)) > max;
      ++trials;
    }
  }
  std::printf("H264_CAPACITY_PASS cases=%u within_limit=%u\n",trials,saved);
}
