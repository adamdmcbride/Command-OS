// SPDX-License-Identifier: MIT
// Test the same serial callbacks used in the private in-memory volume.
#include <cassert>
#include <random>
#define main iris85_volume_main
#include "volume.cpp"
#undef main

int main() {
  using namespace compressed;
  struct stat st{};
  timespec initial[] = {{19, 123}, {23, 456}};
  assert(timestamps("/8", initial, nullptr) == 0);
  assert(!attributes("/8", &st, nullptr) && st.st_atim.tv_nsec == 123 &&
         st.st_mtim.tv_sec == 23 && st.st_size == off_t(size));
  timespec mixed[] = {{0, UTIME_OMIT}, {97, 789}};
  assert(!timestamps("/8", mixed, nullptr));
  assert(!attributes("/8", &st, nullptr) && st.st_atim.tv_sec == 19 &&
         st.st_mtim.tv_nsec == 789);
  timespec rejected[] = {{7, 999}, {7, 1000000000L}};
  assert(timestamps("/8", rejected, nullptr) == -EINVAL);
  assert(!attributes("/8", &st, nullptr) && st.st_atim.tv_sec == 19 &&
         st.st_mtim.tv_sec == 97);
  assert(!attributes("/9", &st, nullptr) && st.st_mtim.tv_sec == 0);
  timespec omit[] = {{0, UTIME_OMIT}, {0, UTIME_OMIT}};
  assert(!timestamps("/8", omit, nullptr) && updates == 2);
  assert(timestamps("/10", initial, nullptr) == -ENOENT);
  assert(timestamps("/z", nullptr, nullptr) == -ENOENT);
  assert(!timestamps("/f", nullptr, nullptr) && updates == 3);
  assert(!attributes("/f", &st, nullptr) && st.st_atim.tv_sec > 0);

  Store data(1024, 2);
  std::vector<Byte> noisy(chunk), zeros(chunk), readback(chunk);
  std::mt19937 random(9843);
  for (auto &b : noisy)
    b = Byte(random());
  const auto at = size - chunk;
  assert(data.sync_file(files) == -EINVAL);
  assert(data.sync_file(UINT64_MAX) == -EINVAL);
  assert(!data.transfer(8, at, zeros.data(), chunk, true));
  assert(!data.transfer(9, at, noisy.data(), chunk, true));
  assert(!data.sync_file(8) && data.evicted == 1);
  const auto bytes = data.used;
  assert(bytes && !data.sync_file(8) && data.used == bytes && data.evicted == 1);
  assert(data.sync_file(9) == -ENOSPC && data.used == bytes);
  assert(!data.transfer(9, at, readback.data(), chunk, false) && readback == noisy);
  assert(!data.transfer(9, at, zeros.data(), chunk, true));
  assert(!data.sync_file(9) && data.evicted == 2);
  assert(!data.transfer(8, at, noisy.data(), chunk, true));
  assert(data.sync_file(8) == -ENOSPC && data.used == 2 * bytes);
  assert(!data.transfer(8, at, readback.data(), chunk, false) && readback == noisy);
  assert(!data.transfer(8, at, zeros.data(), chunk, true));
  assert(!data.sync_file(8) && data.evicted == 3);
  for (unsigned i : {10u, 11u, 8u, 9u})
    assert(!data.transfer(i, at, readback.data(), chunk, false) && readback == zeros);
  assert(data.restored == 2);
  std::puts("PASS sync metadata isolation invalid retry replace reload");
}
