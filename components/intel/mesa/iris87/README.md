# Iris87 Haswell buffer-fill bindings

This opt-in experiment extends [Iris86](../iris86/README.md). Joint V
remains installed. The original Project 4 probe and Vulkan CTS are unchanged.

## What changes

For adjacent compatible fills, Iris86 already reuses shader and vertex
element state. Its command stream still sets four empty binding tables
on every draw. On Haswell with both `HASVK_HSW_REUSE_FILL=1` and
`HASVK_HSW_KEEP_EMPTY_BT=1`, the [new patch](bindings.patch) skips those
four pointer updates for VS, HS, DS and GS when their state is unchanged.
The pixel shader gets a new destination binding every time. Vertex buffers
and draws are unchanged.

Allocation of a new binding table block can itself emit STATE_BASE_ADDRESS
after the driver decided to reuse state. The allocator checks whether the
command cursor advanced. If so it clears the skip flag and the draw sets
all four pointers again. A failure to allocate aborts the allocation as
before. The optimization is off by default and has no effect with the
Iris86 switch disabled.

## M5 verification

The Linux VM rebuilt the Iris86 libraries byte-identically for i686 and
x86-64. For Iris87 it then recompiled the HasVK BLORP execution units for
Gen 7, 7.5 and 8 and relinked the two libraries. All three changed source
files matched a separate replay. The candidate hashes begin with
`be885eb92451` for i686 and `f148f2258ca6` for x86-64.

| First mixed-fill batch per ABI | Iris86 reuse on | Iris87 both on |
| --- | ---: | ---: |
| Draws and pixel shader destination updates each | 512 | 512 |
| Empty binding table commands per unused stage | 512 | 132 |
| Total empty binding table commands | 2,048 | 528 |
| Pixel shader programs emitted | 129 | 129 |

The [packet check](packets.rs) verifies both architectures and compares
the complete ordered sequence of decoded 3D commands against the Iris86
reference after removing exactly the 1,520 eligible updates. Binding
tables were restored at draws 0, 128, 256 and 384, covering the initial
base and three changes. Trace capture intentionally closed the debug
stream at the first complete submission. Untraced runs recorded all 24
submissions for each of four switch combinations per ABI and matched the
corresponding Iris86 model logs. The DRM model does no GPU execution.
All eight model readbacks had 243,520 mismatches and exit 16.

## Reproduction

From the Command OS root, use the [pinned Mesa base](../README.md) and an
existing private WORK directory. Keep the shared patches available.

```sh
HERE="$PWD/components/intel/mesa/iris87"
rustc --edition 2021 -D warnings "$HERE/../iris67/replay.rs" -o "$WORK/replay"
"$WORK/replay" "$MESA" --export-iris87-bindings "$WORK/mesa"
```

The 80 patches apply and reverse through the Iris86 checkpoint. The
candidate tree is `a5fc23d576002fb632a8467203efd701bca2ef13`. Build
HasVK for each ABI using [the Intel build instructions](../iris67/README.md)
and the exported vulkan.sym. Keep the model out of all hardware packages.

From the private lab87 directory with lab86 adjacent, verify the receipts.

```sh
shasum -a256 -c "$HERE/RESULTS.sha256"
rustc --edition 2021 -D warnings "$HERE/packets.rs" -o packets
./packets . | diff - packets.log
rustc --edition 2021 -D warnings --test "$HERE/hardware.rs" -o hw-tests
./hw-tests
```

## Physical Iris 5100 results

All ten guarded processes passed on HSW14 on December 21 UTC. Both
native mixed-fill clients with both switches enabled submitted 24 times
and verified 1,048,576 words each with zero mismatches. The six
Project 4 processes each checked 200 frames, 13,107,200 pixels and
13,107,200 fill words. Every run returned hash `a3c2b1aa51212b25`
with zero accepted FMA differences on i686 and 240 on x86-64.

| Project 4 queue-to-fence times in µs | i686 median | i686 p95 | x86-64 median | x86-64 p95 |
| --- | ---: | ---: | ---: | ---: |
| Joint V | 273.135 | 352.058 | 256.052 | 342.862 |
| Iris87 fill reuse only | 259.518 | 344.712 | 240.249 | 339.597 |
| Iris87 both switches | 259.932 | 347.997 | 246.280 | 338.025 |

Keep the new empty-table switch disabled. The paired medians with it
enabled were 0.16% slower on i686 and 2.51% slower on x86-64 than with
fill reuse alone. The reduction in commands did not yield a measured
median improvement. Both private modes had lower medians than Joint V
in this slot. Each mode ran once per architecture. GPU samples ranged
from 200 to 500 MHz, and CPU clocks varied. These small differences
need repeated, interleaved measurement before ranking the builds.

The [24 selected Vulkan CTS 1.4.7.1 cases](../iris83/matched/cases.txt)
ran on each architecture with both switches on and an 832 MiB arena.
Each set passed with no skipped, unsupported or failed cases. Both
included ray query level 12 and ray tracing pipeline level 6. Neither
set tested the original i686 level 15 case. Full conformance is deferred.

| ABI | CTS duration | Timeline image case | Peak client bytes | Peak °C |
| --- | ---: | ---: | ---: | ---: |
| i686 | 5.38 s | 343,148 µs | 1,968,394,240 | 53 |
| x86-64 | 4.87 s | 337,567 µs | 2,001,362,944 | 55 |

No thermal stops or memory.high events occurred, and the user OOM
counter did not increase. Both installed inventories verified. The
timeline case stayed within the prior x86-64 range for the smaller
arena. The earlier Joint V reading of 233,276 µs came from another
slot. The four ray workloads accounted for 66.4% and 66.8% of summed
case durations on i686 and x86-64 respectively. The slowest was the
level 12 ray query, taking 1.612 s and 1.390 s.

The [hardware audit](hardware.rs) verifies mapped drivers, outputs and
case identity. The [timing comparison](timings.rs) requires the adjacent
lab83 through lab86 archives. Historical measurements used other slots.

```sh
shasum -a256 -c "$HERE/HARDWARE.sha256"
rustc --edition 2021 -D warnings "$HERE/hardware.rs" -o hw-audit
./hw-audit . | diff - hardware.tsv
rustc --edition 2021 -D warnings "$HERE/timings.rs" -o audit-times
./audit-times | diff - timings.tsv
```
