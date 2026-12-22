# Isolating page allocation on Pi 5

The paired platform run measured 3.376 ms on Pi OS vs 5.128 ms on
Command for the 16 MiB Rust vector initialization. That includes
allocation, first writes and page faults. The sequential read difference
was 1.21%. Keep the original workload for whole-system comparisons.

This separate ARM64 probe maps just one private 16 MiB region at a time.
It contrasts normal first writes with process-local MADV_POPULATE_WRITE
in two ABBA blocks. It checks the sum, changes every value and repeats
the fill with the pages resident. Then it verifies the new sum and
unmaps the region. It has no device, network or file I/O beyond stdout.
It does not change a governor, kernel policy, application or affinity.

On Linux ARM64 with supported headers and GCC 14 use

```sh
g++ -std=c++20 -O2 -Wall -Wextra -Werror -fstack-protector-strong \
    -D_FORTIFY_SOURCE=3 -fPIE -pie -Wl,-z,relro,-z,now -mtune=cortex-a76 \
    -s touch.cpp -o measure
timeout 10 ./measure --bounded
```

Require exit zero, empty stderr, the recorded page size, 8 ordered rounds
and PAGES_PASS fills=16 reads=16. Each metric gives elapsed nanoseconds,
minor faults, involuntary context switches and a flag indicating a
different CPU at the end. Zero does not rule out a migration and return.
A major fault or failed advice stops the test. Compare total (mapping
through initial fill), not just the shorter fill after upfront population.
Retain the reuse control separately. Use the same binary and matched
conditions across boots. Report page sizes and interrupted samples.

M5 Linux ARM64 fixture touch.E0QKJ5Jd under pi-kernel-r27 passed GCC,
Clang 19 and ASan/UBSan. Both release builds rejected the wrong argument.
The original g++.bin digest is
0f20aabffd28e7a6f51caec86269683396086631b34a5625330dfbf078a6e36f.
Guest timings are not Pi results. Await the hardware operator's comparison.
