# Iris 5100 level-15 opacity queries

The physical Iris 5100 passed the entire targeted ray list in a separate
batched build of the tests on December 20, 2026. The unmodified run
still has one unsupported case. The driver is the opt-in [Iris69 Z](../iris69/README.md)
library on both paths. The installed Iris68 E package and the original
test executables are unchanged. Full conformance remains deferred.

| Targeted workload | x86-64 | i686 | Evidence |
| --- | ---: | ---: | --- |
| Original ray list on Z | 65/66 | 65/66 | 46 of the 47 earlier skips now pass |
| Same ray list, batched runner | 66/66 | 66/66 | All 47 covered in the experiment |
| Original Vulkan list, revision 2 | 266/277 | 266/277 | 34 of the 45 earlier skips pass |
| Original Vulkan list, revision 1 | 273/277 | 273/277 | 42 of the 45 earlier skips pass |
| Original Vulkan list, union | 277/277 | 277/277 | All 45 covered across two runs |
| Project 4 shader before and after | 400 frames | 400 frames | Same image hash in all four runs |

The [original results](../iris69/Z.sha256) and [new results](RESULTS.sha256)
are separate. The Vulkan rows were rechecked from saved physical logs.
Of the 45 new Vulkan passes, 31 are shared, 11 require revision 1 and
three require revision 2. One additional revision-2 case already passed
on Iris68 E. There is no single 92/92 result from an unmodified runner.

## Why the original run skips a case

The [Khronos test](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/modules/vulkan/ray_query/vktRayQueryOpacityMicromapTests.cpp#L1015-L1036)
requests one origin and one output for each of 4^15 subtriangles.
That is 16 GiB and 4 GiB in single storage buffer ranges. This device
reports a 1 GiB maximum. A 32-bit process also cannot represent either
allocation in `size_t`. The [descriptor limits](https://docs.vulkan.org/refpages/latest/refpages/source/VkWriteDescriptorSet.html)
apply to this profile. The recorded unmodified test stops earlier, at the
advertised four-state level of 12. Keep that skip in the unmodified counts.

## Batched experiment

[windows.patch](windows.patch) changes one C++ test file in a separate build
of Vulkan CTS 1.4.7.1. The cap is 1,048,576 rays per compute submission.
At level 15, each of the 1,024 submissions reuses 16 MiB of origins and
4 MiB of results. The CPU computes the original centroids and expected
states in global index order. The GPU retains the original map and
acceleration structures. Each submission uses the original 1,024 shader
invocations and a local loop bound for the current window.

The test waits for queue completion before reading back and reusing memory.
The output starts at an invalid value in every batch. Every ray is compared
and failures count even after the first 16 diagnostics. The C++ test
records all three observed classes. The [Rust reference](reference.rs)
independently derives the class totals from the EXT seed sequence and
packed bits for the three compute variants. This catches a wrong map or
flag configuration alongside the per-index C++ check. The original target
disables the map and forces opaque hits, so it cannot validate mixed
opacity by itself.

## Standalone level-15 results

The Command OS MacBook Pro ran all three variants on the physical
Iris 5100 (PCI 8086:0a2e). Each row shows the counts from a single run.
The x86-64 and i686 counts were identical and matched the independent
reference. Every row checked 1,073,741,824 results with no mismatches.
The durations include test setup, readback and CPU work.

| Flags and seed | Misses | Candidates | Opaque hits | x86-64 | i686 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Original target, 1614676838 | 0 | 0 | 1,073,741,824 | 57.26 s | 64.19 s |
| Force two states, 1614676638 | 536,890,610 | 0 | 536,851,214 | 77.36 s | 75.40 s |
| All four states, 1614675998 | 268,421,800 | 536,886,610 | 268,433,414 | 75.21 s | 73.37 s |

The original runner and the batched runner also each passed all 12
comparison cases per ABI at levels 9 through 12. The batched runner
passed all six cases per ABI at levels 13 and 14. The original runner
records `NotSupported` for the level-15 target. Only the adapted build
exercises the larger profiles. Do not include adapted passes in the
unmodified totals or in a conformance submission.

## Build and run privately

Start with a separate source copy at
`0d18b347943e5e843529a05c95220e27fe30c538` and the dependencies matching
that checkout. Use a new build directory for each ABI. Preserve the original
test installation and archive. Set `HERE` to this directory.

```sh
git -C "$COPY" apply --check "$HERE/windows.patch"
git -C "$COPY" apply --whitespace=error "$HERE/windows.patch"
cmake -G Ninja -S "$COPY" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release \
    -DDEQP_TARGET=wayland -DCMAKE_TOOLCHAIN_FILE="$INTEL_TOOLCHAIN"
cmake --build "$BUILD" --target deqp-vk
rustc --edition=2021 -O "$HERE/check.rs" -o "$WORK/check"
"$WORK/check" --lists "$WORK/new-lists"
```

The M5 Linux guest used the pinned Ninja compile and link commands on
a private copy of the one translation unit and its ray-query archive.
Unmodified rebuilds matched both original objects and both linked
executables byte for byte. The i686 build uses `-msse2 -mfpmath=sse`.
The adapted executables were stripped with the corresponding GNU target
tool and verified after transfer. A second build from a fresh directory
first differed because the source path is embedded in the object.
Using `-ffile-prefix-map=$COPY=/var/tmp/iris67-unify/iris70/src` for that
file reproduced both objects, both linked binaries and both stripped
executables byte for byte. Reversing the patch recovered the original
source. Toolchain changes can change digests.

Use the isolated [Z profile](../iris69/README.md#sphere-traversal-and-deeper-maps-on-z)
and the GPU guard. Use the standard 768 MiB arena with `original.txt`
and the unmodified executable. The adapted executable alone uses
`HASVK_STREAM_MAPS=1 HASVK_HSW_ARENA_MIB=1024` and its own shader cache.
Run only the generated lists. Other tests, including vertex and ray-generation
workloads, can still request large single ranges. Never enable this
experimental profile globally. Both profiles use the same per-ABI Z library.
Use one fresh result directory for each group and ABI. The verifier
requires the specific binaries and results format used in this experiment.

## Recheck the records

Use the private results root containing the Iris68 and Iris69 runs and
`lab70`. The M5 copy is under `iris67/lab70/audit-set` in the Intel build
workspace. Keep the executables, raw logs and generated reports out of Git.

```sh
cd "$RESULTS"
shasum -a 256 --quiet -c "$HERE/../iris69/Z.sha256"
shasum -a 256 --quiet -c "$HERE/RESULTS.sha256"
cmp "$HERE/windows.patch" lab70/windows.patch
rustc --edition=2021 -O --test "$HERE/check.rs" -o "$WORK/test-check"
"$WORK/test-check"
"$WORK/check" --matrix . > "$WORK/cases.tsv"
cmp "$WORK/cases.tsv" lab70/cases.tsv
```

The verifier checks result IDs, all statuses, the exact reason for the
original skip, process exits, GPU activity, binary hashes recorded at
launch and all 21 standalone distributions per ABI. The full ray list
must pass every case. Two EXT queries also emit counters in that list.
The four KHR queries use a different, unmodified translation unit.

The Project 4 check replays the linked dither shader, without launching
the game. The 200-frame checks all produced `a3c2b1aa51212b25`.
The probe logged the same 240 permitted fused multiply-add rounding
differences on x86-64 before and after. It recorded none on i686.
The i686 median went from 505 to 1,108 μs. In the first run 116 of
141 clock samples were 450 or 500 MHz. All 200 samples in the second
were 200 MHz requested and actual. Three earlier Z controls at 200 MHz
took 1,073 to 1,098 μs. The clock difference precludes a speed comparison.

Peak package temperature across these runs was 74 °C. No thermal stop
occurred. The cgroup OOM kill count stayed at 35. All 17 hashes in the
installed graphics manifest still matched at handback.

## Notices

The patch modifies VK-GL-CTS ray query tests, copyright 2022 The Khronos
Group Inc. and NVIDIA Corporation. The independent Rust counter follows
the random sequence in deRandom.c, copyright 2014 The Android Open Source
Project. See the [Apache 2.0 license](LICENSE-2.0.txt).
