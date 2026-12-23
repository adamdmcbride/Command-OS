// SPDX-License-Identifier: MIT
// Private Mesa no-op DRM environment only. The driver owns each mmap lifetime.
#include <cerrno>
#include <cstdint>
#include <limits>
#include <sys/mman.h>
#include <unistd.h>

static_assert(sizeof(off_t) == 8, "Build with -D_FILE_OFFSET_BITS=64");

extern "C" void *iris_sim_map(int fd, uint64_t base, uint64_t capacity,
                              uint64_t offset, uint64_t size) noexcept {
  const auto page = sysconf(_SC_PAGESIZE);
  constexpr uint64_t limit = std::numeric_limits<off_t>::max();
  if (page <= 0 || base % page || offset % page || !size ||
      size > SIZE_MAX || offset > capacity || size > capacity - offset ||
      base > limit || offset > limit - base || size > limit - base - offset) {
    errno = EINVAL;
    return MAP_FAILED;
  }
  // The fd is Mesa's simulated memory file. Keep the file position 64-bit
  // even for 32-bit Wine. A full arena need not fit the client address space.
  return mmap(nullptr, static_cast<size_t>(size), PROT_READ | PROT_WRITE,
              MAP_SHARED, fd, static_cast<off_t>(base + offset));
}

#ifdef IRIS_SIM_TEST
#include <cassert>
#include <cstdio>

int main() {
  auto file = tmpfile();
  assert(file);
  const int fd = fileno(file);
  const uint64_t page = sysconf(_SC_PAGESIZE);
  constexpr uint64_t capacity = 3ULL << 30;
  const uint64_t base = (1ULL << 32) + page;
  assert(ftruncate(fd, static_cast<off_t>(base + capacity)) == 0);
  auto range = [=](uint64_t at, uint64_t count) {
    return static_cast<unsigned char *>(iris_sim_map(fd, base, capacity, at, count));
  };
  auto first = range(0, page);
  auto last = range(capacity - page, page);
  auto second = range(capacity - page, page);
  assert(first != MAP_FAILED && last != MAP_FAILED && second != MAP_FAILED);
  first[0] = 17;
  last[0] = 99;
  assert(second[0] == 99 && first[0] == 17);
  assert(munmap(last, page) == 0);
  assert(second[0] == 99);
  last = range(capacity - page, page);
  assert(last != MAP_FAILED && last[0] == 99);
  unsigned char check = 0;
  assert(pread(fd, &check, 1, base + capacity - page) == 1 && check == 99);
  assert(pread(fd, &check, 1, page) == 1 && check == 0);
  assert(range(1, page) == MAP_FAILED);
  assert(range(0, 0) == MAP_FAILED);
  assert(range(capacity - page, page + 1) == MAP_FAILED);
  assert(range(UINT64_MAX, 2) == MAP_FAILED);
  assert(iris_sim_map(fd, UINT64_MAX - page + 1, page, 0, page) == MAP_FAILED);
  assert(iris_sim_map(-1, base, page, 0, page) == MAP_FAILED);
  assert(munmap(first, page) == 0 && munmap(last, page) == 0);
  assert(munmap(second, page) == 0);
  assert(fclose(file) == 0);
  std::printf("SHIM PASS bits=%zu alias=1 independent_unmap=1 high_offset=1 rejected=6\n",
              8 * sizeof(void *));
}
#endif
