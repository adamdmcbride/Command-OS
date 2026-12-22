# Iris 5100 targeted HasVK bring-up

**Current candidate** [Z](#sphere-traversal-and-deeper-maps-on-z) restores
91 of 92 across two profiles. Its [independent level-15 check](tiles/README.md)
passed on both architectures. Neither profile is a desktop default.

Build G is a private, opt-in extension of [Iris68 D](../iris68/RESULTS.md).
The M5 Linux guest built i686 and x86-64 libraries. The 2013 MacBook
Pro ran the tests under Command OS on PCI 8086:0a2e. The desktop default
and existing Iris68 packages stay unchanged.

## Reproduce the sources

Run from the Command OS repository with an existing Mesa Git object store
containing the [base](../README.md) and a fresh export destination.

```sh
rustc --edition=2021 components/intel/mesa/iris67/replay.rs -o "$WORK/replay"
"$WORK/replay" "$MESA" --export-iris69 "$WORK/mesa-g"
```

The verifier checks all 61 patches and reverses them back to the original
tree. G is `71310ab0d8c45061bfa5a1bb048a11ba073705ba`. All 11,941
exported files matched the build source. Use the same HasVK cross-build
as Iris68 D. The two libraries and their hardware receipts are pinned
in [G.sha256](G.sha256). Keep the private archives outside Git.

## Scope

* D16/S8 uses separate 16-bit depth and 8-bit stencil planes. Signed
  three-channel BGR sampling preserves channel selection when padded.
* The Haswell builder reads three signed normalized RGB components at
  8 or 16 bits per component without fetching a fourth. Host builds
  unpack the input with Mesa's format helpers.
* `HASVK_HOST_AS=1` builds balanced binary trees on the CPU in the GPU
  encoder's layout. The Iris still performs traversal. The implementation
  maps bounded slices of coherent arena allocations on both ABIs,
  rebuilds on update and supports synchronous property, copy, compaction
  and serialization operations. It does not provide asynchronous execution.
* `HASVK_CONTIGUOUS_BINDS=1` accepts an initial whole-buffer arena binding.
  Common Vulkan queue handling supplies waits, signals and a fence. The
  experimental switch is restricted to this test profile. It cannot support
  sparse images, disjoint mappings or rebinding and must stay off in
  normal use.
* `HASVK_VIEWPORT_BIAS=1` converts FLOAT units for fixed depth targets
  and uses post-clip translation for constant offsets on D32. Slopes
  remain in the setup unit. Combined nonzero slope and constant where
  subtracting the constant reverses the clamp direction is still open.
* `HASVK_PACKED_ALPHA=1` uses renderable 4444 and 5551 storage for
  optimal images. BLORP rotates 16-bit texels on raw copies. Its wider
  copy optimization is disabled only for conversion. Host copies and
  mutable reinterpretation need separate qualification.
* `HASVK_GENERAL_ATTACHMENTS=1` keeps auxiliary state for color-only
  GENERAL attachments, retaining conservative resolves for images that
  can be read in other ways. GENERAL performance parity across workloads
  remains unproven.

Use these flags and `HASVK_RT_PIPELINE=1` only in the test process.
This partial implementation must not be advertised as broad extension
support to normal applications. No version override or software Vulkan
driver was used.

## Targeted results

Replayed [the unchanged Vulkan and ray-tracing lists](../iris67/tests/lists)
using VK-GL-CTS 1.4.7.1 at `0d18b347943e5e843529a05c95220e27fe30c538`.
The following counts are per architecture. The two ABIs match case by case.

| Original list | Previous passes | G passes | New | Unsupported | Failures |
| --- | ---: | ---: | ---: | ---: | ---: |
| Ray tracing and queries | 19 | 49 | 30 | 17 | 0 |
| Vulkan | 232 | 260 | 28 | 17 | 0 |

The 30 include 21 contiguous bindings and nine CPU builds. The 28 include
seven depth/stencil copies, two sampling tests, three feedback-loop
cases, 13 depth-bias cases and three dithering cases. The
[34 remaining IDs](tests/g-skips.txt) include 16 opacity micromaps, one
linear swept sphere, four descriptor heaps, two stencil exports and
11 revision-1 dithering tests. The [CTS revision check](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/modules/vulkan/renderpass/vktRenderPassDitheringTests.cpp#L307-L318)
rejects revision 2 for the last group. Only dynamic rendering registers
revision-2 tests. The 11 [equivalent workloads](tests/v2.txt) pass inside
the 282-case group below. They do not change the original outcomes.

| Supplemental targeted executions | Passes per ABI |
| --- | ---: |
| Depth bias | 576 |
| Revision-2 dithering | 282 |
| Packed image copies | 36 |
| Host operations, empty inputs, updates and formats | 119 |
| GPU builds using signed normalized RGB | 12 |

These tests overlap the original lists. Full conformance is deferred.
Build A had a 32-bit timeline synchronization mismatch on the fragment
image case. It passed three isolated runs on A, three on Iris68 E and the
later F and G batches. Its root cause is unresolved. Build E failed 32
packed copies and 57 dithering cases per ABI before the rotation fix.

The [Project 4 probe](../iris67/tests/game.cpp) checked 200 frames per run
with the same shader binaries and expected hash `a3c2b1aa51212b25`.
The regular run and three pairs of layout runs per ABI all passed. Both
explicit layouts request the unified-layout feature. The paired runs
alternate order. Median of three per-run medians in microseconds follows.

| ABI | GENERAL | Optimal |
| --- | ---: | ---: |
| x86-64 | 1174.287 | 1120.069 |
| i686 | 1098.067 | 1103.856 |

The probe measures draw, fills, transfer and fence wait together. It cannot
establish performance parity for attachment-only clears. The guard checked
AC power, active i915 buffers, the requested library, fan speed and thermal
stops. The maximum observed package temperature on G was 73 °C.

## Verify private receipts

```sh
here="$PWD/components/intel/mesa/iris69"
rustc --edition=2021 --test "$here/audit.rs" -o "$WORK/audit-tests"
"$WORK/audit-tests"
rustc --edition=2021 "$here/audit.rs" -o "$WORK/audit"
(cd "$RESULTS" && shasum -a 256 -c "$here/G.sha256")
"$WORK/audit" "$RESULTS" g
```

The audit parses QPA records directly. Missing IDs, repeated IDs, a lost
baseline pass, an unexpected skip, a non-passing supplemental run, changed
frame hashes or a mismatch between architectures fail verification.

## Build J, EXT opacity micromaps

Select `--export-iris69-omm` for patch 62, tree
`2a59dbd9d1b60832220654512025743501e09839`. The 11,942 files matched
the source on the M5. The [patch](opacity.patch) adds an opt-in GPU
builder, storage in triangle leaves, barycentric indexing, two-state
and four-state classification, and instance and ray overrides.
`HASVK_OPACITY_MAPS=1` requires the pipeline experiment enabled. Keep
each profile in a separate `MESA_SHADER_CACHE_DIR` or disable the cache.
The EXT limit is subdivision level 8. Standalone micromap copies and
property queries, capture/replay and host builds of micromaps remain
unqualified. Keep this out of the system ICD.

The first implementation failed pipeline creation on 28 of the 112
extra tests per ABI. The compiler was missing the capability shared by
the EXT and KHR force-two-state flag. After the compiler fix, both
architectures passed the seven [original EXT cases](tests/micro.txt)
within the level limit and all 112 [supplemental cases](tests/opacity.txt).
The original RT list reached 56/66 and Vulkan remained 260/277. There
were zero failures and [27 unsupported](tests/j-skips.txt). All 1,025
prior supplemental checks and all 14 frame runs also passed. Peak
package temperature was 71 °C. Verify [J.sha256](J.sha256) and run
the audit with tag `j`.

The remaining EXT level-15 test builds [one vec4 origin per ray](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/modules/vulkan/ray_query/vktRayQueryOpacityMicromapTests.cpp#L1015-L1028).
The [subdivision count](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/framework/vulkan/vkRayTracingUtil.hpp#L1079-L1082)
is 1,073,741,824, requiring a 16 GiB storage buffer for origins alone.
That exceeds the Haswell arena, the storage buffer range and the host's
8 GiB RAM. A tiled stress test would be a separate workload.

## Builds P and Q, KHR micromaps and both dither revisions

| Export | Tree | Hardware checks |
| --- | --- | --- |
| `--export-iris69-address` | `70ad1f8f9f19a5917e5f54851b90057317888ba5` | [P](P.sha256) |
| `--export-iris69-legacy` | `46a8b83fae25302801c3d03b457bc39efe043fe6` | [Q](Q.sha256) |

The M5 replayed 63 and 64 patches respectively, in both directions.
All 11,943 source files matched in each export. Extend the J environment
with `HASVK_ADDRESS_COMMANDS=1`. Keep Q in revision 2 by default and
set `HASVK_DITHER_V1=1` only in a separate process with a fresh cache
when testing revision 1. The audit accepts tags `p` and `q`.

The [address patch](address.patch) maps address commands to existing
Vulkan buffer and image commands through a device-owned arena view. The
view survives recorded bindings. Only contiguous backing in the Haswell
arena is covered. Draw, feedback and conditional paths still need their
own tests. The KHR opacity map is an address-backed acceleration structure
with a referenced record. A four-state lossy build may retain the exact
values. Pipeline creation initially failed in three ray queries because
the compiler lacked [the KHR execution mode](https://github.khronos.org/SPIRV-Registry/extensions/KHR/SPV_KHR_opacity_micromap.html).
Both ABIs now pass the eight original KHR cases, including 16,777,216 rays
at level 12, and all 120 extra KHR cases. The EXT limit stays at level 8.

The [926 address cases](tests/dac.txt) found 88 failures in indirect
compressed uploads. All 88 also failed in the earlier core path. A
diagnostic build returned VK_ERROR_MEMORY_MAP_FAILED from the CPU write
of the indirect command table. The first compatible memory type was
device-local only. Selecting a coherent, host-visible type fixed all
88 core copies and three one-case cold controls per ABI. In P and Q the
address group recorded 489 passes and [437 skips](tests/dac-skips.txt)
per ABI. Of those, 420 require unsupported compressed formats, 13 require
other format support, two require sparse residency and two require
maintenance11. These counts are separate from the two original lists.

The [legacy patch](legacy.patch) selects revision 1 at physical device
creation. It moves dithering selection from pipeline creation to the
per-draw blend state, including inherited rendering. Revision 1 and
revision 2 cannot be advertised together by a single physical device.
The original lists are unchanged.

| Per ABI | Pass | Unsupported | Fail |
| --- | ---: | ---: | ---: |
| RT, P and Q, standard profile | 64 | 2 | 0 |
| Vulkan, P and Q, revision 2 | 260 | 17 | 0 |
| Vulkan, Q, revision 1 | 267 | 10 | 0 |
| Vulkan, Q, union of both runs | 271 | 6 | 0 |

The revision-1 run restores all 11 v1 IDs and skips four v2 IDs. The
verifier requires exactly those changes. Q passes the 470 revision-1
tests, the 282 revision-2 tests and all Project 4 frame hashes. Across
both revisions, 84 of 92 previously unsupported cases passed on each
ABI. Eight [cases remain](tests/v1-skips.txt) at this point. The audit
also reports the 73/92 single-profile result. Peak observed package
temperatures were 72 °C on P and 73 °C on Q. Neither build is promoted.

## Host descriptor heaps on S

Use `--export-iris69-heap` for the 65-patch replay through
`57ec32aedfa3b2051ad9c8b0a2175e41be8b6a95`. The M5 compared all
11,945 files and reversed to the initial tree. S adds
`HASVK_HOST_HEAPS=1 HASVK_HSW_ARENA_MIB=768` to Q.
The [heap implementation](heap.patch) translates bounded compute
descriptors from coherent mapped memory at command recording. It uses
fixed offsets from SPIR-V, retained device views, storage and uniform
buffers, registered border colors and embedded samplers. GPU updates,
graphics heaps, unbounded indexing, capture and nonembedded samplers
are outside this implementation. Keep it opt-in.

The first run R passed the [four individual cases](tests/heaps.txt)
and both 470-case lists. Its combined revision-1 run stopped at case
190 with exit 137 on 64-bit and device loss followed by exit 139 on
32-bit. The cause is unconfirmed. Both post-checks on Q passed.
S used the same binaries with the 768 MiB arena. Its cgroup OOM kill
counter stayed at 35, peak temperature was 72 °C, and the verifier
checked all [S receipts](S.sha256) using tag `s`.

Per ABI, S passed 64/66 ray cases, 264/277 Vulkan cases on revision 2
and 271/277 on revision 1. The union of the two Vulkan runs was 275/277.
That restores 88 of 92 across profiles, 77 with revision 2 alone.
The [remaining four IDs](tests/heap-skips.txt) are unsupported. No original
case failed on S. All 14 Project 4 runs matched the expected frame hash.
No system default changed.

## Stencil on V

Use `--export-iris69-stencil` and add `HASVK_STENCIL_SPLIT=1` to S.
The M5 verified 66 patches forward and reverse and compared 11,945
source files at `5ef9972ba3a5585b700bb18aef9c3212a012856b`.
The [patch](stencil.patch) handles the direct, stencil-only replace
path. It predicates 16 draws on the fragment result, updating one bit
at a time through the fixed-function write mask. This path is expensive
and does not cover general export, indexed or indirect draws, early
tests, shader side effects or self-dependencies requiring a fresh read
of an earlier pass. Leave it private. T and diagnostic U failed both
64-bit image comparisons. U showed no outputs when deciding whether to
lower, although the backend later saw a stencil result. V gathers the
shader information first. Both [isolated cases](tests/stencil.txt) and
their counterparts in both lists passed on both ABIs.

| Original list, per ABI | Pass | Unsupported | Fail |
| --- | ---: | ---: | ---: |
| RT | 64 | 2 | 0 |
| Vulkan, revision 2 | 266 | 11 | 0 |
| Vulkan, revision 1 | 273 | 4 | 0 |
| Vulkan, union across both revisions | 277 | 0 | 0 |

The [V receipts](V.sha256) and audit tag `v` cover all 14 Project 4
runs, both lists and the supplemental groups. Peak temperature was
72 °C. OOM kills stayed at 35. This covers 90/92 across profiles or
79/92 with revision 2. The [two remaining IDs](tests/stencil-skips.txt)
are ray cases.

## Sphere traversal and deeper maps on Z

Replay with `--export-iris69-sweep`. The M5 compared all 11,947 files
at `7ae08ed2172d7b88f408dfb3e04548073732235a` after 67 patches, checked
the reverse replay and reproduced both driver binaries byte-for-byte.
For the standard targeted runs Z adds `HASVK_SWEEP=1 HASVK_DEEP_MAPS=1`
to V. Keep these switches scoped to the private runs. The ordinary CTS
profile stops at subdivision level 12. Use a fresh cache for each
different profile.

The [sweep patch](sweep.patch) computes bounds on the GPU, then builds
the common BVH and links each leaf to its two inline endpoint records
by relative offset. The link remains valid after a BLAS copy. The NIR
lowering solves for intersections with a variable-radius wall and clips
the two spheres to the exposed caps. It handles the
[successive indexing rule](https://docs.vulkan.org/refpages/latest/refpages/source/VkRayTracingLssIndexingModeNV.html)
and the [start of each chain](https://docs.vulkan.org/refpages/latest/refpages/source/VkRayTracingLssPrimitiveEndCapsModeNV.html).
NIR and SPIR-V now carry the ray-query predicates and closest-hit
classification separately. The first W run failed at device creation.
The custom device required the extension name for the existing descriptor
indexing path. X exported it under the experimental profile and passed
the original case. Y added two-component positions. Z splits the copy of
large micromaps across workgroups.

The [original swept-sphere ID](tests/sweep.txt) includes the words
`use_hit_object`. The [test generator](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/modules/vulkan/ray_tracing/vktRayTracingLinearSweptSpheresTests.cpp#L853-L883)
takes the ray-query branch first. This does not establish hit-object
support. The [52 controls](tests/sweepextra.txt) exercise ray queries,
closest-hit shaders, 2D and 3D endpoints, both radius precisions, BLAS
copies, lists, chains and uncapped segments. The experimental builder
rejects updates and nonzero input offsets. General hit attributes,
procedural any-hit paths, other culling modes and degenerate geometry
still need qualification. The [eight deeper EXT tests](tests/deep.txt)
cover two-state and four-state levels 9 through 12.

### Targeted original results per ABI

| Build Z | Passing | Newly passing | Unsupported | Failed |
| --- | ---: | ---: | ---: | ---: |
| RT | 65/66 | 46/47 | 1 | 0 |
| Vulkan revision 2 | 266/277 | 34/45 | 11 | 0 |
| Vulkan revision 1 | 273/277 | 42/45 | 4 | 0 |
| Vulkan across revisions | 277/277 | 45/45 | 0 | 0 |
| RT and Vulkan across revisions | 342/343 | 91/92 | 1 | 0 |

Of 45 previously unsupported Vulkan cases, 31 pass both revisions, 11
require revision 1 and three require revision 2. The fourth revision-2
case already passed on Iris68 E. Revision 1 skips all four. A single
revision-2 run restores 80/92. The
supplemental groups contribute 2,389 passes per ABI, counting repeats.
The same 437 address cases remain unsupported. The two-ABI project
probe completed 14 runs of 200 frames with hash `a3c2b1aa51212b25`.
This measures the Project 4 shader workload only. Full conformance and
desktop promotion remain deferred.

### Last ray case

[One EXT level-15 ray query](tests/sweep-skips.txt) remains unsupported
by the original test on both architectures. The test requires a 16 GiB
origin range and 4 GiB of output. The measured maximum storage buffer
range is 1 GiB. Z keeps the regular test limit at level 12 and records
the original case as unsupported. It does not patch CTS or adjust the
expected output. [Iris70](../iris70/README.md) exercises the same seed
and all subtriangles in a separate batched build of the test.

The [independent bounded test](tiles/README.md) uses the same binary
with a separate level-15 switch. It submits 1024 consecutive tiles
against the same acceleration structure and checks every response.
It exercises the requested instance and ray flags, with a separate
miss control and a mixed-opacity control. It uses generated centroids,
a patterned map and a different dispatch layout. These results are
excluded from the original pass count.

| ABI | Four-state map storage | Rays checked at level 15 | Mismatches | GPU time for main queries |
| --- | ---: | ---: | ---: | ---: |
| x86-64 | 268,435,712 B | 1,073,741,824 | 0 | 15.5294 s |
| i686 | 268,435,712 B | 1,073,741,824 | 0 | 15.4694 s |

Both level-10 and level-15 controls reported 1,048,576 misses off the
triangle, then 524,288 hits and 524,288 misses with the map enabled.
These times exclude builds, controls, CPU checks and queue setup.
Across Z, peak package temperature was 73 °C, no thermal guard fired
and the OOM kill count remained at 35. The installed Iris68 E graphics
manifest was verified again. The system driver remains unchanged.

Use [Z.sha256](Z.sha256) and tag `z` in the receipt verification
commands above. The 283 checks cover both libraries, the test executables,
shader modules, lists, original logs, QPA reports and recorded results.
