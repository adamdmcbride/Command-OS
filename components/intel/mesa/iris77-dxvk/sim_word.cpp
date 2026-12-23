// SPDX-License-Identifier: MIT
// Offline i915 test shim only. An imported range remains owned by Mesa.
// All offsets and extents are ioctl-width, even for an i386 process.
#include <cstdint>
#include <cstring>
#include <limits>

extern "C" int iris_sim_user_word(uint64_t address, uint64_t size,
                                  uint64_t offset, uint32_t *word,
                                  int write_word) noexcept {
  constexpr auto limit = std::numeric_limits<uintptr_t>::max();
  if (!address || address > limit || !word || size < sizeof(*word) ||
      size - 1 > limit - address || offset > size - sizeof(*word) ||
      (write_word != 0 && write_word != 1))
    return -1;
  // Relocation entries need not be naturally aligned. Use the memory Mesa
  // actually registered, never the unrelated simulated device allocation.
  auto *p = reinterpret_cast<void *>(static_cast<uintptr_t>(address + offset));
  if (write_word)
    std::memcpy(p, word, sizeof(*word));
  else
    std::memcpy(word, p, sizeof(*word));
  return 0;
}

#ifdef IRIS_WORD_TEST
#include <cassert>
#include <cstdio>

int main() {
  uint8_t data[11] = {0x91, 1, 2, 3, 4, 5, 6, 7, 8, 9, 0x92};
  const auto address = reinterpret_cast<uintptr_t>(data);
  uint32_t word = 0;
  auto get = [&](uint64_t at, uint64_t length, uint64_t off) {
    return iris_sim_user_word(at, length, off, &word, 0);
  };
  assert(get(address, 10, 1) == 0 && word == 0x04030201);
  word = 0xffb6d000;
  assert(iris_sim_user_word(address, 10, 6, &word, 1) == 0);
  word = 0;
  assert(get(address, 10, 6) == 0 && word == 0xffb6d000);
  data[6] = 0x17;
  assert(get(address, 10, 6) == 0 && word == 0xffb6d017);
  assert(get(0, 10, 1) < 0);
  assert(get(address, 3, 0) < 0);
  assert(get(address, 10, 7) < 0);
  assert(get(address, 10, UINT64_MAX) < 0);
  assert(get(UINTPTR_MAX - 2, 4, 0) < 0);
  assert(get(address, UINT64_MAX, 1) < 0);
  assert(iris_sim_user_word(address, 4, 0, nullptr, 1) < 0);
  assert(iris_sim_user_word(address, 4, 0, &word, 2) < 0);
  assert(iris_sim_user_word(address, 10, 7, &word, 1) < 0);
  assert(data[0] == 0x91 && data[5] == 5 && data[10] == 0x92);
  std::printf("WORD PASS bits=%zu alias=1 unaligned=1 guards=1 rejected=9\n",
              sizeof(void *) * 8);
}
#endif
