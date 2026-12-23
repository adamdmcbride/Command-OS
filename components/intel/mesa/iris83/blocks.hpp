// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>
#include <zstd.h>

// A private short-lived byte store. Shuffle groups of 16 bytes to improve
// compression of interleaved data. No assumptions about the element type.
namespace compressed {
constexpr size_t chunk = 1 << 20;
constexpr uint64_t size = 32ull << 30;
constexpr size_t files = 16;
using Byte = unsigned char;
using Block = std::array<Byte, chunk>;
constexpr size_t count = size / chunk;
template <bool reverse>
inline void transpose(Byte *__restrict out, const Byte *__restrict in) {
  // Transpose 16x16 byte tiles. This transformation is its own inverse.
  for (size_t j = 0; j < chunk / 16; j += 16) {
    Byte temp[16][16];
    for (unsigned y = 0; y < 16; y++)
      memcpy(temp[y], in + (reverse ? (y * (chunk / 16) + j) : ((j + y) * 16)),
             16);
    for (unsigned x = 0; x < 16; x++) {
      Byte row[16];
      for (unsigned y = 0; y < 16; y++)
        row[y] = temp[y][x];
      memcpy(out + (reverse ? ((j + x) * 16) : (x * (chunk / 16) + j)), row,
             16);
    }
  }
}
class Store {
  struct Encoded {
    std::unique_ptr<Byte[]> data;
    size_t bytes = 0;
  };
  struct Slot {
    uint64_t id = UINT64_MAX, stamp = 0;
    bool dirty = false;
    std::unique_ptr<Block> block;
  };
  std::vector<Encoded> backing;
  std::vector<Slot> slots;
  std::unique_ptr<Block> shuffled;
  std::vector<Byte> compressed;
  uint64_t tick = 0, limit;
  ZSTD_CCtx *enc = ZSTD_createCCtx();
  ZSTD_DCtx *dec = ZSTD_createDCtx();
  int encode(Slot &slot) {
    if (!slot.dirty)
      return 0;
    transpose<false>(shuffled->data(), slot.block->data());
    size_t n = ZSTD_compressCCtx(enc, compressed.data(), compressed.size(),
                                 shuffled->data(), chunk, 1);
    if (ZSTD_isError(n))
      return -EIO;
    auto &old = backing[slot.id];
    if (n > limit - (used - old.bytes))
      return -ENOSPC;
    std::unique_ptr<Byte[]> p(new (std::nothrow) Byte[n]);
    if (!p)
      return -ENOMEM;
    memcpy(p.get(), compressed.data(), n);
    used = used - old.bytes + n;
    old = {std::move(p), n};
    peak = std::max(peak, used);
    slot.dirty = false;
    evicted++;
    return 0;
  }
  int get(uint64_t id, Byte *&p, bool write) {
    Slot *s = &slots.front();
    for (auto &entry : slots) {
      if (entry.id == id) {
        s = &entry;
        break;
      }
      if (entry.stamp < s->stamp)
        s = &entry;
    }
    if (s->id != id) {
      int r = encode(*s);
      if (r)
        return r;
      auto &src = backing[id];
      if (src.bytes) {
        auto n = ZSTD_decompressDCtx(dec, shuffled->data(), chunk,
                                     src.data.get(), src.bytes);
        if (n != chunk)
          return -EIO;
        transpose<true>(s->block->data(), shuffled->data());
        restored++;
      } else
        s->block->fill(0);
      s->id = id;
    }
    s->dirty |= write;
    s->stamp = ++tick;
    p = s->block->data();
    return 0;
  }

public:
  uint64_t used = 0, peak = 0, evicted = 0, restored = 0, read = 0, written = 0;
  explicit Store(uint64_t budget, size_t pages = 32)
      : backing(files * count), slots(std::max(size_t(1), pages)),
        shuffled(new Block), compressed(ZSTD_compressBound(chunk)),
        limit(budget) {
    if (!enc || !dec)
      throw std::bad_alloc();
    for (auto &s : slots)
      s.block.reset(new Block);
  }
  Store(const Store &) = delete;
  ~Store() {
    ZSTD_freeCCtx(enc);
    ZSTD_freeDCtx(dec);
  }
  int transfer(unsigned file, uint64_t pos, void *data, size_t n, bool write) {
    if (file >= files || pos > size || n > size - pos || (!data && n))
      return -EINVAL;
    auto *host = static_cast<Byte *>(data);
    while (n) {
      Byte *block = nullptr;
      auto r = get(file * count + pos / chunk, block, write);
      if (r)
        return r;
      size_t off = pos % chunk, take = std::min(n, chunk - off);
      if (write) {
        memcpy(block + off, host, take);
        written += take;
      } else {
        memcpy(host, block + off, take);
        read += take;
      }
      host += take;
      pos += take;
      n -= take;
    }
    return 0;
  }
};
} // namespace compressed
