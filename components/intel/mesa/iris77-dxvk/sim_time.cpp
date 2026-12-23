// SPDX-License-Identifier: MIT
// For Mesa's i386 no-op DRM test library in the offline VM only.
// Compile twice. Keep legacy stat64 in the Mesa ABI and libc time64 in Wine's.
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <ctime>

static_assert(sizeof(void *) == 4 && sizeof(ino_t) == 8);
#if _TIME_BITS == 32
static_assert(sizeof(time_t) == 4);
extern "C" int probe_node(const char *path, int fd, dev_t *number) {
  struct stat s{};
  const int rc = path ? stat(path, &s) : fstat(fd, &s);
  if (rc < 0)
    return -1;
  if (S_ISCHR(s.st_mode) && major(s.st_rdev) == 226) {
    *number = s.st_rdev;
    return 1;
  }
  return s.st_mode == 0 && path ? 2 : 0;
}
#else
#include <cerrno>
#include <cstring>
#include <dlfcn.h>
static_assert(sizeof(time_t) == 8);
extern "C" int probe_node(const char *, int, dev_t *);

static int simulate(const char *path, int fd, struct stat *out) {
  dev_t number{};
  const int kind = probe_node(path, fd, &number);
  if (kind > 0) {
    *out = {};
    out->st_mode = kind == 1 ? S_IFCHR : S_IFDIR;
    out->st_rdev = number;
  }
  return kind;
}

extern "C" int __stat64_time64(const char *path, struct stat *out) noexcept {
  if (strncmp(path, "/dev/dri/", 9) == 0 ||
      strncmp(path, "/sys/dev/char/226:", 18) == 0) {
    const int kind = simulate(path, -1, out);
    if (kind)
      return kind > 0 ? 0 : -1;
  }
  auto real = reinterpret_cast<decltype(&__stat64_time64)>(
      dlsym(RTLD_NEXT, "__stat64_time64"));
  if (real)
    return real(path, out);
  errno = ENOSYS;
  return -1;
}

extern "C" int __fstat64_time64(int fd, struct stat *out) noexcept {
  if (simulate(nullptr, fd, out) > 0)
    return 0;
  auto real = reinterpret_cast<decltype(&__fstat64_time64)>(
      dlsym(RTLD_NEXT, "__fstat64_time64"));
  if (real)
    return real(fd, out);
  errno = ENOSYS;
  return -1;
}
#endif
