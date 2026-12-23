// SPDX-License-Identifier: MIT
// General Linux C++ allocator for long linear allocations. Bounded to one
// owner-only volume. No application, graphics or executable-specific logic.
#include "pool.hpp"
#include <new>
#include <pthread.h>
#include <sys/mman.h>
namespace {
struct Allocation {
  void *ptr;
  size_t size;
};
Allocation mappings[8]{};
pthread_mutex_t gate = PTHREAD_MUTEX_INITIALIZER;
void release(void *p) noexcept {
  if (!p)
    return;
  if (!(reinterpret_cast<uintptr_t>(p) & 4095)) {
    pthread_mutex_lock(&gate);
    for (auto &m : mappings)
      if (m.ptr == p) {
        munmap(p, m.size);
        m = {};
        pthread_mutex_unlock(&gate);
        return;
      }
    pthread_mutex_unlock(&gate);
  }
  std::free(p);
}
} // namespace
void *operator new(size_t n) {
  if (n < (512ull << 20)) {
    while (true) {
      if (void *p = std::malloc(n ? n : 1))
        return p;
      if (auto handler = std::get_new_handler())
        handler();
      else
        throw std::bad_alloc();
    }
  }
  if (n > (32ull << 30))
    throw std::bad_alloc();
  int fd = pool::take(0);
  if (fd < 0)
    throw std::bad_alloc();
  void *p = mmap(nullptr, n, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  close(fd);
  if (p == MAP_FAILED)
    throw std::bad_alloc();
  madvise(p, n, MADV_SEQUENTIAL);
  pthread_mutex_lock(&gate);
  for (auto &m : mappings)
    if (!m.ptr) {
      m = {p, n};
      pthread_mutex_unlock(&gate);
      fprintf(stderr, "linear heap bytes=%zu\n", n);
      return p;
    }
  pthread_mutex_unlock(&gate);
  munmap(p, n);
  throw std::bad_alloc();
}
void operator delete(void *p) noexcept { release(p); }
void operator delete(void *p, size_t) noexcept { release(p); }
void *operator new[](size_t n) { return ::operator new(n); }
void operator delete[](void *p) noexcept { release(p); }
void operator delete[](void *p, size_t) noexcept { release(p); }
