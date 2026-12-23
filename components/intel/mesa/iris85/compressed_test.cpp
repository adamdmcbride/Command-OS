// SPDX-License-Identifier: MIT
// Exercise Iris84's real FUSE-backed Memory without simulating a GPU.
#include "layer.cpp"
#include <cassert>
#include <chrono>

namespace {
constexpr Size GiB = 1ull << 30;
constexpr size_t span = 16u << 20;
constexpr Size sizes[] = {16 * GiB, 4 * GiB};
constexpr unsigned views[] = {4, 2};
using Clock = std::chrono::steady_clock;

size_t cached(Memory &m, Size at) {
  const long page_bytes = sysconf(_SC_PAGESIZE);
  assert(page_bytes > 0 && span % page_bytes == 0);
  std::vector<unsigned char> bits(span / page_bytes);
  void *p = mmap(nullptr, span, PROT_READ, MAP_SHARED, m.fd, off_t(at));
  assert(p != MAP_FAILED);
  assert(mincore(p, span, bits.data()) == 0);
  assert(munmap(p, span) == 0);
  return std::count_if(bits.begin(), bits.end(), [](auto b) { return b & 1; });
}

void transfers(bool release) {
  assert(!setenv("IRIS84_DRAIN_VIEWS", "1", 1));
  assert(!setenv("IRIS85_DRAIN_IO", release ? "1" : "0", 1));
  Memory src, dst;
  assert(src.open(sizes[0]) && dst.open(sizes[1]));
  assert(src.drain_io == release && dst.drain_io == release);
  constexpr size_t slices = 4, result = span / 4;
  constexpr Size last = 16 * GiB - slices * span;
  std::vector<unsigned char> scratch(span);
  for (unsigned i = 0; i < slices; ++i) {
    void *p = nullptr;
    assert(src.map(last + i * span, span, &p) == VK_SUCCESS);
    std::memset(p, 23 + i, span);
    src.unmap();
    assert(!src.io_error);
  }
  auto start = Clock::now();
  for (unsigned i = 0; i < slices; ++i) {
    assert(src.object().get(last + i * span, scratch.data(), span));
    assert(std::all_of(scratch.begin(), scratch.end(),
                       [i](auto b) { return b == 23 + i; }));
    assert(dst.object().put(last / 4 + i * result, scratch.data(), result));
  }
  size_t input = 0;
  for (unsigned i = 0; i < slices; ++i)
    input += cached(src, last + i * span);
  const size_t output = cached(dst, last / 4);
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start);
  void *p = nullptr;
  assert(dst.map(last / 4, span, &p) == VK_SUCCESS);
  for (unsigned i = 0; i < slices; ++i) {
    auto *begin = static_cast<unsigned char *>(p) + i * result;
    assert(std::all_of(begin, begin + result, [i](auto b) { return b == 23 + i; }));
  }
  dst.unmap();
  assert(!dst.io_error);
  std::printf("PASS transfer abi=%zu drain_io=%d input_pages=%zu output_pages=%zu ms=%lld\n",
              sizeof(void *) * 8, int(release), input, output, (long long)ms.count());
  std::fflush(stdout);
}
void check(bool release) {
  assert(!setenv("IRIS84_DRAIN_VIEWS", release ? "1" : "0", 1));
  Memory objects[2];
  for (unsigned k : {0u, 1u}) {
    assert(objects[k].open(sizes[k]) && objects[k].drain == release);
    void *bad = nullptr;
    assert(objects[k].map(sizes[k] - 1, 2, &bad) == noMap);
  }
  auto start = Clock::now();
  size_t resident = 0, verified = 0;
  for (unsigned phase : {0u, 1u, 2u}) {
    for (unsigned k : {0u, 1u}) {
      auto &m = objects[k];
      for (unsigned i = 0; i < views[k]; ++i) {
        // The first and last windows of the input differ by 12 GiB.
        Size at = k ? (i ? 4 * GiB - span : 0)
                    : (i + 1) * (4 * GiB) - span;
        if (phase == 1) {
          resident += cached(m, at);
          continue;
        }
        void *p = nullptr;
        assert(m.map(at, span, &p) == VK_SUCCESS);
        const unsigned char tag = 1 + k * 32 + i;
        auto *data = static_cast<unsigned char *>(p);
        if (phase == 0) {
          std::memset(data, tag, span);
          data[span - 1] = 255 - tag;
        } else {
          assert(std::all_of(data, data + span - 1, [tag](auto b) { return b == tag; }));
          assert(data[span - 1] == 255 - tag);
          verified += span;
        }
        m.unmap();
        assert(!m.io_error);
      }
    }
  }
  for (unsigned k : {0u, 1u}) {
    auto &m = objects[k];
    void *p = nullptr;
    assert(m.map(sizes[k] - 37, VK_WHOLE_SIZE, &p) == VK_SUCCESS);
    std::memset(p, 77, 37);
    m.unmap();
    unsigned char guard[38]{};
    assert(!m.transfer(sizes[k] - 38, guard, sizeof(guard), false));
    assert(guard[0] == k * 32 + views[k] && guard[1] == 77 && guard[37] == 77);
  }
  auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start);
  std::printf("PASS compressed abi=%zu drain=%d verified=%zu cached_pages=%zu ms=%lld\n",
              sizeof(void *) * 8, int(release), verified, resident, (long long)ms.count());
  std::fflush(stdout);
}
} // namespace
int main() {
  static_assert(sizeof(off_t) == 8);
  assert(getuid() != 0 && std::getenv("IRIS83_VOLUME"));
  check(false);
  check(true);
  transfers(false);
  transfers(true);
}
