// SPDX-License-Identifier: MIT
#include <cstdint>
#include <cstdio>
#include <vector>
int main() {
  constexpr size_t n = 1u << 26;
  std::vector<uint64_t> a(n), b(n);
  for (size_t i = 0; i < n; i++)
    a[i] = i;
  b = a;
  uint64_t sum = 0;
  for (size_t i = n; i--;) {
    if (b[i] != i || a[i] != i)
      return 1;
    sum += b[i];
  }
  printf("PASS heap bytes=%zu sum=%lu\n", 16 * n, sum);
}
