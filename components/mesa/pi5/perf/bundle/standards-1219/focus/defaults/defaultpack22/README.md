# Five API defaults on Pi 5

This folder contains an ARM64 update for private evaluation. The Pi owner
retains physical testing and selection. The Linux guest has no DRM device.
Do not count offline recording, compilation or symbol lookup as execution
on V3D. The installed inventory used for the test is the 8bb810b789f5
graphics tree and rusticl-de4ef02374f7. The latest board record inspected
was pi-updates/b5gpre01, kernel r28-boardup5. Confirm all pins and the
provider inventory again before any physical test.

## Independent build inputs

Use clean Mesa 5040b58efe5f8b3894ef58aafa6b9ea67698f25f with the
[candidate export](../candidate/README.md) de4ef023. Apply each file
list in order in a separate disposable checkout. The M5 artifact paths
below are relative to ~/Developer/command-build/command-os/work/api1221.uIUi9FfO.
Parent products are checked before edits, including the V3DV-specific
counter corrections. Reversals use the same build settings. Keep the
diagnostic trace patches out of runtime libraries.

| Output | Recipe | Evidence |
| --- | --- | --- |
| Gallium and EGL | gallium.sha then geometry.sha | apiG22. Desktop input and tessellation interface checks, 14 recorded draws. ES sample-count shaders accepted 36 and rejected 31. Feedback replay had 35 API checks and no pixel reads. |
| V3DV | Start with the 8bb810b7 control in [domain-origin](../domain-origin/README.md), before origin.patch. Apply v3dv.sha. Then apply tests/raster.patch and tests/cfg.patch. | apiV22 and prismFull22. Binary replay and direct recording use run-time patch counts and domain origins. |
| Rusticl | rusticl.sha, then tests/axes.patch and tests/release.patch | apiC22, axesSoft22 and axesArm22. Failed migration lifetime changes come from the separate [migration work](../features-1221/cl/lifetime/README.md). |

The V3DV pipeline path must use the output topology of the final
pre-raster stage. The comparison records triangle, isoline and point
TES variants with front-face culling. Check 142 draws per shape in
each of the four diagnostic runs, including direct and binary replay.
The old trace set forward to zero for all three shapes. The corrected
trace retains zero on triangles and one on isolines and points.
Default point size appears on the point path. The prepacked CFG_BITS
object now leaves dynamic fields to the draw path. Previously a set bit
survived a later zero through an OR merge. The extracted model checks
147,456 combinations, including 1,536 static controls. The separate
topology model checks 125,952 draws. The models do not check pixels,
full GS execution or all packet fields on hardware.

OpenCL 1D arrays now ignore unused height and depth before calculating
storage. See the [Khronos descriptor rules](https://registry.khronos.org/OpenCL/specs/unified/html/OpenCL_API.html#image-descriptor).
A 128-byte row with unused heights 3 and 5 formerly returned 384 and
640 bytes per slice. Both return 128. The real height of a five-row
2D array still produces 640. The llvmpipe control accepts two padded
transfers and rejects two. The correction accepts all four and checks
payload and padding across both migration entry points. V3D without
a device checks descriptor behavior only. Preserve the shim's fence
export errors. Keep the unsupported host-pointer tests in the physical plan.

## Evidence boundaries

Use [the registry](../registry/README.md) for the exact XML and header
revisions. The GL command lists use eglGetProcAddress. The other three
use the standard dynamic loader. An address alone does not prove a
valid call. The 150 Vulkan aggregate fields and the 157 additional
fields are a bounded inventory. Keep [unimplemented paths](../registry/VULKAN.md)
disabled, including sparse binding, protected execution and 64-bit
atomic operations. Sparse mappings still need lifetime, ordering,
flush and unbind support beyond [the page helper](../wide-interface/kernel/README.md).
No kernel change is needed for the userspace fixes here. No version
overrides, kernel image, boot change or full conformance run is included.

The earlier fleet23 pass is retained for comparison. It predates the
raster, descriptor-axis and lifetime corrections. Do not stage it.

## Replay

The three initial lists and updates.sha pin the patches independently.
The remote loader source tarball belongs beside the files in driver
when replaying contents.sha. Large build products and the upstream
archive stay on M5. Use an empty temporary directory for the local
readers. These commands take the recorded files as input.

```sh
set -eu
out=$(mktemp -d)
for list in SHA256SUMS gallium.sha rusticl.sha v3dv.sha updates.sha; do
    shasum -a256 --quiet -c "$list"
done
rustc --edition=2021 verify.rs -o "$out/build"
rustc --edition=2021 ../features-1221/vk/verify.rs -o "$out/vk"
rustc --edition=2021 tests/probe/read.rs -o "$out/raster"
rustc --edition=2021 tests/check.rs -o "$out/lifetime"
rustc --edition=2021 audit.rs -o "$out/audit"
"$out/build" evidence
"$out/vk" evidence/vk
"$out/raster" evidence/prismFull22
"$out/lifetime" evidence/lifeSoft22 software
"$out/lifetime" evidence/lifeArm22 shim
"$out/audit" evidence/fleet24
"$out/audit" evidence/fleet25
for model in decision cfg; do
    c++ -std=c++17 -O2 "tests/$model.cpp" -o "$out/$model"
    "$out/$model" > "$out/$model.out"
    cmp "tests/$model.out" "$out/$model.out"
done
```

## Loader and failure-path checks

The M5 guest's original public OpenCL loader resolved 114 of 115 core
entry points. It lacked clGetKernelSuggestedLocalWorkSize. The
[Khronos loader](https://github.com/KhronosGroup/OpenCL-ICD-Loader/tree/0681b9e7c4dca4ce378cf09dbf299de28ff545ac)
with headers 7bb4d0f409b4f8087e1a978f67f508d6fe9f2e7f
resolved all 115. The core and KHR names returned matching work sizes
for one, two and three dimensions. Two invalid calls were rejected.
This compiled a kernel without submitting it. Keep the separate loader
and its license outside the driver archive. The Pi has a different
loader (146ae024). Test its public symbols and calls first, without a
global library replacement.

The lifetime replay covers 180 events on the software implementation
and 144 with the V3D test double across original, patched, repeated and
reverted builds. After correction every 18-event set released all 54
tracked objects. The initial reader expected one export error per
context in the shim. Both original and revised builds actually produced
two export failures followed by a context teardown failure, six times
per process. The revised reader requires that exact order and requires
empty software stderr. Treat any such failure on the Pi as a stop.

The default comparison rejects any change outside the specific ES and
OpenCL extensions and the two Vulkan fields. A fabricated sparse
binding bit and an incomplete loader table were each rejected.
The guest has no udmabuf access. A host flag of zero in its Vulkan
discovery is not a result for the physical host-memory path.

## Combined candidate

Only fleet25 includes the corrected geometry replay. Its ARM64 archive
is fleet25/standards.tar on the M5. SHA-256 begins 8ff6f71b45d5. Verify
[all seven release hashes](evidence/fleet25/release.sha) and use the
[offline trial procedure](TRIAL.md). The versioned directories are
mesa-next-80c435d4b8d4 and rusticl-30c50fa26ceb. Neither the installer
helpers nor the optional OpenCL loader are embedded in the archive.
The 1,218 files in m5.sha are relative to the M5 work directory.
The build recipes remain there alongside the manifests.

| API | Selected driver in the offline test | Scope |
| --- | --- | --- |
| OpenGL 4.6 | 94551fd3 | Widened interfaces and geometry replay. The same 249 extensions remained visible. |
| OpenGL ES 3.2 | 94551fd3 | 226 extensions, including EXT_draw_transform_feedback and EXT_shader_texture_samples without feature overrides. |
| EGL 1.5 | 19cbec43 | Wayland retry and luminance handling. 17 client and 41 display extensions. Six image bindings and 16 expected rejections with no GPU pixel transfer. |
| Vulkan 1.4 | 577d014c | 201 extensions. Patch control points and tessellation domain origin enabled. 127 of 150 aggregate bits and 106 of 157 additional fields set. |
| OpenCL 3.1 | 30c50fa2 | 62 device and 63 platform extensions. Image requirements and migration visible. 1D array pitch and dependency failure cleanup corrected. |

The older fleet24 selection with 47617387 was a control only. Its
geometry shader feedback path could skip draws. After gallium.sha use
[geometry.sha](geometry.sha) in order. In a sparse checkout, retrieve
the second patch with git show HEAD:components/mesa/pi5/pending/gsxfb46/active.patch
and check its digest before applying. No synthetic vertices, observer
instrumentation or software producer changes are in the packaged driver.

gsjoined4 stopped at 45. The multi-finish client induced a missing
fence export and later binning dependency errors on both builds. The
driver preserves that failure. gsjoined5 kept the failed path as a
control, checked each case in its own process and compared a single
finish after a batch. Synthetic counts isolate record layout in the
instrumented build. Six nonempty records remain, with no record for
zero instances or an empty stream. See the [replay checks](../features-1221/es/geometry/README.md).
The separate runtime build repeats byte for byte and reverses to
47617387. No hardware claim follows from the simulated counts.

The final archive was unpacked inside the guest. Both switches were
tested independently. Twelve negative operations were rejected. All
five inventories agreed on repeat and returned to the originals after
rollback. The isolated Khronos loader resolved 1,408 of 1,408 core
names across all five APIs. Symbol resolution and selected tests do
not cover every applicable feature. The Pi coordinator needs to test
the final libraries and loader before any system selection change.
