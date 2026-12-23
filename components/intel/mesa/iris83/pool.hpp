// SPDX-License-Identifier: MIT
#pragma once
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <linux/magic.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <unistd.h>
namespace pool {
// A private FUSE mount per process. No physical file or anonymous fallback
// when the requested backing cannot be verified. Never recycle an inode.
inline int take(unsigned base) {
  static std::atomic<unsigned> next{0};
  const char *root = std::getenv("IRIS83_VOLUME");
  if (!root || *root != '/')
    return -1;
  unsigned index = next.fetch_add(1);
  if (index >= 8)
    return -1;
  int directory = open(root, O_DIRECTORY | O_NOFOLLOW | O_RDONLY | O_CLOEXEC);
  if (directory < 0)
    return -1;
  char path[] = {"0"};
  path[0] = "0123456789abcdef"[base + index];
  int fd = openat(directory, path, O_RDWR | O_CLOEXEC | O_NOFOLLOW);
  close(directory);
  if (fd < 0)
    return -1;
  struct stat st{};
  struct statfs fs{};
  if (fstat(fd, &st) || fstatfs(fd, &fs) || fs.f_type != FUSE_SUPER_MAGIC ||
      st.st_size != (32ll << 30) || st.st_uid != getuid() ||
      !S_ISREG(st.st_mode) || (st.st_mode & 077)) {
    close(fd);
    return -1;
  }
  return fd;
}
} // namespace pool
