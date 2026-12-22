// SPDX-License-Identifier: BSD-2-Clause
#pragma once
#include <cstdint>
#include <cstddef>

namespace h264vk {
// An 8-bit 4:2:0 macroblock has 256 luma and 128 chroma bytes.
// The shader indexes the complete slot array with 32-bit word offsets.
constexpr uint32_t SlotWords(uint32_t w, uint32_t h, uint32_t slots) {
  constexpr uint32_t words = 384 / 4;
  if (!slots || !w || !h || uint64_t(w)*h > UINT32_MAX / words / slots)
    return 0;
  return w * h * words;
}

// Prefer 50% growth but do not reject a legal request just because the
// speculative headroom would exceed the storage descriptor limit.
constexpr size_t Growth(size_t bytes, uint64_t limit) {
  const uint64_t cap = limit & ~uint64_t(255);
  if (bytes > cap || bytes > SIZE_MAX - bytes/2) return bytes;
  return bytes + bytes/2 > cap ? size_t(cap) : bytes + bytes/2;
}
}  // namespace h264vk
