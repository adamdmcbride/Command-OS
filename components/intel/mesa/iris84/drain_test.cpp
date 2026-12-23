// SPDX-License-Identifier: MIT
// Linux page-cache control with an unlinked sparse scratch file.
// No GPU or FUSE is needed for this check.
#include "layer.cpp"
#include <cassert>

namespace {
constexpr Size GiB = 1ull << 30;
constexpr size_t span = 16u << 20;
constexpr unsigned views = 8;

size_t resident(int fd, off_t start) {
  const long bytes = sysconf(_SC_PAGESIZE);
  assert(bytes > 0 && span % bytes == 0);
  std::vector<unsigned char> bits(span / bytes);
  void *p = mmap(nullptr, span, PROT_READ, MAP_SHARED, fd, start);
  assert(p != MAP_FAILED);
  assert(mincore(p, span, bits.data()) == 0);
  assert(munmap(p, span) == 0);
  return std::count_if(bits.begin(), bits.end(), [](auto b) { return b & 1; });
}

size_t verify(bool drain) {
  Memory mem;
  char file[] = "/var/tmp/iris84-XXXXXX";
  mem.fd = mkstemp(file);
  assert(mem.fd >= 0 && !unlink(file));
  mem.size = 16 * GiB;
  assert(!ftruncate(mem.fd, mem.size));
  mem.drain = drain;
  const Size start = mem.size - span * views;
  for (unsigned i = 0; i < views; ++i) {
    void *p = nullptr;
    assert(mem.map(start + span * i, span, &p) == VK_SUCCESS);
    std::memset(p, 1 + i, span);
    mem.unmap();
    assert(!mem.io_error);
  }
  size_t pages = 0;
  for (unsigned i = 0; i < views; ++i)
    pages += resident(mem.fd, start + span * i);
  for (unsigned i = 0; i < views; ++i) {
    void *p = nullptr;
    assert(mem.map(start + span * i, span, &p) == VK_SUCCESS);
    auto *data = static_cast<unsigned char *>(p);
    assert(std::all_of(data, data + span, [i](auto b) { return b == i + 1; }));
    mem.unmap();
    assert(!mem.io_error);
  }
  void *view = nullptr;
  assert(mem.map(mem.size - 37, 37, &view) == VK_SUCCESS);
  assert(mem.start == off_t(mem.size - page));
  std::memset(view, 99, 37);
  mem.unmap();
  unsigned char edge[38]{};
  assert(!mem.transfer(mem.size - sizeof(edge), edge, sizeof(edge), false));
  assert(edge[0] == views && edge[1] == 99 && edge[37] == 99);
  mem.io_error = true;
  assert(mem.map(0, 1, &view) == noMap);
  assert(mem.transfer(0, edge, 1, true) == EIO);
  return pages;
}
} // namespace

int main() {
  Memory ordinary;
  assert(ordinary.open(1 * GiB) && !ordinary.drain);
  const auto control = verify(false);
  const auto drained = verify(true);
  std::printf("PASS data abi=%zu bytes_per_arm=%zu resident_before=%zu resident_after=%zu page_bytes=%ld\n",
              8 * sizeof(void *), views * span, control, drained, sysconf(_SC_PAGESIZE));
}
