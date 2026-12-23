# Pi 5 graphics and compute changes, December 21

These are separate ARM64 development candidates. The M5 Linux guests had
no GPU access. They stayed running and their private build paths were
released. No system selector, kernel image, boot entry or shared library
was changed on the Pi. The device owner controls physical review.

## What changed

| API | Candidate | Verified off device | Still required |
| --- | --- | --- | --- |
| Desktop GL 4.6 | dd6f466d | V3D tessellation stage storage and compiler keys now have room for 128 scalars. All four queried widths changed from 64 to 128. A linked TCS to TES workload recorded 14 draws instead of six. | Real boundary draws, interstage and separable execution, larger patch counts, cache reload and compute fallback. |
| ES 3.2 | Same library | Includes the texture sample and stencil work and the fence fixes. 36 accepted shaders, 31 expected rejections and 24 matching sample uniforms. | Verify storage buffer values, stencil and color on V3D. |
| EGL 1.5 | Reference only | Two llvmpipe runs across desktop GL and ES, six fences, six server waits, four completed client waits, 2,108 pixels and 36 invalid calls per run. | Use the actual EGL, Gallium, compositor and native sync file providers. |
| OpenCL 3.1 | 5ec260ab | Fixed image limits, parent dimensions and mip storage. 28 checks on each backend, 13 changed answers on llvmpipe and 15 on the V3D shim. Also passed the earlier 3,209 software and 3,184 shim controls. | Test actual V3D memory access, including host initialization. Previous host-pointer buffer creation returned -5 on the shim. |
| Vulkan 1.4 | 1f6ab249 | Combines queue dependency fixes and dynamic tessellation origin. Recorded 22 winding values matching the expected sequence. Zero physical submissions. | Verify waits, cache visibility, command buffer reuse, actual raster output and query results. |

The new Gallium, Rusticl and V3DV behaviors are built into these private
libraries without feature overrides. No changes to application-requested
Vulkan features or other ICDs. Do not promote a driver on the basis of
command recording. The [registry review](../registry/README.md) remains
a discovery inventory. Neither the tests nor the support bits establish
full conformance.

## Source and replay

Start at Mesa 5040b58efe5f8b3894ef58aafa6b9ea67698f25f with export
de4ef02374f76eb69ad70fbd8f215482aed8a1b53ed455ae50cb00082d8e9234.
The product and driver hashes are in [artifacts.sha](evidence/artifacts.sha).
Their M5 root is ~/Developer/command-build/command-os/work/api1221.uIUi9FfO.
The [job fingerprints](evidence/jobs.txt) identify the exact recipes, stopped
test and restoration results. The full binaries remain on M5.

Use separate source copies for each product. Verify the series hash files
from this directory and apply the listed changes in order from the Mesa root.

* [gallium.sha](gallium.sha) builds widecombo2. The width change grows
  shared compiler slot arrays, shader keys and stored-varying masks. Keep
  V3DV on a separate build tree and recheck cache identity. The fragment
  interpolation and vertex output limits remain unchanged. The direct
  resolution of 128 scalar links was exercised between TCS output and
  TES input. No claim is made that all four boundaries can simultaneously
  sustain 128 hardware components. See the desktop
  [control](https://registry.khronos.org/OpenGL/specs/gl/glspec46.core.pdf#page=662)
  and [evaluation](https://registry.khronos.org/OpenGL/specs/gl/glspec46.core.pdf#page=663) tables.
* [rusticl.sha](rusticl.sha) builds clnat1. Skip the first three V3D-only
  changes for cllimits1 on llvmpipe. Image byte counts represent logical
  storage. A 64 by 7 RGBA8 image with three levels has 2,240 bytes. The
  first level alone has 1,792 bytes. The 40 transfer and 50 mixed-image
  software tests also matched the parent. Use cl/limits.cpp with a single
  private ICD and arguments /absolute/library parent or fixed. Add
  -DV3D_SHIM only for the offline V3D arm.
* [v3dv.sha](v3dv.sha) starts at 8bb810b7, the separately pinned discard,
  packing, schedule and counter build from [domain5](../domain-origin/README.md).
  The dedicated domainsync1 run adds three queue patches before the domain
  patch. Baseline and rollback both match 8bb810b7. No zero-divisor code,
  changed compiler slot sizes or diagnostics are included in this product.
* [experimental.sha](experimental.sha) is a **different**, unselected
  8bb810b7 experiment, zeroarm2. See below.

To check saved results from here, use a disposable WORK folder.

```sh
shasum -a 256 -c SHA256SUMS gallium.sha rusticl.sha v3dv.sha experimental.sha
rustc --edition=2021 -D warnings replay.rs -o "$WORK/replay"
"$WORK/replay"
```

## Drawing and synchronization

gl/wide.cpp exercises 1, 16, 17, 24, 31, 32 and 16 vec4s with two seeds.
Compile as C++17 with -lEGL -lGL. Use pixels for the unmodified llvmpipe
4.5 control. All 896 integer pixels matched twice. For the shim use old
and new. The earlier widetest1 trace records the width before VPM selection.
The shim lacks a native sync file exporter and emits one error per finish.
A recorded width is not proof of physical execution.

To reproduce widecombo1 apply stages.patch to wide.cpp and use stages.inc.
This negative result is retained. The original driver links separable
programs wider than its reported limits. The mistaken assumption of 12 extra
refusals produced exit 7 after reversal. To reproduce widecombo2 apply
submission.patch to that client and check.patch to stages.inc, naming the
resulting files check.cpp and checked.inc. The revised test requires all
16 valid separable programs to link and all four 33-vec4 cases to fail on
both arms. Linked programs still show the old 64 component limit.
The recording arm uses glFlush. The distinct failure arm uses glFinish
and requires 14 failed exports and 13 blocked follow-on dependencies.
The shim GET_PARAM 4096 diagnostic is retained. Its absence of real fences
cannot qualify the success path.

Use the existing coverage/es record client and trace patch with gl/observe.patch
on an instrumented copy. Remove both and compare the production library again.
For EGL build egl/fence.cpp with C++17 and -lEGL, then run with software
and a surfaceless llvmpipe provider. The input to the test is a shared
pbuffer, not a live Wayland window. Source and tests for actual Gallium
failure propagation are [here](../synchronization/README.md).

## Exclusions

The zeroarm2 C++ controls ran on ARM64 and the full modified Mesa library
built and reversed. The direct planner tested 165,375 addresses and 720
bounds pairs. Its NEEDS_GPU result feeds the second stage. gpu.cpp models
the resolver body from v3dv_xfb.c, with 2,880 records, 8,640 address
writes, 576 inactive records and 20 rejected inputs. No execution of
that NIR on V3D was observed. Secondary, concurrent, resumed and suspended
command buffers and counts above 65,536 are excluded. Keep the feature
disabled. See [Khronos vertex input rules](https://docs.vulkan.org/spec/latest/chapters/fxvertex.html#fxvertex-input-address-calculation).

The [kernel prerequisite](kernel/README.md) was tested separately on the
r28 boardjoint source. No GPU address can be rebound through this change
alone. A live sparse mapping and its queue dependencies are outstanding.
