// SPDX-License-Identifier: MIT
// Host-only capacity test. origins.hpp is the Origin type and origin()
// function from the reconstructed Iris82 probe.
#include "blocks.hpp"
#include <cassert>
#include <cstdio>
using U = uint32_t;
#include "origins.hpp"
using namespace compressed;
int main() {
  constexpr size_t lanes = chunk / 16;
  constexpr size_t total = 1u << 30;
  Store s(768ull << 20);
  std::vector<Origin> origins(lanes);
  std::vector<U> patterns(lanes);
  auto accept = [](int rc) {
    if (rc) {
      fprintf(stderr, "backing error %d\n", rc);
      exit(1);
    }
  };
  for (size_t i = 0; i < total; i += lanes) {
    for (size_t j = 0; j < lanes; j++)
      origins[j] = origin(U(i + j));
    accept(s.transfer(0, i * 16, origins.data(), chunk, true));
    // Incompressible seed bits drive one bit per output element. No GPU
    // comparison is made here. All three word arrays must round trip.
    for (size_t j = 0; j < lanes; j++)
      patterns[j] = 2 * (((U(i + j) * 0x9e3779b9u) ^ U(i + j)) >> 31);
    accept(s.transfer(1, i * 4, patterns.data(), chunk / 4, true));
  }
  printf("host compressed=%lu\n", s.used);
  fflush(stdout);
  for (size_t i = 0; i < total; i += lanes) {
    accept(s.transfer(0, i * 16, origins.data(), chunk, false));
    accept(s.transfer(8, i * 16, origins.data(), chunk, true));
    accept(s.transfer(1, i * 4, patterns.data(), chunk / 4, false));
    accept(s.transfer(9, i * 4, patterns.data(), chunk / 4, true));
    accept(s.transfer(2, i * 4, patterns.data(), chunk / 4, true));
  }
  printf("all compressed=%lu\n", s.used);
  fflush(stdout);
  for (size_t i = 0; i < total; i += lanes) {
    accept(s.transfer(8, i * 16, origins.data(), chunk, false));
    for (size_t j = 0; j < lanes; j++) {
      auto op = origin(U(i + j));
      assert(!memcmp(&op, &origins[j], sizeof(op)));
    }
    for (U slot : {1u, 9u, 2u}) {
      accept(s.transfer(slot, i * 4, patterns.data(), chunk / 4, false));
      for (size_t j = 0; j < lanes; j++)
        assert(patterns[j] ==
               2 * (((U(i + j) * 0x9e3779b9u) ^ U(i + j)) >> 31));
    }
  }
  printf("PASS scale peak=%lu written=%lu read=%lu evicted=%lu restored=%lu\n",
         s.peak, s.written, s.read, s.evicted, s.restored);
}
