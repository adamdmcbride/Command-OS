// SPDX-License-Identifier: MIT
#include "blocks.hpp"
#include <cassert>
#include <cstdio>
#include <random>
using namespace compressed;
int main() {
  Store s(128u << 20, 2);
  std::mt19937 rng(4268);
  std::vector<Byte> data(3 * chunk + 29), out(data.size());
  for (auto &b : data)
    b = Byte(rng());
  for (unsigned f : {0u, 8u, 15u}) {
    for (uint64_t base : {uint64_t(0), size / 2 - 17, size - data.size()}) {
      assert(!s.transfer(f, base, data.data(), data.size(), true));
    }
    assert(s.transfer(f, size - 2, data.data(), 3, false) == -EINVAL);
  }
  for (unsigned f : {15u, 8u, 0u}) {
    for (uint64_t base : {size - data.size(), size / 2 - 17, uint64_t(0)}) {
      assert(!s.transfer(f, base, out.data(), out.size(), false) &&
             data == out);
    }
  }
  assert(!s.transfer(7, size - data.size(), out.data(), out.size(), false));
  for (auto b : out)
    assert(!b);
  assert(s.transfer(files, 0, data.data(), 1, true) == -EINVAL);
  assert(s.evicted && s.restored);
  Store tiny(1, 1);
  assert(!tiny.transfer(0, 0, data.data(), chunk, true));
  assert(tiny.transfer(0, chunk, data.data(), 1, true) == -ENOSPC);
  assert(!tiny.transfer(0, 0, out.data(), chunk, false));
  assert(!memcmp(out.data(), data.data(), chunk));
  printf("PASS blocks evicted=%lu restored=%lu random=%zu\n", s.evicted,
         s.restored, data.size());
}
