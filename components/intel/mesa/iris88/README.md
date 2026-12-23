# Iris88 · Haswell synchronization and host timing

This private experiment retains Iris87, enables buffer fill reuse, leaves
empty binding reuse off and changes no installed selector. The comparison
uses one fresh process per setting with shader disk caching disabled.
It tests a 384 MiB device arena against 832 MiB. Keeping the same library
for both sizes controls for the instrumentation overhead. The smaller
arena has less space for device-address allocations and is only a candidate
for bounded workloads. The large ray input and output use the existing
coherent host backing.

## Reproduce the driver

Use the [replay tool](../iris67/replay.rs) with
`--export-iris88-spans` to apply [the diagnostic patch](spans.patch)
after Iris87. The M5 Linux VM rebuilt both baseline libraries byte for
byte, then recompiled the five affected units and linked both ABIs.
All six source files matched an independent replay. All 81 patches
applied and reversed. The resulting Mesa tree is
`2b516e7d6f8f56fd0e51cd40491568c1b260bf8d`.

| HasVK | Iris87 SHA-256 prefix | Iris88 SHA-256 prefix |
| --- | --- | --- |
| i686 | be885eb92451 | 9851763dba9b |
| x86-64 | f148f2258ca6 | aa4a6fa0dc7e |

Set `HASVK_HSW_HOST_SPANS=1` for host intervals. Each stderr line
records a function name, quantity and monotonic start and end times
in nanoseconds. Quantities are requested bytes for allocation and
mapping, creation counts for pipelines, command buffers for submit
and object counts for execbuffer. The diagnostic preserves errno and
adds no waits. Its output and timing calls can affect elapsed time.

[The analyzer](intervals.rs) merges overlapping intervals before subtracting
them from CTS elapsed time. The execbuffer ioctl usually falls inside
queue submission. Never add those columns. Pipeline creation includes
other setup besides compilation. Map timings exclude later page faults.
The wait column covers only GEM wait and queue idle. Fence waits in the
shared Vulkan runtime and work outside these driver calls can appear
in the unattributed time.

For level 12, the interval from mapping the 256 MiB input to requesting
the 64 MiB output includes expected-value generation, building the
origins vector and copying it to the mapped input. The next interval
covers output initialization through the start of pipeline creation.
Time from submission return to the next memory free includes the wait,
copy and result comparison. None of these measures GPU execution alone.

## Offline verification

The M5's no-op DRM model produced identical mixed-fill logs with diagnostic
lines removed on both ABIs, including all 23 relocation checks and the
same expected 243,520 readback mismatches. The original level 12 case
allocated both buffers and submitted on each ABI. Both outputs retained
the sentinel value. The 55 s bounds expired during mismatch logging.
These are structural checks only. The model is absent from the hardware kit.

With HERE set to this source directory, run in the private lab88 receipt
directory alongside lab87 and lab86.

```sh
shasum -a256 -c "$HERE/RESULTS.sha256"
rustc --edition 2021 -D warnings "$HERE/intervals.rs" -o intervals
./intervals . --model | diff - model.log
rustc --edition 2021 -D warnings --test "$HERE/intervals.rs" -o intervals-tests
./intervals-tests
rustc --edition 2021 -D warnings --test "$HERE/hardware.rs" -o hardware-tests
./hardware-tests
```

The [hardware verifier](hardware.rs) requires both Project 4 replays and
the four complete [24-case sets](../iris83/matched/cases.txt). No changes
to CTS, shaders, clocks or installed drivers are part of this experiment.
Full conformance remains deferred.

## First hardware comparison

HSW14, Iris 5100, boot prefix 3bb19269. Six processes completed in the
reserved slot ending 07:13:58 UTC on December 21. All four native Vulkan
CTS 1.4.7.1 sets passed 24/24, including the level 12 compute ray query.
That is 24 distinct tests repeated across two settings and two ABIs.
No unsupported cases, thermal stops, memory.high events or OOMs. Peak
package temperature reached 59 °C. Both inventories verified after the run.

| ABI | MiB | Timeline ms | Whole process s | Peak charge MiB | Level 12 ms | Input preparation interval ms | Sparse pipeline creation ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| i686 | 832 | 323.577 | 5.199 | 1877 | 1486 | 871 | 745 |
| i686 | 384 | 207.251 | 5.358 | 1209 | 1628 | 948 | 840 |
| x86-64 | 384 | 226.623 | 4.789 | 1239 | 1432 | 737 | 581 |
| x86-64 | 832 | 316.617 | 5.179 | 1909 | 1372 | 753 | 774 |

The timeline improvement was 36.0% on i686 and 28.4% on x86-64. The
largest i686 execbuffer call fell from 207.7 ms to 95.0 ms. On x86-64
the long gap between mapping the first 512-byte allocation and requesting
the next one fell from 225.7 ms to 129.1 ms. This is consistent with a
cost of first touching the arena. The intervals do not prove a specific
kernel cause. Total i686 process time increased. No general speed claim.

Input preparation occupied 51–59% of level 12 wall time. In the separate
sparse ray case, pipeline creation took 74–77% of case time. Shader disk
caching was disabled for all four runs.

The two offscreen Project 4 runs at 384 MiB with tracing off both matched
hash a3c2b1aa51212b25 across 200 frames apiece. Median queue to fence
was 513.100 µs on i686 and 495.000 µs on x86-64. All 231 clock samples
showed 200 MHz. Prior Iris87 runs reached 500 MHz and had substantially
lower medians. No installed control ran in this first slot.

Verify the first slot in lab88 with the adjacent lab85–87 archives.

```sh
shasum -a256 -c "$HERE/HARDWARE.sha256"
rustc --edition 2021 -D warnings "$HERE/hardware.rs" -o hardware
./hardware . | diff - hardware.tsv
./intervals . | diff - intervals.tsv
```

## Follow-up with a 128 MiB arena and installed controls

HSW14, same boot and kit, separate reserved slot ending 07:20:07 UTC.
All six processes passed. Peak 55 °C with no thermal or memory stops,
no change in the OOM counter and both inventories verified. Both
architectures passed the same 24 tests with zero unsupported cases.
Across both slots, 144 passing executions cover 24 distinct cases.
Neither slot includes the original level 15 test.

| ABI | Timeline ms | Whole process s | Peak charge MiB | Level 12 ms | Input interval ms | Sparse pipeline creation ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| i686 | 139.096 | 4.914 | 952 | 1383 | 730 | 804 |
| x86-64 | 116.102 | 4.188 | 982 | 1323 | 733 | 640 |

Relative to the separate 832 MiB run, timeline time was 57.0% lower
on i686 and 63.3% lower on x86-64. Peak client charge was 49.3% and
48.5% lower respectively. The largest i686 execbuffer call fell to
39.7 ms. The x86-64 gap immediately after the first map fell to 32.9 ms.
The 128 MiB runs had the lowest observed total suite times, but CPU
frequencies varied and each budget ran once per ABI.

| Offscreen Project 4 | i686 median µs | i686 p95 µs | x86-64 median µs | x86-64 p95 µs |
| --- | ---: | ---: | ---: | ---: |
| Joint V | 532.192 | 588.065 | 491.670 | 579.283 |
| Iris88 128 MiB | 505.779 | 592.672 | 503.797 | 576.661 |

Both drivers produced the expected hash for 200 frames per process.
All GPU clock samples for the four processes showed 200 MHz. The private
median was 4.96% lower on i686 and 2.47% higher on x86-64. The p95
differences went the opposite way. This does not establish a general
gaming improvement or identify what held the GPU at 200 MHz.

Use 128 MiB only for follow-up measurements of this bounded workload.
The two large host-backed allocations are separate from the arena.
Ordinary device-address allocations still need to fit. The tests leave
the installed Joint V selector and settings unchanged.

The private launcher used the following process settings with the
unified graphics wrapper. Use the same list for the first slot with
the indicated arena size, and turn host spans off for Project 4.

```text
HASVK_HSW_ARENA_MIB=128
HASVK_HSW_HOST_SPANS=1
HASVK_HSW_REUSE_FILL=1
HASVK_HSW_KEEP_EMPTY_BT=0
HASVK_HSW_HOST_BACKING=1
HASVK_HSW_REGION_BITS=26
HASVK_HSW_VA64=1
HASVK_RT_PIPELINE=1
HASVK_HOST_AS=1
HASVK_OPACITY_MAPS=1
HASVK_ADDRESS_COMMANDS=1
HASVK_CONTIGUOUS_BINDS=1
HASVK_STENCIL_SPLIT=1
HASVK_HOST_HEAPS=1
HASVK_SWEEP=1
HASVK_PACKED_ALPHA=1
HASVK_VIEWPORT_BIAS=1
HASVK_GENERAL_ATTACHMENTS=1
HASVK_DEEP_MAPS=1
MESA_SHADER_CACHE_DISABLE=true
```

Verify the second slot from the same lab88 directory.

```sh
shasum -a256 -c "$HERE/SMALL.sha256"
./hardware . --small | diff - small/hardware.tsv
./intervals . --small | diff - small/intervals.tsv
```
