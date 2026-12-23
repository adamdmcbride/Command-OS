// SPDX-License-Identifier: MIT
// Independent host validation of HasVK's spatial-to-packed-index lowering.
// Compare with the inverse transform in the existing ray generator.
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <vector>
using U = uint32_t;
#include "origins.hpp"
static U spread(U x) {
  for (unsigned step = 8; step; step >>= 1)
    x = (x | (x << step)) & (UINT32_MAX / ((1u << step) + 1));
  return x;
}
static U spatial(Origin p) {
  constexpr U side = 1u << 15, last = side - 1;
  float x = std::clamp(p.x, 0.f, 1.f) * side,
        y = std::clamp(p.y, 0.f, 1.f) * side;
  U v = std::min(U(y), last), u = std::min(U(x), last - v), sum = u + v;
  bool down = sum < last && ((x - U(x)) + (y - U(y)) >= 1.f);
  U low = (u ^ (sum + down)) & last;
  U turn = low & (u ^ v), flip = turn;
  for (U k = 1; k < 16; k *= 2)
    flip ^= flip >> k;
  U high = turn | (~low & (flip ^ u));
  return spread(low) | (spread(high) << 1);
}
int main() {
  constexpr U n = 1u << 30;
  std::vector<U> bytes(n / 16);
  U a = (0u - 1614676838u) ^ 123456789u, b = 362436069u * 1614676838u;
  U c = 521288629u ^ (1614676838u >> 7), d = 88675123u ^ (1614676838u << 3);
  for (auto &word : bytes)
    for (U j = 0; j < 4; j++) {
      U t = a ^ (a << 11);
      a = b;
      b = c;
      c = d;
      d ^= (d >> 19) ^ t ^ (t >> 8);
      word |= (d & 255) << (j * 8);
    }
  U hist[4]{};
  U classified[3]{};
  for (U i = 0; i < n; i++) {
    U index = spatial(origin(i));
    if (index != i) {
      fprintf(stderr, "wrong cell %u at %u\n", index, i);
      return 1;
    }
    U pair = (bytes[index / 16] >> (2 * (index % 16))) & 3u;
    hist[pair]++;
    classified[pair == 0 ? 0 : pair == 1 ? 2 : 1]++;
  }
  assert(spatial({0, 0, 1, 0}) == 0);
  assert(spatial({1, 0, 1, 0}) < n && spatial({0, 1, 1, 0}) < n);
  printf(
      "PASS CPU cells=%u states=%u,%u,%u,%u miss=%u candidate=%u opaque=%u\n",
      n, hist[0], hist[1], hist[2], hist[3], classified[0], classified[1],
      classified[2]);
}
