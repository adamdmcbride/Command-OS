// SPDX-License-Identifier: MIT
// Fault-injection client. Only for the separate one-byte volume fixture.
#include "layer.cpp"
#include <cassert>
int main() {
  constexpr Size capacity = 16ull << 30;
  constexpr Size last = capacity - page;
  assert(getuid() != 0);
  assert(!setenv("IRIS84_DRAIN_VIEWS", "1", 1));
  assert(!setenv("IRIS85_DRAIN_IO", "1", 1));
  Memory mapped, direct;
  assert(mapped.open(capacity) && mapped.drain);
  assert(direct.open(capacity) && direct.drain_io);
  void *ptr = nullptr;
  assert(mapped.map(last, page, &ptr) == VK_SUCCESS);
  std::memset(ptr, 71, page);
  mapped.unmap();
  assert(mapped.io_error && mapped.map(last, page, &ptr) == noMap);
  unsigned char byte = 93;
  assert(mapped.transfer(last, &byte, 1, false) == EIO);
  assert(!direct.object().put(last, &byte, 1));
  assert(direct.io_error && !direct.object().get(last, &byte, 1));
  assert(direct.map(last, 1, &ptr) == noMap);
  std::puts("PASS forced ENOSPC blocks mapped and direct reuse");
}
