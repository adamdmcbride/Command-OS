# Iris67 integration test record

Local work on 2026-12-19. The physical device is the MacBookPro11,1
running Command OS on the Iris 5100, PCI 8086:0a2e. The M5 is the Linux
cross-builder. These tests cover selected regressions. Full Khronos
conformance remains deferred.

## Reproducibility

* Replayed and reversed [the two lists](../README.md) against the pinned
  Mesa tree on the M5. Verified the original 39, combined 44 and experimental
  58 trees, restored the private index to the base and verified that the
  build repository index stayed unchanged. Refused a truncated manifest
  and an existing export destination.
* Compared each clean export with the respective source directories using
  SHA-256. All 11,938 files matched for each candidate, including both
  copies used for Vulkan and Gallium on the 58-patch build.
* The Rust result parser passed four unit tests. As a control, archived
  Iris66 logs matched the requested 7 Vulkan, 61 GL and 34 GLES IDs per
  width. Two GL cases reported NotSupported on each width.
* On the MacBook the package tool rejected a 64-bit HasVK file in the
  32-bit slot and left no output. With matching architectures it produced
  two verified file inventories. Repeating the command failed without
  replacing the existing destination.
* The dither expression comes from Command Game
  `godot/foundation/shaders/fx_dither_v1.gdshader` (SHA-256
  `af39a99cf793ca77a5c038dde4540773b4e10931c9a3dd4336ce3e0fb8bfea90`).
  The two Vulkan shaders and the OpenCL SPIR-V test kernel rebuilt
  byte-for-byte. The dither test exercises linked pipelines and readback.
  It does not measure the full game's frame rate.

## Rejected builds before recovery

The intermediate 43 and 57 patch builds crashed during pipeline layout
creation for an independent-set shader-object test. On the 57-patch build
only 208 of the 277 requested records completed per architecture, including
five 32-bit memory mapping failures. The 43-patch build also failed
`multiple-uniforms` on GL and `barrier_guarded_read_calls` on GLES.
Neither build is selected by the source replay.

Both widths of the 57-patch build had passed the 200-frame linked dither
test with hash `a3c2b1aa51212b25`. The optional 64-bit RT probes recorded
16, 12 and 23 checks with zero failures and i915 activity. Those passes
alone missed the crash. The [checked-in test selections](tests/lists/)
keep the wider set of cases for new builds. Comparing the old 57-patch
results to Iris66 rejected the incomplete Vulkan records and the GL
regression and confirmed all 34 GLES passes per architecture.

## 44-patch base

The M5 completed both x86-64 and i686 builds of HasVK, the Crocus GL kit
and the Rusticl library from the 44-patch export. This is build evidence.
Hardware results below apply to the explicitly selected variants.

## 58-patch build

The M5 built the [six recorded libraries](BUILD58.sha256). The MacBook
verified the staged graphics and compute inventories, HasVK identity
between those packages and linking of HasVK and Gallium at both widths.
The explicit launchers are under
`~/.local/share/command-os/iris/iris67-58/{graphics,compute}`.
The system defaults and boot image remain unchanged.

The following are selected case counts **per architecture**. The two
widths produced identical GL, ES and Vulkan verdicts by ID. The comparison
against the pre-merge recordings retained all 7, 59 and 34 passes in those
respective Vulkan, GL and GLES groups.

| Selection | 64-bit passes | 32-bit passes | Unsupported per width | Failed per width |
| --- | ---: | ---: | ---: | ---: |
| Vulkan 1.4.371 capabilities | 81 | 81 | 0 | 0 |
| Vulkan cases | 232 | 232 | 45 | 0 |
| GL 4.6 cases | 59 | 59 | 2 | 0 |
| GLES 3.2 cases | 34 | 34 | 0 | 0 |
| OpenCL 3.1 API selection | 46 | 46 | 0 | 0 |
| OpenCL 3.1 basic selection | 17 | 17 | 0 | 0 |

The independent descriptor-set case completed on both widths. All five
failed i686 mappings now pass. No earlier pass in either partial Vulkan
run regressed. Both graphics and compute device profiles passed for each
width. The linked Project 4 dither workload passed 200 frames per width
with i915 activity and the same `a3c2b1aa51212b25` hash. The 64-bit probe
counted 240 FMA rounding differences under its acceptance rule. The
32-bit probe counted zero. The optional RT probes passed 16, 12 and 23
checks with mapped HasVK and sampled i915 activity.

The 45 Vulkan skips per width break down as follows. They describe what
the cases required on this build. They do not prove permanent hardware
limitations.

| Reason from the case records | Cases |
| --- | ---: |
| Legacy dithering extension version requirement | 11 |
| Unsupported image copy, sampling, color or depth/stencil formats | 14 |
| Depth bias representation modes (6 forced UNORM and 6 float) | 12 |
| Descriptor heap | 4 |
| Unified image layouts | 2 |
| Shader stencil export | 2 |

The two GL skips are `advanced-sso-perSample` and
`basic-allTargets-load-ms` in `KHR-GL46.shader_image_load_store`. They
also skipped on Iris66. Both previous regressions, `multiple-uniforms` and
the GLES tessellation barrier test, now pass.

The Zink-backed Rusticl device reported OpenCL 3.1 FULL_PROFILE and 64-bit
device addressing in both host processes. The twelve custom workload
outputs matched per width, including FP64, images, SPIR-V, subgroups, samplers
and the maximum binding test. The first 64-bit typed RW run was too short
for the guard to sample GPU activity. Separate repetitions on both widths
verified all 18 typed read-write images and sampled active i915 buffers. Rusticl warns that it did not detect
the patched Mesa libclc. Keep that warning in the record.

### Additional probes outside those selections

The 64-bit GL probe passed 20 of 22. The long compute and vertex loops
returned incorrect output. Direct Crocus passed 11 of 14 selected OpenCL
probes, including generic pointers and FP64. It failed the large three-lane
conversion, byte-copy stress and long loop. The Zink path passed 8 of 11
extra probes with the original test program. It did pass the three-lane
conversion but reported no generic address space and rejected the long
loop at shader compilation. These extra probes are independent of the
selected Khronos tests.

The byte-copy probe's device generator multiplied a pointer-sized index,
while its CPU reference used 32-bit multiplication. The difference accounts
for precisely 261,115 of 262,146 elements in the GPU-generated input
subtest on Zink. The probe now explicitly uses a 32-bit product on the
device. Both conversion and copy tests then passed on Zink. Both still
failed on direct Crocus in build 58. The retest leaves the independent
Crocus data loss visible.

The [optional 64-bit RT selection](tests/lists/rt.txt) ran separately with
`HASVK_RT_PIPELINE=1`. It produced 17 passes, 48 skips and one failure in
`shaderRecordExplicitSTD430Offset_1`. The skips required sparse binding
(21), host acceleration structure commands (9), opacity micromaps (16),
linear swept spheres (1) or another vertex format (1).

A cold repeat of the six STD430 offset cases with and without instruction
compaction returned the same five passes and one failure. Running with
`INTEL_DEBUG=nocompact` also failed both GL long-loop tests. This rules
out a simple compaction switch as a fix.

## 59-patch compute experiment

[Both widths of Rusticl](RUSTICL59.sha256) were rebuilt on the M5 with the additional
byte-read change. Source replay matched all 11,938 files and reversed back
to the base. The compute package at
`~/.local/share/command-os/iris/iris67-59/compute` uses those Rusticl
libraries with the verified HasVK binaries from 58. Build 58 remains
available separately.

On the 64-bit native Crocus path, the corrected probe and the new lowering
passed 13 of 14 selected tests. The four 87,382-work-item conversions each
matched all 262,144 checked results. The byte-copy stress test passed with
zero wrong values. The long-loop failure persists. This test uses
`--crocus`. The regular OpenCL launcher still uses Zink.

The shared probe now also builds for i686. Its CPU reference computes
the high 64 bits of a signed product with four partial products. It matched
a separate 128-bit reference for 81 edge pairs and one million seeded
random pairs.

### Paired hardware checks

| Test | 58 | 59 |
| --- | --- | --- |
| Direct Crocus i686, corrected 7-case selection | 5 pass, 2 fail | 7 pass |
| Direct Crocus x86-64, corrected conversion and byte-copy pair | 2 fail | 2 pass |
| Zink i686 and x86-64, API + basic | 63 passes per width | 63 passes per width |
| Zink i686 and x86-64, custom workloads | 12 passes per width including the typed-image rerun | 12 passes per width |

On 59 all 28 Zink groups (12 workloads and two test suites per width)
recorded their expected driver, active i915 buffers, no software Vulkan
mapping and a zero exit code. The peak sampled CPU package temperature in
those groups was 70 °C. The 32-bit direct comparison covered byte access,
vload3, sub-buffers, integer multiply-high, three-component conversions,
the byte-copy stress case and generic pointers. The corresponding i686
Zink 58 run passed six and reported generic pointers unavailable.
The smaller 32-bit selection excludes the very long loop.

## Highwater combination rejected for promotion

The [60-patch HasVK experiment](HIGHWATER60.sha256) used both the byte-read
patch and the separately pinned Highwater changes. The two M5 builds matched
the export across all 11,938 source files. The 64-bit divergent-region
subgroup test returned 1,281 checks, zero failures and GPU execution.
Both widths repeated the 200-frame dither hash. All 277 Vulkan verdicts by
ID were identical to build 58 at each width.

The optional 64-bit RT selection changed from 17 passes, 48 skips and
one failure on 58 to **11 passes, 48 skips and seven failures**. HasVK
reported shader jumps out of encoding range on all seven. The previous
passes lost were `shaderRecordExplicitSTD430Offset_2` through `_6` and
`shaderRecordExplicitScalarOffset_2`. The 58 and 60 HasVK builds differ
by two patches, so this comparison cannot attribute the regressions to
either patch alone. The build 59 compute packages still use build 58
HasVK. Neither regular launcher selected the 60-patch driver.
