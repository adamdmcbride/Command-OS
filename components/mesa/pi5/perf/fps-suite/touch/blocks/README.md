# Private Linux ARM64 buffer initialization trial

A supervised Pi boardup4 comparison (b4pages01) found that the 64 KiB
advice path took 4398.169 µs for a cold fill and 2142.715 µs for a warm
overwrite. The 4 KiB path took 5191.858 and 1110.576 µs respectively.
That compares two anonymous mapping policies in Command OS. In the
[separate stock comparison](../../RESULTS-1221.md), creating a Rust
vector took 3.143 ms on stock vs 4.349 ms on Command OS. Neither
comparison used this new tool.

The new test fills a fresh private 16 MiB region with the exact same
ascending 64-bit values in each arm, then overwrites it with values
incremented by one. It checks every word after each pass. The cold
timer includes mapping, 2 MiB alignment within an 18 MiB reservation,
MADV_HUGEPAGE, any prefaults and all first writes. The warm timer
includes only the overwrite. The underlying huge page size depends
on the kernel configuration. No system policy changes.

| Arm | Change |
|---|---|
| demand | Straight sequential writes |
| populate256 | Fault in each 256 KiB range before its first write |
| reverse4 | Fill 4 KiB stripes in reverse order inside each 64 KiB block |
| halves | Alternate between two 32 KiB halves in one thread |

The schedule balances each method in all four positions twice.
Each round alternates the order of the two read tests. Read-only
checks use the same sequential and stride-4051 sums. No helper
threads, device buffers, shared mappings or DMA. This experiment
assumes no intermediate contents are observable by another client.

## Reproduce

Build on M5 Linux ARM64 with ordinary guest locks. Keep the original
binary for physical review. No board deployment is part of the probe.

```bash
set -eu
g++ -std=c++20 -O3 -Wall -Wextra -Werror -ffp-contract=off blocks.cpp -o blocks
rustc --edition 2021 -Dwarnings --test blockstats.rs -o tests
./tests
rustc --edition 2021 -Dwarnings blockstats.rs -o stats
rc=0
./blocks --reject-swap >invalid 2>reason || rc=$?
test "$rc" = 2
grep -qx 'HOLD word' reason
for j in 1 2 3 4 5; do
    timeout 10 taskset -c 0,1 ./blocks --bounded >"run$j"
done
cat run{1,2,3,4,5} | ./stats
```

The reader accepts one complete process or five distinct processes
with matching base page size. Paired wins count rounds with lower
elapsed time than demand. A major fault, incorrect data or an
unsupported request aborts the client. Retain all switched samples
and report how many there were. Assess speed separately on each
platform. Keep the original stock kit unchanged.

## First M5 result

The [first eight rounds](d38.tsv) used a Linux ARM64 guest with a
4096-byte base page and a median of eight minor faults for each cold
fill. The halves schedule took 28.28% less time cold (8 of 8 paired
wins) and 37.09% less time warm (5 of 8). The subsequent sequential
read took 22.92% longer. No global change is justified. Four extra
processes completed on the M5, but the connection failed before
retrieving their measurements. Keep this first table separate.

The private command-os/work/improve21.JS9JNtYM/d38/blocks executable
is 71,208 bytes. Its SHA-256 matches the d40 rebuild at
`d582a6af6fb6a6b1f64266545f1dd31b97e651697d1f3d7f2f5e1b9192737444`.
The first input d38/pages has SHA-256
`6b3b2db60c72ff3bb962a5576d086ff8f78fc8f7058d31a35e88e6d3cbf77b12`.
Read it before d40/pages1 through d40/pages4 to pool all five processes.
A future physical trial needs its own matched control and page fault
counts. The original vector test and the new mapping test use different
allocation methods.
