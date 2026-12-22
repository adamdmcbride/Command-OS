// SPDX-License-Identifier: MIT
// Compile against the pinned, unedited reference functions and the exact
// host-side generators in rays.cpp. See README.md for the include inputs.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

using U = uint32_t;
namespace tcu {
struct Vec2 {
  float x, y;
  Vec2(float a, float b) : x(a), y(b) {}
};
} // namespace tcu
struct deRandom {
  U x, y, z, w;
};
#include "centroid.inc"
#include "random.inc"
#include "generators.inc"

int main() {
  constexpr U total = 1u << 30;
  std::vector<uint8_t> map(total / 4);
  mapBytes(map.data(), map.size());
  deRandom rng;
  deRandom_init(&rng, 1614676838u);
  for (U i = 0; i < map.size(); ++i) {
    if (map[i] != uint8_t(deRandom_getUint32(&rng))) {
      std::fprintf(stderr, "map mismatch at byte %u\n", i);
      return 1;
    }
  }
  for (U i = 0; i < total; ++i) {
    const auto v = calcSubtriangleCentroid(i, 15);
    const Origin reference{v.x, v.y, 1.f, 0.f};
    const auto actual = origin(i);
    if (std::memcmp(&actual, &reference, sizeof(Origin))) {
      std::fprintf(stderr, "origin mismatch at index %u\n", i);
      return 1;
    }
  }
  std::printf("PASS inputs seed=1614676838 map_bytes=%zu origins=%u\n",
              map.size(), total);
}
