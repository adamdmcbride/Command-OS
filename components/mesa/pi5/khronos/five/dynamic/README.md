# Dynamic rasterizer discard in V3DV

This private trial addresses independent SSBO writes and unused-result
atomic operations from vertex and geometry shaders on Pi 5. Keep the
installed provider and both shader caches untouched. The test has no
window, benchmark, boot, feature override or installation step.

## The defect and scope

The [static fix](../../../perf/bundle/standards-1219/focus/defaults/vk/static-discard/discard.patch)
chooses the binning program for stores when the pipeline cannot
rasterize. A pipeline using VK_DYNAMIC_STATE_RASTERIZER_DISCARD_ENABLE
can rasterize. It previously shared an executable key with ordinary
rendering and generated those stores only in the render pass. Setting
discard dynamically can prevent that pass from running.

[discard.patch](discard.patch) gives the dynamic pipeline a separate
key and executes those writes in binning for either dynamic value.
The draw still controls rasterization, including fragment side effects.
The scope excludes atomics with a consumed return value and cases where
a stage depends on a side effect for its own output. Check those paths
separately. This change does not alter the API version or any limits.

## Reproduce the compiler comparison

Start from the exact Mesa tree used for [8bb810b7](../../../perf/lanes/grouping/DRAW.md).
Use private copies of [probe.cpp](../../../perf/bundle/standards-1219/focus/defaults/vk/static-discard/probe.cpp)
and draw.cpp, read.rs, flight.vert, flight.frag, flight.geom and live.hpp
from [grouping](../../../perf/lanes/grouping). Place the copies at the
root of a private source tree alongside src. Verify the eight input
hashes with `sha256sum -c before.sha`. Apply discard.patch, probe.patch
and draw.patch with `git apply`. Check after.sha. Reverse them with
`git apply -R` and check before.sha again. Production sources are
unmodified outside the private test.

The M5 directory is command-os/work/five21.beeYzLxq. In dynamic/dy2.display
the control and restored library matched the physical provider's SHA-256
8bb810b789f5e76a95b8e142392beab5c00316cb9fe2f5bf70da1c64f21e9a37.
The single-patch candidate is dev.so, SHA-256
6373abfde9945959665b86e90762de860ba558f912ef369af3a6ec75f3a6de45.
The initial attempt stopped at VM memory admission. The completed run
used a private 4 GiB scope with a 4.5 GiB available-memory check.
The SDK overlay and scratch mounts were released.

Use glslangValidator -V followed by spirv-val on static-discard/atomic.vert,
static-discard/empty.frag and grouping/point.geom. The output names are
atomic.spv, empty.spv and point.spv. Build the patched probe as C++17
against Vulkan-Headers 1.4.363 and loader a77b2e6d. Without DRM devices,
use one explicit ICD at a time, MESA_SHADER_CACHE_DISABLE=true and the
V3D no-op shim 02098359. Collect stdout as ARM.STAGESTAT.N and its
separate stderr with suffix .err. ARM is base, candidate or reverse.
Invoke `./probe STAGE STAT` for vs and gs, 0 and 1, N from 1 to 2.
The shim's GET_PARAM 4096 message is expected only in this experiment.

```bash
rustc --edition=2021 -Dwarnings verify.rs -o "$OUT/verify"
"$OUT/verify" "$OUT/transcripts"
```

The 24 runs created 168 pipelines. Each repeated ordinary and dynamic
modes around two static discard modes. Dynamic pipelines used both
initial values for the ignored static field. [verify.rs](verify.rs)
checks exact static code and keys, repeats, rollback, key separation,
the two address writes and one data write from the application, and
extra statistics traffic in binning. The ordinary render path and both
static discard controls were unchanged. Both dynamic values now share
a distinct key. The negative checks reject the old routing, a missing
address or data write, an aliased key and a truncated receipt. These
instruction checks do not measure execution.

## Draw through one dynamic pipeline

Apply [draw.patch](draw.patch) to the private grouping files. Follow the
[draw build](../../../perf/lanes/grouping/DRAW.md) with the updated shaders,
the unchanged observer, GROUP_BOUNDED and GROUP_GRID. For the independent
software run also set SOFTWARE_REFERENCE. Use `rustc --edition=2021
-Dwarnings --cfg draw -O -C strip=symbols read.rs -o reader`.
The no-device recorder uses neither C++ define. See client.sha and
compiler.sha for the M5 digests.

The descriptor spans 3,072 bytes at offset 4,096 in a 65,536-byte buffer.
Each draw uses a different combination of instances, query state and
discard state. Draws 1, 4, 5, 8 and 9 discard. Every VS invocation and
every GS input triangle writes a unique tag and atomically increments a
separate word once. The FS must leave all 256 hit counts and 256 masks
zero on discard and cover every pixel with every instance otherwise.
All other words, including gaps and guards, are checked. Each enabled
query must report three IA vertices and VS invocations per instance,
one IA primitive, GS invocation and GS primitive per instance and either
zero or 256 FS invocations per instance for these triangles.

M5 pair1.dynref used ARM64 lavapipe c358e5a7. Two runs matched all
163,840 words and five query tuples each. Corrupting the first vertex
count word failed at index 1536 on draw 1. Corrupting query VS failed
on draw 2. The reader rejected software in hardware mode. The test
also refused wrong input, EOF and a device-free hardware launch.

For operator review only, preserve all of the previous drawfix01
supervision, separate immutable driver mappings and an empty cache.
Use pair1.dynref/device with the absolute sealed library path as the
only argument. Require the previous V3D identity lines followed by
`READY discard count=10 queries=5 bytes=65536` on stderr. After the
independent checks, send one G within eight seconds. Keep 250 ms per
hardware fence and 15 seconds overall. Validate separate stdout and
stderr via `pair1.dynref/reader hardware OUT ERR`, exit status, 13
clean reset observations, bin/render/CSD growth and cleanup separately.
Retain any refused gate or wrong word. No physical result is implied.

## Same shaders with V3DV

M5 rt1.root rebuilt the no-device recorder and matched its digest and all
three SPIR-V digests against pair1.dynref. In control, candidate,
candidate, control order every recording completed, with ten identical
helper CSD packets per run. The four statistics addresses 2, 3, 4, 7
each appeared once. Stage instruction counts in the V3D compiler log
changed as follows.

| Variant | Control | Candidate |
| --- | ---: | ---: |
| VS render | 39 | 31 |
| VS bin | 106 | 115 |
| GS render | 58 | 54 |
| GS bin | 350 | 358 |
| FS | 101 | 101 |

The M5 never submits to a GPU. This confirms changed code generation
and preserved query setup. A physical comparison must establish actual
write counts and performance.
