// SPDX-License-Identifier: MIT
#define FUSE_USE_VERSION 35
#include "blocks.hpp"
#include <cstdio>
#include <fuse3/fuse.h>
#include <unistd.h>
using namespace compressed;
namespace {
std::unique_ptr<Store> store;
int number(const char *path) {
  constexpr char hex[] = "0123456789abcdef";
  if (!path || path[0] != '/' || !path[1] || path[2])
    return -1;
  auto p = strchr(hex, path[1]);
  return p ? int(p - hex) : -1;
}
int attributes(const char *name, struct stat *st, fuse_file_info *) {
  *st = {};
  st->st_uid = getuid();
  st->st_gid = getgid();
  if (!strcmp(name, "/")) {
    st->st_mode = S_IFDIR | 0700;
    st->st_nlink = 2;
    return 0;
  }
  if (number(name) < 0)
    return -ENOENT;
  st->st_mode = S_IFREG | 0600;
  st->st_nlink = 1;
  st->st_size = size;
  return 0;
}
int openFile(const char *name, fuse_file_info *f) {
  int n = number(name);
  if (n < 0)
    return -ENOENT;
  f->fh = n;
  f->keep_cache = 1;
  return 0;
}
int accessFile(fuse_file_info *f, off_t pos, void *p, size_t n, bool write) {
  if (pos < 0 || n > INT32_MAX)
    return -EINVAL;
  auto r = store->transfer(f->fh, pos, p, n, write);
  if (r) {
    fprintf(stderr, "store error=%d used=%llu\n", r,
            (unsigned long long)store->used);
    return r;
  }
  return int(n);
}
void *start(fuse_conn_info *conn, fuse_config *cfg) {
  if (conn->capable & FUSE_CAP_WRITEBACK_CACHE)
    conn->want |= FUSE_CAP_WRITEBACK_CACHE;
  cfg->kernel_cache = 1;
  fprintf(stderr, "ready writeback=%d\n",
          !!(conn->want & FUSE_CAP_WRITEBACK_CACHE));
  return nullptr;
}
} // namespace
int main(int argc, char **argv) {
  if (getuid() == 0 || argc != 2)
    return 2;
  store = std::make_unique<Store>(768ull << 20);
  fuse_operations ops{};
  ops.init = start;
  ops.getattr = attributes;
  ops.open = openFile;
  ops.read = [](const char *, char *p, size_t n, off_t pos, fuse_file_info *f) {
    return accessFile(f, pos, p, n, false);
  };
  ops.write = [](const char *, const char *p, size_t n, off_t pos,
                 fuse_file_info *f) {
    return accessFile(f, pos, const_cast<char *>(p), n, true);
  };
  char foreground[] = "-f", serial[] = "-s",
       options[] = "-odefault_permissions,nosuid,nodev,noexec";
  char *args[] = {argv[0], foreground, serial, options, argv[1], nullptr};
  int r = fuse_main(5, args, &ops, nullptr);
  fprintf(stderr,
          "volume rc=%d compressed_peak=%lu read=%lu written=%lu evicted=%lu "
          "restored=%lu\n",
          r, store->peak, store->read, store->written, store->evicted,
          store->restored);
  return r;
}
