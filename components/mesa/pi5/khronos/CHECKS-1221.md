# Raspberry Pi 5 standards work, 21 December 2026

The [boardup3 record](../perf/bundle/standards-1219/focus/defaults/next/LIVE.md)
identifies the earlier providers on boot 4181ce08. The older [project inventory](STATUS.md)
describes different kits. Archived test commands and lock paths do not authorize a device run.

Boot `0492d1de` selects V3DV
`8bb810b789f5e76a95b8e142392beab5c00316cb9fe2f5bf70da1c64f21e9a37`.
The operator verified the installed prefix, rollback to 3341efa8, desktop
library mappings and Vulkan UUID `fd4802aac834d7f0876b8607e48f6479`.
The new default probes reported Vulkan 1.4.370, GL 4.6 Core, ES 3.2, GLSL
4.60, GLSL ES 3.20 and OpenCL 3.1. The draw test mapped the installed
driver. See `pi-updates/{afverify01,afconfirm01,afhealth02,afdefault01,afdrawfix01}`
and the [window benchmarks](../perf/fps-suite/RESULTS-1221.md).

The operator repeated the targeted workload checks on 0492d1de. The
records under `pi-updates` each include an actual.sha manifest. The RT
and host-memory clients mapped sealed copies of the selected Vulkan
driver. Updating V3DV left Gallium and Rusticl unchanged.

| Record | Physical check on the new boot |
| --- | --- |
| afsmoke01, aflocal01, afdesc01 | Vulkan CTS 1.4.7.2 selections passed 4/4 smoke, 7/7 local read and 5/5 descriptors |
| afapigl01, afapies01 | Each context produced 102,971 pixels in 121 draws, hash 1b7771e3, with 364 reset checks |
| afapicl01 | 10 dispatches across two queues, 40 events, 640 values and 160 guard words |
| afapirt01 | 10 cases, 320 hits and 320 misses |
| afapihost01 | 10 TFU copies, 163,840 words or 655,360 bytes |

The last three clients recorded 31 clean reset checks each. These are
selected workloads. None of the totals describe full suite coverage.

| Area | Measured result | Remaining verification |
| --- | --- | --- |
| Vulkan statistics | Both [private fixes](../perf/lanes/grouping/DRAW.md) passed. Installed 8bb810b7 matched 10 draws, five query groups and 163,840 words on 0492d1de | Broader statistics coverage and dependent checks on this exact binary |
| Vulkan RT and host memory | Both 3341efa8 and 8bb810b7 matched 320 hits, 320 misses and 10 TFU copies | Different geometries, lifetime, synchronization, cross-API import/export and larger descriptor workloads |
| GL, ES, GLSL and EGL | Core 4.6 / 4.60 and ES 3.2 / 3.20, matching 121 draws and 102,971 pixels per context | EGL window and pixmap behavior, shader corpus, profile-specific suites. See [earlier EGL pass](../standards/STATUS.md) for the null-platform pixmap failure. |
| OpenCL | Installed Rusticl handled ten kernels, 40 events and two queues | Broader device and memory semantics, including the separate SYCL runtime |
| Video | [ARM64 compute workers](../vkvideo/tests/README.md) matched 43 frames in software. [Earlier HEVC kit](../vkvideo/STATUS.md) passed 56 targeted Pi cases. | Revalidate HEVC on the selected build. Integrating the three separate workers into an accelerated player and implementing additional Vulkan Video profiles remain open. |
| SPIR-V | M5 software Vulkan and GL checks below | Current V3DV and V3D shader compilation, execution and cross-stage results |
| OpenVX | ARM64 filter arithmetic below | Execute both kernels through MIVisionX with real Rusticl scheduling and verify HalfScaleGaussian and pyramid outputs |
| SYCL | ARM64 probe logic below. [Older OpenCL results](../opencl/STATUS.md) include s35 ByVal and six module builds. | Actual AdaptiveCpp submissions with the current driver, kernel bundles and device images |
| WebGL and OpenXR | [OpenXR queue setup](#openxr-queue-creation) on two V3DV builds using a model. No new browser or headset runs. | Reproduce WebGL attribute, extension, ASTC and page timeout failures with raw browser reports. Verify Monado's priority fallback and actual session transitions. |

Finish implementation and regression work per port before full CTS.
A skipped case, supplied software implementation or prior kit does not
qualify the active port. Keep the whole-platform Gamescope test independent
of these offscreen checks.

### Point-mode stages and dynamic RGB texel views

The [focused ARM64 checks](five/README.md) cover point-mode tessellation
with and without a geometry shader on both GL profiles, plus dynamically
selected R32 and RGB32 Vulkan views. A transform feedback allocation error
in stageprobe was reproduced and corrected. Only software references have
read back the new workloads. The five historical GL cases are listed for
individual replay. Keep the earlier physical API totals unchanged.

## Reproducing the compiler checks

The M5 job directory relative to command-build is `command-os/work/codec21.HxjhLmrh`.
The 32-entry `standards.sha` digest is
`75600df4f42416312a9da1d7e61d297c288547c9d0d7f193e6d755818efd5bc6`.
It pins the test inputs via sp3.sha, sy1.sha and vision2.sha. Check the
inner manifests relative to their corresponding subdirectories. Guest
builds used private tmpfs and no DRM devices. No test binaries were installed.

### SPIR-V

Use prevalidated, single-entry corpus files. The module reader checks
structural lengths and preserves names without truncation. Validate semantics
with spirv-val using the input's original target environment. Arbitrary
shader interfaces can still require a matching companion stage, vertex
inputs, feature set, attachment types or topology. This small harness
is suitable for the controlled fixtures here.

For a reflected build, use the pinned SPIRV-Cross core headers and library
from the ARM64 SPIR-V kit and Vulkan headers. In spirv/ run the following
with the kit tools and libraries on their normal search paths.

```sh
glslang -V --target-env vulkan1.0 --vn vs_min -o vs_min.h vs_min.vert
glslang -G --vn vs_min_gl -o vs_min_gl.h vs_min.vert
glslang -V --target-env vulkan1.3 -o sparse.spv layout_test.comp
spirv-opt -O sparse.spv -o optimized.spv
spirv-val --target-env vulkan1.3 sparse.spv
spirv-val --target-env vulkan1.3 optimized.spv
c++ -std=c++20 -O2 module_test.cpp -o module_test
./module_test
c++ -std=c++20 -O2 -DCOMMAND_SPIRV_REFLECT layout_test.cpp -lspirv-cross-core -o layout_test
./layout_test sparse.spv optimized.spv
c++ -std=c++20 -O2 -DCOMMAND_SPIRV_REFLECT spvpipe.cpp -lspirv-cross-core -lvulkan -o reflect
c++ -std=c++20 -O2 spvgl.cpp -lEGL -lGL -o spvgl
```

p26 verified all 14 layout controls before using the software ICD. The
fixture requires two uniform descriptors at set 0 binding 3, an empty set 1,
a storage buffer at set 2 binding 1 and a compute push range. Test failures
at each creation step must release earlier objects. Insufficient limits
must skip before any layout allocation. A build without reflection must
also skip descriptor-bearing inputs. No passes returns nonzero. The
fixture tests pipeline creation, without executing a dispatch.

Lavapipe compiled vertex, fragment, point geometry, original compute and
optimized compute pipelines. The reader rejected a truncated file and
wrong stage. The earlier p25 process lost its temporary loader search
path between phases. p26 retained the loader for all Vulkan checks.
A separately extracted, hash-verified Debian Mesa 25.0.7 llvmpipe GL 4.5
context linked vertex, fragment and point geometry SPIR-V. That desktop
context is a software control. It rejected the truncated input too.

### Executing the sparse descriptor fixture

p27 used the same two compute modules as p26 and only a CPU Vulkan 1.3+
provider. In an isolated directory with the software ICD selected, run the
validation and layout checks above first. This executable assumes the exact
layout and workgroup size of layout_test.comp. Do not feed corpus modules
to this fixture. Keep assertions enabled in layout_test.

```sh
c++ -std=c++20 -O2 -DCOMMAND_SPIRV_REFLECT dispatch_test.cpp -lspirv-cross-core -lvulkan -o dispatch
timeout -k 1 15 ./dispatch sparse.spv optimized.spv
timeout -k 1 15 ./dispatch sparse.spv optimized.spv
sed 's/params\[1\].bias.y/params[1].bias.z/' layout_test.comp > wrong.comp
glslang -V --target-env vulkan1.3 -o wrong.spv wrong.comp
spirv-val --target-env vulkan1.3 wrong.spv
./layout_test sparse.spv wrong.spv
# Each negative must exit 1 with the specified diagnostic.
timeout -k 1 15 ./dispatch sparse.spv sparse.spv
timeout -k 1 15 ./dispatch sparse.spv wrong.spv
```

Both positive runs matched all 8,704 output words and 8,192 input and
padding words over 32 dispatches each. The two uniform offsets exchange
places each round. The mask periodically returns to zero. Each output
starts as the complement of its expected value to detect skipped writes.
The duplicate input failed with `duplicate modules`. The changed component
passed layout inspection and failed with `readback mismatch` at the first
output word (192). All 16 entries of the M5 p27.sha manifest verified,
digest `bcea1a7f35ae4630eb1004af4b0843e23cd24d7c0169e7071c24bc22710a2ba6`.

### OpenVX

Apply openvx/mivisionx-halfscale.patch to MIVisionX
`b6943fa50b2ffcbe4b9c3dacbef8d7035c91b997` in a private build.
Add the openvx directory to the include path and set COMMAND_VX_HALF=1
to opt in. The new path only handles BORDER_UNDEFINED and 3 or 5 taps.
The upstream enqueue checks in ago_util_opencl.cpp already report errors.
The earlier suspicion that those calls were unchecked was incorrect.
The alternate kernel avoids AMD-specific pack operations, shared-memory
barriers and four-byte writes across partial output rows. Local size is
chosen by OpenCL. Performance, and the cause of the older 24 failures,
remain unverified.

p24 compiled the actual generator TU with the option on and off and verified
an exact reverse. The generator emits the same body for the two names
in halfscale_test.cpp. With Clang 19 on ARM64 run in a private build folder
with the two files present.

```sh
c++ -std=c++17 -DEMIT halfscale_test.cpp -o emit
./emit > kernel.cl
clang -O2 -x cl -cl-std=CL1.2 -Werror --target=spir64 -emit-llvm -c kernel.cl -o kernel.bc
clang -O2 -x cl -cl-std=CL1.2 -Werror -S -emit-llvm kernel.cl -o kernel.ll
sed -e 's/spir_kernel //g' -e 's/spir_func //g' kernel.ll > arm.ll
clang -O2 -c arm.ll -o kernel.o
c++ -std=c++17 -O2 halfscale_test.cpp kernel.o -o test
./test
```

Only the CPU copy uses the ordinary ARM calling convention. The test
supplies get_global_id and checks every output byte, untouched source,
row padding and guard regions against independent 2D masks. 2,940 cases
matched across 1,154,170 pixels. These are CPU controls, without an
OpenCL runtime or execution on the Pi.

### SYCL compiler inputs

p23 compiled sycl/spvtry.cpp and exercised its control flow with mock
OpenCL callbacks. The old probe could print FAIL while returning zero.
The revised one rejects unsuccessful builds and status queries, missing
or ambiguous providers, empty inputs and failed cleanup. Run from sycl/
with the OpenCL headers. The mock test uses the preserved three kernel
inputs and does not compile them with a GPU driver.

```sh
(cd repro-byval && sha256sum -c SHA256SUMS)
c++ -std=c++17 -Wall -Wextra -Werror spvtry_test.cpp -o testcl
./testcl repro-byval/*.spv
```

### OpenXR queue creation

On the M5, the corrected V3DV driver 8bb810b7 and its predecessor
3341efa8 handled all 448 queue checks across 32 isolated processes.
There were 288 successful device creations with a usable queue and
160 expected VK_ERROR_NOT_PERMITTED results. Both the Vulkan 1.3
extension path and the [Vulkan 1.4 core path](https://docs.vulkan.org/refpages/latest/refpages/source/VkDeviceQueueGlobalPriorityCreateInfo.html)
ran against both binaries. The original probe chained a priority
request even without the extension on a 1.3 instance and did not fail
for a broken fallback.

The M5 directory command-os/work/fp32.lu73WK6t contains xr2/runner,
xr2/root, xr2.root/ and xr2.sha. The 77-entry manifest SHA-256 is
6d1b8e9bf428730517d27a61738372e994e82260073b455b60c2f86fd117b9f2.
The earlier xr1 control stopped on two unexpected diagnostics from the
unextended Mesa DRM shim about missing parameter 4096. Keep it separate.

Compile openxr/gprio.cpp against the checked Vulkan 1.4 headers and
loader. Compile openxr/priority_model.cpp as a shared library against
the r28 v3d_drm.h and libdrm headers. Only use that model before the
Mesa no-device shim inside a private guest with no /dev/dri. No kernel,
runtime installation or Monado patches are needed for this test.

For old, corrected, corrected and old again, vary TEST_PRIORITY_MASK from
0 through 7. The fixture handles parameter 0x1000, rejects submissions
and records each modeled read. Require exactly two model lines on stderr.
Independently compare every requested level with the mask. Bit 0 enables
LOW, MEDIUM is mandatory, and bit 2 enables both HIGH and REALTIME.
Expect 16 records per mask below 4 and 12 for the others, including
implicit default creation and permission-based fallback. Require identical
repeats and equal results after excluding the two distinct cache UUIDs.

These tests exercise the actual user-mode queue setup. They cannot establish
the kernel's live priority mask, scheduling behavior, Monado session state,
swapchain progress or headset output. The earlier stall after swapchain
creation remains open. Keep the no-realtime override disabled when testing
the native path.

### WebGL subset accounting

For [Khronos WebGL 3944321](https://github.com/KhronosGroup/WebGL/blob/3944321/sdk/tests/webgl-conformance-tests.html)
use the exact page list selected before the run, one URL per line. Supply
the original plain-text `/finish` body without reformatting. The older
summary can omit failing or timed-out pages that also have skips but no
successful subtest. Retain those logs for diagnosis only.

```sh
rustc --edition=2021 -Dwarnings --test webgl/report.rs -o tests
./tests
rustc --edition=2021 -Dwarnings -O webgl/report.rs -o audit
./audit 2.0.1 expected.urls original.results
```

Use 1.0.4 for that harness version. Exit 0 means every requested page
reported at least one subtest and every one succeeded. Exit 1 means an
incomplete selection, exit 2 an invalid report or manifest. An excluded
page is acceptable only when all its subtests were skipped. The upstream
reporter includes skips in its failed count and gives page failures
precedence over timeouts. The reader reconstructs those totals and both
URL lists before splitting out the skips. A subset pass confers no credit
on unrequested pages. Verify that the selection, browser process, real
renderer and device health match the external run record separately.

The M5 r27 guest passed five fixture tests and both exit-code checks in
`fps-window-1221/web1`. A mixed three-subtest page correctly retained a
failure, a timeout and a skip. This checks the reader only. The current
Firefox failure pages still require capture and replay.
