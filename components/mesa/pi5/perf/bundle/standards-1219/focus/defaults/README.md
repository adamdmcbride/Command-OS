# Pi 5 private feature defaults

These are deltas against the [focus build](../README.md) on Mesa
`5040b58efe5f8b3894ef58aafa6b9ea67698f25f`, source tree
`2da6f6c71e1fc8e0ba1822c5b56c1bdb50e608eb`. Verify the full patch SHA-256
`f76ce110d637944e43c8549c8f1379b4e19c506454c213c96bbd1e029e8b20b6`.
Keep the separate experiments out of the installed image until their device
paths pass. No override of an API version or a reported hardware capability
is needed. The private ARM64 builder has no graphics device.

## EGL, OpenGL and OpenGL ES

Apply gl/qcom-profile.patch at the Mesa root. Build the same Gallium, EGL
and GBM targets as the focus control. Compile gl/profile.cpp with C++17,
the EGL and desktop GL development headers, -lEGL -lGL -ldl. In the
isolated V3D shim environment, pass parent or fixed and the absolute
paths to the candidate Gallium library and Mesa EGL vendor.

The original accepted the ES-only QCOM LOD token through six desktop sampler
writes and four queries. The correction checks the extension for the active
context. Desktop core LOD bias, ES use and invalid-object precedence are
covered. The M5 comparison switched between GL 4.6 core and ES 3.2 on EGL
1.5, with 62 checks and four bindings per run. Initial, fixed, reversed
and repeated builds matched their expected behavior. All four opposite
expectations failed at the first incorrect sampler write. The first harness
looked for PROFILE_REFUSED. The GL error path emits PROFILE_ERROR. The
repeat checked the exact error and expected values in both directions.
No draws were made.

## OpenCL

Start with the [libclc build](../libclc/README.md). Apply cl/helper.patch
and cl/helper-staging.patch in order, then test cl/migration.patch
separately. Build the Rusticl target with the same paired Mesa libclc
objects. Compile the four C++17 tests with -l:libOpenCL.so.1 -ldl.
Use the isolated SDK root and normal-priority shim fixture described in
the libclc experiment with no device, an empty environment except the
fixture paths, RUSTICL_ENABLE=v3d and MESA_SHADER_CACHE_DISABLE=true.

* Run failure with no argument and again with mixed, globals and copies.
  Run staging with copies. Each case intentionally encounters two fence
  export errors. Check for CL_BUILD_PROGRAM_FAILURE and a build log or
  CL_OUT_OF_RESOURCES for copies. Require successful tagged compilation
  before and after. A failed transfer cannot be retried as an allocation
  failure. The same cases passed on helper-only and two combined builds.
* Run migrate old on both unmodified arms and migrate new on both
  extension arms. Use the revised patch with the image path in Mem.
  The earlier attempt in dx3 could route a tiled image through a buffer-only
  assertion. Exclude that version. The revised arms add cl_ext_migrate_memobject on unified-memory
  V3D. Verify the entry point, event type, ten invalid calls and six failed
  dependencies including core comparisons. Successful migrations, data
  preservation and GPU dispatch still require real-device checks.
* Run ready new with the extension. Release application references to
  a buffer, sub-buffer and 2D image before completing each dependency.
  Both directions reached the expected missing-fence refusal (-5). Verify
  two export errors on each build. This exercises the worker with live
  dependencies, without proving a successful copy. Pitched host images,
  changed contents and release on a real fence remain hardware tests.
* Reversal reproduced the initial driver exactly. The shim cannot supply
  a hardware fence. These tests measure error behavior and recovery.

## Vulkan ray tracing

Apply vk/rt-default.patch to change only the unset V3DV_RT default. V3D
7.1 and descriptor indexing remain prerequisites. Build the Broadcom ICD.
Use glslangValidator with -V --target-env vulkan1.2 --vn code_STAGE for
test.rgen, test.rmiss and test.rchit, replacing STAGE with the suffix and
writing each STAGE.h. Compile vk/check.cpp and vk/pipeline.cpp separately
with C++17, -ldl and the generated and Mesa include directories.

Pass the absolute ICD path, expected indexing and expected RT (0 or 1).
Use a fresh no-device shim process each time. Compare unset, V3DV_RT=0,
V3DV_RT=1 and disabled indexing with and without an explicit RT request.
Only six extensions differ between disabled and enabled. The 13 core
Vulkan 1.4 feature checks and logical device creation pass. The pipeline
test creates twice with three shader groups and verifies the second
creation hits the supplied cache. The initial and reversed drivers use
explicit opt-in for this comparison. The changed and repeated drivers
use no RT setting. This verifies creation and cache use only. Hardware
traversal, deep trees, recursion, output and performance remain open.

The no-op shim emits an unknown GET_PARAM 4096 diagnostic. This is the
priority mask (0x1000). USERPTR uses parameter 256 (0x100).

## Imported host memory

The operator's r28 boot file and the M5 pkg-r28/kernel8.img have SHA-256
`cd598aca995a0d91f9efb2983713e16e6a0ac5cd4eb53560edeb009b6821f9c4`
and length 27,280,828 bytes. The matching M5 r28 source has priority
parameter 0x1000 and lacks USERPTR. Its config includes 4 KiB pages, V3D
and UDMABUF. The hardware branch built a separate 27,279,952 byte image
under the same release name. Distinguish these by hash, never by uname.

Reuse components/mesa/pi5/hw/kernel/0003-v3d-userptr-r28.patch, SHA-256
`19f54fff0b088b620cdf99d9d50ab174d5cc5db672c6503b80d6bb254c99c46c`.
The hardware build used the progress patch 0002 before 0003. The
source diffs match both inputs on M5. Applying just 0003 or applying
both in order produces the same UAPI header on the original r28 files.
Both reversed cleanly. The [standalone kernel build](kernel/README.md)
verified 0003 alone with a distinct release and a separate ARM64 capability
reader. The kernel has not been installed or booted.

Copy the resulting include/uapi/drm/v3d_drm.h with SHA-256
`a83a68d8ca2b01a7efdb20e6b178a83c386dbeb11c1505256e57d2adb2302250`
to the scratch directory as r28_userptr.h. Build vk/abi.cpp with and
without -DKERNEL_SIDE, adding the Mesa include, include/drm-uapi and
src/broadcom/vulkan directories to both. Require identical ARM64 ioctl
number 0xc0206460 and 32-byte layout. This compares declarations only.

Apply vk/host.patch. The pre-existing import code requires memory type
2, but external transfer buffers previously returned only bit 0. Use
only the cached GPU type for a supported host allocation. Keep indirect
usage on write-combined memory. Advertise the same page size that both
the kernel and the host-pointer functions enforce. Keep the existing
runtime checks for cache operations, the device memory types, access to
/dev/udmabuf, and kernel parameter 0x100 equal to 1.

Build vk/policy.cpp as for the Mesa side of abi.cpp. The pure predicates
passed 6,132 handle and usage combinations and eight alignment cases on
each candidate build. Build vk/host_gate.cpp as for vk/check.cpp. Use
the absolute ICD path and shim-hidden in the isolated guest. Require
neither host exposure nor transfer or indirect importability, including
when ray tracing is active. The real-device hidden and exposed modes
must run only with independent operator verification. In exposed mode
require importability for transfers and a common bit 2 for the buffer
and aligned pointer. Always round up the actual memory requirement,
including TFU padding, before allocating. The old hostptr.c test which
allocates exactly the declared buffer length is unsuitable.

A live result still requires a boot-identified capability query, actual
import, cache maintenance, a fenced two-way copy, checked bytes and
cleanup. The offline tests do not perform an import.

### Testing the actual query code without a device

Compile vk/masks.cpp with the same includes, definitions and C++ flags
as v3dv_userptr.cpp from the private Ninja graph. Link the object against
the exact ICD object list and libraries as a test executable in place of
the shared-library output. Run with base or fixed as appropriate. The test
uses synthetic physical and logical device structures. It calls the Mesa
entry points with both possible capability values and no open render fd.
Only the test executable supplies these fixture values.

Initial and reversed builds each reproduced 1,020 disjoint host-pointer
and buffer masks. Both combined builds gave 1,020 intersections and zero
disjoint pairs in 16,352 rows per arm. At 65,536 requested bytes, the
driver requires 65,792 bytes. A 4 KiB system needs 69,632 bytes after
rounding. The first combined harness accidentally repeated part of its
recipe and the second omitted the masks invocation. Neither is used for
this result. dx9.linked explicitly invokes both comparisons.

## ARM64 dynamic loader

The C++17 test cl/list.cpp runs only an isolated interpreter with --list.
Use a disposable Linux user and mount namespace without DRM devices, with
a matching /proc for child PID observation. Under box create the sealed
/run/command-cl31 payload, the six pinned library copies under /usr/lib
and a lib symlink to usr/lib. Run outside box as namespace root with
/lib/ld-linux-aarch64.so.1 and /usr/lib/ld-linux-aarch64.so.1 in turn.
No driver or client code executes. The test correlates the leading
anonymous row to the zero-offset mapping of the executable by inode and
device while that child's stdout pipe is full.

The M5 replay used the exact command-cl31/device 06d5ea58 and interpreter
fe314a90 with libOpenCL 146ae024, libstdc++ 21b052aa, libgcc_s 90bbb956,
libc b79fb152 and libm 2ff828bc. All 96 comparisons contained the same
seven named records. All 32 plain runs and all 32 explicit trace mode 2
runs printed one extra row matching the pinned executable. All 32 mode 1
runs printed only the named records. The diagnostic sets
LD_TRACE_LOADED_OBJECTS only in the child directly invoking the loader.
Keep the actual workload free of trace settings. The identity of the
earlier Pi row cannot be proved retrospectively from a different run.
No acceptance parser is changed here.

## Reproduction receipts

M5 work directory binary1219.pHGnNBwD contains defaults-receipts.sha,
844 entries, SHA-256
`33c63b596b1d4312fb48c634fabd8241475f7d8e325def397eccbd28f2db857c`.
The manifest includes the early failed or incomplete controls and build
records. The final cases and ARM64 build prefixes are below.

| Case | Parent | Candidate | Scope |
| --- | --- | --- | --- |
| dx5.profiles2 | 6d3c56ea | c6068867 | QCOM token scope |
| dx4.rayverify | 51f391a1 | 16a103be | RT default |
| dx6.hostverify | 51f391a1 | 1993dec6 | USERPTR policy |
| dx9.linked | 51f391a1 | c3d19423 | RT and USERPTR together |
| dc1.safe | acc1300e | c309f765 | Rusticl helper errors |
| dc1.safe | acc1300e | 752960f1 | Helpers and image-aware migration |
| dl1.linker | fe314a90 | unchanged | Loader identity |

These are separate build comparisons. The Vulkan and GL client results
on the existing Pi packages do not qualify these new drivers. Keep the
originals, include explicit device checks and validate the full suite
after port stabilization.
