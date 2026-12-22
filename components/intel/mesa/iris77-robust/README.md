# Iris77 robust output bounds on Haswell

Iris77 robust is an opt-in Mesa 27 HasVK build for Haswell. It combines the
[Iris76 software address translator](../iris76/README.md) with the
[Iris75 grid scheduler](../iris75/grid/README.md). The earlier probe
used a level 12 shader with a smaller loop bound. This probe uses the same
level 15 SPIR-V for every dispatch, including the short control. Iris72
assembled the module from the CTS assembly listing. The listing cannot
establish the original generator metadata.

## Choosing a build

| Replay argument | Compiler setting | When to use it |
| --- | --- | --- |
| [`--export-iris77-runtime`](../iris77/README.md) | `HASVK_HSW_GRID_LANES=1024` | A cooperating ray-query host supplies both input and output windows. The shorter descriptor can constrain the loop. |
| `--export-iris77-robust` | `HASVK_HSW_ROBUST_GRID=1` | A compute pipeline enables robustBufferAccess2. Only stores outside the output descriptor can be skipped. A short input alone does not shorten the loop. |

Both exports build on the Iris76 grid tree
`084bc2aae5141e8b8e4409bca6811b2be00daeb5`. Each adds one patch
that creates its own version of `anv_hsw_grid_nir.hpp`. Use separate
export directories. The runtime build keeps its own probe, settings and
evidence under [iris77](../iris77/README.md).

## What the compiler does

[The NIR pass](robust-grid.patch) recognizes an unsigned, increasing
32-bit induction variable in the outer loop. It must index the only store
directly. That store must write one 32-bit word per element of a runtime
array, at offset zero with a four-byte stride, in a fixed storage binding.
The compiler requires a single-use unsigned break comparison, a constant
limit and a constant positive increment. It checks that the last possible
iteration cannot wrap and the largest possible store fits 32-bit byte
addressing. It rejects atomics, barriers, multiple writes, subgroup
operations, volatile or coherent accesses and unrecognized instructions.

Under [robustBufferAccess2](https://docs.vulkan.org/spec/latest/chapters/shaders.html#shaders-robust-buffer-access2),
stores wholly beyond the descriptor have no effect. The pass inserts an
array length query before the loop and compares the index against the
smaller of that length and the old bound. It leaves other uses of the
literal alone. The pass applies only to the opt-in compute path, excluding
ray tracing pipeline synthesis, unaligned dispatch, partially bound device
configurations and explicit pipeline or stage robustness overrides. The
pipeline key has a separate domain. The compiler does not inspect any
module hash, name, test ID, ray count or expected output.

This only removes a suffix of unobservable work. It does not prove a
program can be replayed on independent windows. The caller still has to
supply disjoint input, provide matching descriptors and synchronize those
windows. The [independent host](window.patch) generates the coordinates
using the global index, binds a 256 MiB input and a 64 MiB output, waits
for completion and checks every word before releasing the pages. The
original shader reads local elements by index and has no other use for
the global position. Its 8 groups of 128 invocations step by 1,024 so a
16,777,216-element window preserves the assignment of work to lanes.

The exact test is a force-opaque instance with the opacity micromap
disabled for intersection. It builds a four-state map but does not test
all the possible opacity outcomes. The separate final-window control
moves alternate origins outside the triangle. A short descriptor then
checks 1,031 outputs and preserves all 16,776,185 out-of-range sentinels
in that same allocation. This distinguishes computed hits and misses
from filling a buffer with the expected opaque result.

## Reproduction

Use a fresh working directory and a Mesa repository containing the base
tree in [replay.rs](../iris67/replay.rs). Run from Command OS.

```sh
p=components/intel/mesa
i=$p/iris77-robust
rustc --edition=2021 -D warnings --test "$p/iris67/replay.rs" -o "$WORK/route-tests"
"$WORK/route-tests"
rustc --edition=2021 -D warnings "$p/iris67/replay.rs" -o "$WORK/replay"
"$WORK/replay" "$MESA" --export-iris77-robust "$WORK/mesa"
patch -o "$WORK/grid.cpp" "$p/iris74/rays.cpp" < "$p/iris75/grid/probe.patch"
patch -o "$WORK/window.cpp" "$WORK/grid.cpp" < "$i/window.patch"
patch -o "$WORK/pipeline.cpp" "$p/iris72/pipeline.cpp" < "$i/pipeline.patch"
rustc --edition=2021 -D warnings --test "$i/verify.rs" -o "$WORK/tests"
"$WORK/tests"
rustc --edition=2021 -D warnings "$i/verify.rs" -o "$WORK/verify"
```

Build both Linux HasVK targets as for Iris76. Compile the two C++17
probe programs with float contraction disabled, the exported Mesa include
and src/intel/vulkan_hasvk paths and the matching Vulkan loader. Use
the Iris76 host backing and 64-bit translator settings with region bits
26, a 768 MiB arena, streaming maps, no on-disk pager and no shader disk
cache for the window runs. Set `HASVK_HSW_ROBUST_GRID=1` and
`HASVK_HSW_GRID_TRACE=1` before launch. Run the window executable with
`sample` before `full` in separate directories containing the reassembled
`15.spv` with SHA-256
`a2eb6c2445b21aff637248b983e83e947bd433e51b4022f79a18d3fd9c06f178`.
Use the shared lock, AC power, cooling and the hardware watchdog.
The window and pipeline hosts are independent programs. No CTS source,
SPIR-V or executable is patched.

For compiler checks, run the pipeline probe with the reassembled level 13,
14 and 15 modules on the M5 guest with the Intel no-op DRM shim and
`INTEL_DEBUG=cs`. Repeat with the optimization disabled, then with the
unmodified Iris72 pipeline program that omits robust access. Compile
[loop.comp](loop.comp) using glslangValidator with `-V --target-env vulkan1.2`
and one define from REGULAR, OFFSET, PREFIX, ATOMIC, BARRIER, DOUBLE,
VECTOR, OVERFLOW, WRAP, VOLATILE or COHERENT. Validate each module with
spirv-val and pass its path three times to the pipeline probe.
These checks only compile pipelines.
The OVERFLOW and WRAP controls must never be dispatched.

## Checks and limits

The 73-patch export produced Mesa tree
`6a728cab7bfef6b9e5beddd43270693bbdf42cda`. Reversing the series recovered
the base tree. The default 59-patch replay remains separate. The M5 build
inputs for the modified sources and the scheduler matched the export.
Both Intel targets compiled all three reassembled shaders through the new
path. With the option off or robust access missing there were no pass
markers. Both targets optimized REGULAR and left all ten negative
controls alone. The input and output probes use the same 64-bit virtual
address mode, with 32-bit Haswell hardware accesses.

The [original CTS host](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/modules/vulkan/ray_query/vktRayQueryOpacityMicromapTests.cpp#L1015-L1170)
requires a single 16 GiB input, a 4 GiB output and large host vectors.
The first request precedes shader dispatch. The reported buffer and
storage range limits are 1 GiB. A compiler change cannot make that
[buffer request](https://docs.vulkan.org/refpages/latest/refpages/source/VkBufferCreateInfo.html)
fit. The i686 build has a further host-side problem. The size expression
wraps to zero and the C++ vectors exceed their maximum lengths.
There is no extended i686 execution claim. See the
[addressing and indexing analysis](../iris76/README.md) for the
distinction between virtual addresses and descriptor indexing.

No API limits or default selections were changed. This work is targeted
testing only. It does not qualify the full Vulkan implementation.

## Independent Iris 5100 results

| Check | x86-64 | i686 |
| --- | --- | --- |
| Final-window sample | 16,777,216 passed | 16,777,216 passed |
| Mixed control | 8,388,608 hits and as many misses | Same |
| Short output descriptor | 1,031 checked, 16,776,185 untouched | Same |
| Full grid using the reassembled level 15 shader | 64 windows passed | 64 windows passed on retry |
| Checked outputs per full run | 1,073,741,824 | 1,073,741,824 |
| Last monitor sample in successful run | 45.879 s | 49.635 s |
| Peak CPU package temperature in successful run | 79 °C | 76 °C |
| Project 4 dither probe | 200 frames passed | 200 frames passed |

The first i686 full run stopped at 90 °C after 61 complete windows
with no final verdict. Its log is preserved under `b/thermal/full-32`.
The retry started over with the same binaries and all inputs. Its process
scope used a 40% CPU quota and a 190-second timeout. The other runs had
a 70% quota and a 105-second timeout. Both used CPU 0 for the child,
2,900 MiB of memory, no swap, a fan target of 6,199 RPM and the same
90 °C stop. The timings include preparation and checking and should not
be used as a speed comparison.

Both Project 4 runs used the previously extracted shaders and optimal
image layouts. Each checked 13,107,200 pixels and the same number of
fill words. The hash was `a3c2b1aa51212b25` on both. The floating-point
comparison reported 240 FMA differences on x86-64 and zero on i686,
as it did on Iris76 B.

## Address checks and original runner

The GPU copy and atomic probes each executed 128 submissions and
verified 8,388,608 invocations per ABI. The addresses crossed from
`0x00001234ff010000` to `0x0000123500010000`. These are translated
addresses within a 96 MiB allocation. A separate failed launch in
`b/args/cross-64` used an older executable without the repeat argument.
It exited before loading the driver. The successful runs used the
hashed [Iris76 program](../iris76/cross.cpp) with `gpu repeat`.

| Unmodified Vulkan CTS 1.4.7.1 | x86-64 | i686 |
| --- | --- | --- |
| Level 12, streaming | Pass | Pass |
| Level 13, streaming | Pass | Pass |
| Level 14, extended | ResourceError at 4 GiB | Not run |
| Level 15, extended | ResourceError at 16 GiB | Not run |
| Level 15, regular | NotSupported | NotSupported |
| 66 ray tracing cases | 65 passed, 1 unsupported | Same |
| 277 Vulkan cases, legacy dithering v2 | 266 passed, 11 unsupported | Same |
| Same 277 cases, legacy dithering v1 | 273 passed, 4 unsupported | Same |

Every case matched Iris76 B under the corresponding profile. Level 15
is the one unsupported ray tracing case. Eleven Vulkan tests require
exactly version 1 of legacy dithering and four require at least version 2.
The two settings together covered all 277. Neither setting passed all of
them alone. The extended profile's two errors are separate from these
regression lists. Both returned `VK_ERROR_OUT_OF_DEVICE_MEMORY` before a
dispatch. No test was reclassified as passing.

Use the [Iris76 profiles](../iris76/README.md) with the new compiler
option enabled and streaming maps only for the individual stream and
extended cases. The latter use 30 region bits and a 1,024 MiB arena.
The regular level 15 check and the regression lists use 26 region bits
and 768 MiB. The two address probes and the level 12 and 13 controls
use 26 region bits and 256 MiB. The trace layer records Vulkan calls
for individual CTS cases. The six regression runs omit that layer.

## Verify the private evidence

Set LAB77 to the `lab77` evidence directory with the sibling `lab76/b`
baseline. The runtime export uses a separate `lab77-grid` directory.
The SHA-256 manifest covers the input modules, libraries, test programs,
compiler and hardware records. The temporary Intel copy was removed
after matching 150 files to their local copies. The installed driver
checksums matched before and after testing.

```sh
manifest="$PWD/$i/RESULTS.sha256"
(cd "$LAB77" && shasum -a 256 --quiet -c "$manifest")
"$WORK/verify" "$LAB77" full
rustc --edition=2021 -D warnings --test "$i/compare.rs" -o "$WORK/compare-tests"
"$WORK/compare-tests"
rustc --edition=2021 -D warnings "$i/compare.rs" -o "$WORK/compare"
"$WORK/compare" "$LAB77" --regression
```

The comparison reports whether the observed results match the recorded
statuses, including the two allocation failures. A successful comparison
does not imply a CTS pass.
