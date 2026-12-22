# Programmable stages and dynamic texel buffers

Focused regressions for the Pi 5. Keep these workloads separate from the
older API checks and from full Khronos suites. All device binaries require
independent operator review, an identified provider and process, a bounded
supervisor and clean reset and engine evidence. No changes to the installed
drivers are needed.

## GL 4.6 and ES 3.2

The old `isopt.gs` test in [stageprobe](../../gl46/tests/stageprobe.c) asked
for four triangles with space for eight integers. Feedback expands each
four-vertex strip into two triangles. Two strips therefore write twelve
integers. The corrected test binds exactly twelve, checks every value and
verifies that four more integers remain untouched. The TES-only case binds
two integers. That case already had enough space. Its historical failure
and the [five older CTS failures](g26.txt) still need direct replay.
Changing a local probe cannot repair a failure in an independent test.

[points.cpp](points.cpp) draws 121 one-vertex patches on each profile.
It cycles through isolines, triangles and quads, first capturing the
evaluation shader output under discard, then expanding each point to two
triangles in a geometry shader. All stages carry a changing integer.
The test checks 542 primitives, 1,262 captured integers, both sides of
every feedback range and 123,904 RGBA32UI pixels per profile. The
discard draws must preserve the clear color. A one-second sync wait
precedes each readback. The whole client has a 20-second alarm.

Build in a private Linux ARM64 SDK with EGL, GLVND, libdrm and Rust.
From this folder with an empty absolute scratch directory in `OUT` run

```bash
set -eu
guard=$(realpath ../../perf/bundle/standards-1219/focus/physical-gl)
(cd "$guard" && sha256sum -c sources.sha)
cc=(g++ -std=c++17 -O2 -Wall -Wextra -Werror)
"${cc[@]}" points.cpp -lGL -lEGL -o "$OUT/points"
"${cc[@]}" -DSHORT_CONTROL points.cpp -lGL -lEGL -o "$OUT/short"
for es in 0 1; do
    "${cc[@]}" -DDEVICE -DVOTE_STAMPS=121 -DTEST_ES=$es -I"$guard" \
      -I/usr/include/libdrm points.cpp "$guard/probe.cpp" -pthread \
      -lEGL -lGL -o "$OUT/device$es"
done
rustc --edition=2021 -Dwarnings --test point_read.rs -o "$OUT/testread"
"$OUT/testread"
rustc --edition=2021 -Dwarnings -O -C strip=symbols point_read.rs -o "$OUT/reader"
```

Use separate software and V3D environments with no DRM nodes. The
`compile gl` and `compile es` arguments require the V3D no-op shim.
Require 121 submissions, COMPILE_ONLY_PASS, no stage rejection and the
correct renderer, API and shader language strings. The known shim-only
GET_PARAM 4096 message is excluded from hardware expectations.
The compile route deliberately performs no readback. Use `ref gl` or
`ref es` on Debian Mesa 25.0.7 llvmpipe without a shim. Require two
identical successful runs per profile and a failure with `short` on
the first GS draw. No version or capability overrides.

```text
reader reference gl45-control OUT ERR STATUS
reader reference es32 OUT ERR STATUS
reader device gl46 OUT ERR STATUS DRM_ID BEGIN_US END_US
reader device es32 OUT ERR STATUS DRM_ID BEGIN_US END_US
```

For hardware review use the existing afapigl01 and afapies01 supervision,
only device0 for GL and device1 for ES, no arguments. Each emits CONTEXT
and READY, waits two seconds and leaves another two seconds after final
finish. Require the pinned V3D stack, the sole submitting render client,
engine progress, original map and health checks, and 364 zero reset
triples between the independent monotonic bounds. STATUS contains 0
followed by one newline. The reader checks the exact 121 intermediate
hashes and final `936cb519` for each profile. Keep probes and references
out of timing comparisons.

## M5 results

The private ARM64 guest directory under `command-os/work` is
`five21.beeYzLxq`. Empty RAM and overlay paths were checked after builds.
The 4.6 stageprobe built unmodified apart from the correction. For the
software replay only, both comparison sources requested a 4.5 context
and used version 450 in place of 460. The older test reproduced two
triangles where it expected four. Both full corrected 86-case runs
passed with identical output SHA-256
`eac61f21f6cbf10102e9f82df611c6a1b5dc3909eca3a48fea1247ac2defa767`
in `st1.root`. This is the local stage probe, not 86 CTS cases.

In `gl4.root`, V3D c6068867 compiled both profiles with the 460 core
and 320 es shader headers. The software control passed twice per profile
and both negative tests reproduced the short count. See `product.sha`
for both guarded devices and the reader. The software desktop result is
GL 4.5 only.

## Vulkan 1.4 driver, Vulkan 1.2 client

Use [the original dynamic binding harness](../../perf/bundle/standards-1219/focus/texel/README.md)
with its 19 pinned files, including the unchanged device checks. Copy into
empty scratch before applying [rgb.patch](rgb.patch). The original test
must remain runnable. This variant replaces the two R32 views with a
four-element R32_UINT view and a five-element R32G32B32_UINT view. Both
start at byte 192 of independent 256-byte buffers. Query and require
uniform texel support and alignment before running. The RGB view ends
four bytes before its buffer ends. This aligned test exercises RGB
repacking and array selection. It does not test sub-64-byte alignment.

Each of ten submissions selects one index with push constants and
dispatches sixteen times. Verify every component including the default
zero and one channels. Fold the reported number of elements into each
word. The fetch index uses the expected length, so a wrong reported size
cannot direct a fetch outside the view. Each fence must finish within
three seconds. Also compare both original inputs, both output guards
and the independent little-endian Rust result.

Build from an empty Linux ARM64 scratch populated per the texel README,
using `FIVE` as the absolute path to this folder. Use Vulkan-Headers
1.4.363, glslang, SPIRV-Tools and the ARM64 SDK.

```bash
set -eu
patch -p1 --fuzz=0 < "$FIVE/rgb.patch"
echo '46743f98cbd081f80f724bc55d02fc01779e449b4b3b6423fb957bc4e7b6fd8a  work.hpp' | sha256sum -c -
cp "$FIVE/rgb.comp" .
glslang -V --target-env vulkan1.1 -o rgb.spv rgb.comp
spirv-val --target-env vulkan1.1 rgb.spv
glslang -V --target-env vulkan1.1 --vn shader -o shader.hpp rgb.comp
cc=(g++ -std=c++17 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers)
"${cc[@]}" reference.cpp -l:libvulkan.so.1 -o ref
"${cc[@]}" trace.cpp -l:libvulkan.so.1 -o trace
"${cc[@]}" -I/usr/include/libdrm device.cpp probe.cpp -pthread -l:libvulkan.so.1 -o device
rustc --edition=2021 -Dwarnings -O -C strip=symbols receipt.rs -o receipt
rustc --edition=2021 -Dwarnings -O -C strip=symbols "$FIVE/rgb_read.rs" -o rgb_read
./rgb_read --expected >expected.bin
```

Use isolated directories for the positive runs and all controls. On M5
`rgb2.root` the two lavapipe streams matched C++ and Rust for all 2,560
payload and 320 guard words. The 11,520-byte expected stream SHA-256 is
`9474b9f00feee8618e5c69a1f75846dd3a9a9b90803a1cf1958a3869c306e818`.
Flipping bytes at offsets 0, 64 and 11,519 in separate copies failed
the reader. A shader using `(n+index)<<24` in place of `n<<24` failed
at submission index one, word 16. Rebuild that control separately.
The guarded device binary exited 64 without DRM as required.

The no-op V3D trace on 8bb810b7 used the 1.4.370 loader and reported
V3D 7.1.10.2. The SPIR-V contains OpImageQuerySize and OpImageFetch.
The lowered NIR includes four handle-based fetch sites, three for RGB
and one for R32. The compiler reported 208 instructions and no spills.
The trace produces no pixels or device computation results.

For eventual hardware review, keep the sealed `/run/command-clear40`
candidate layout and the established texel supervisor with independent
file digests, maps, render identities, CSD progress and bounded elapsed
time. Use only the uninstrumented device binary, `receipt OUT ERR STATUS
DRM_ID BEGIN_US END_US`, and `rgb_read words.bin`. Require TEXEL_PASS,
ten fence records, all 31 successful reset checkpoints and an exact
stream match. No GL or Vulkan device run is implied by a software pass.

### Checking the actual submission list offline

The old [v49 notes](../../vk14/STATUS.md#0034-descriptor-indexing-default-v49)
describe the implementation of RGB32 fetches and unnormalized samplers.
This test exercises the former. It is a regression check on a later
binary. The earlier v19 warning alone cannot establish a missing feature.

For the separate M5 recording test only, compile the trace with
`record.hpp` included. Use only the device-free guest with the V3D
no-op shim. The extra shared object records allocation results and
submitted BO lists. Neither the trace client nor this library belongs
in the device package.

```bash
"${cc[@]}" -include "$FIVE/record.hpp" trace.cpp -l:libvulkan.so.1 -o marked
"${cc[@]}" -shared -fPIC -I/usr/include/libdrm -Iuapi "$FIVE/submit.cpp" -ldl -o submit.so
rustc --edition=2021 -Dwarnings --test "$FIVE/residency.rs" -o residency_tests
./residency_tests
rustc --edition=2021 -Dwarnings -O "$FIVE/residency.rs" -o residency
test ! -e /dev/dri
for n in 1 2; do
    mkdir "marked$n"
    (cd "marked$n" && timeout 20 env VK_DRIVER_FILES="$ICD" \
      MESA_SHADER_CACHE_DISABLE=true V3D_DEBUG=shaderdb \
      LD_PRELOAD="$PWD/../submit.so:$SHIM" ../marked >sub 2>err)
    ./residency "marked$n/sub"
done
```

Use absolute paths to the isolated 8bb810b7 ICD and 02098359 no-op
shim. In `rgb3.root` the two submission logs were identical, digest
`58167f8a0788b48b18d1ae1660f69b8e331e979e4a5607180568e772c3a55091`.
Both runs independently identified handles 8, 9, 10 for the inputs and
output and 11 for the descriptor pool. All four appeared in every one
of 160 six-handle jobs. The test rejects removal of each of those four
handles at every job position even when the total count stays six.
A submitted handle proves membership in that list only. Pixel and word
results on the physical GPU remain a separate check.

Verify the [ARM64 products](products.sha) relative to the private M5
directory. The two guarded Vulkan builds in rgb2.root and rgb3.root
were byte-identical. Source pins in [sources.sha](sources.sha) are
relative to this directory. The initial GL package fetch in a user
namespace, an early Rust type inference error and the absence of the
guest patch utility interrupted development runs. The successful runs
verified packages before entering the namespace and used an exact
host-applied work.hpp checked against its digest in the guest.

## Targeted OpenGL CTS compiler and linker selection

`link1.root` used the pre-existing ARM64 surfaceless glcts from
`claude-gl46/cts` on M5. Source revision
`6343a79c01cdd888ac292a9288dc8daaa1dac210`, executable SHA-256
`f07752f25cf024f31e4794a406ac35e5dbdee5667ad8a3d199c3840b5fd70b34`.
The [platform build](../../gl46/scripts/cts-build.sh) requests the
surfaceless platform explicitly and selects the desktop EGL config
for desktop contexts. Use this for local development only.

Both main mustpass lists contain all [31 case suffixes](link-cases.txt),
13 geometry linking and 18 tessellation compilation and linking error
cases. `link.rs` prints the profile-specific list with one argument and
audits the text QPA with two. It requires one result per ID, the exact
case paths and the expected build and renderer metadata. Exit status
is 0 for all pass, 1 for a complete selection with other outcomes,
2 for an invalid or incomplete receipt. Check the process exit status,
ICD or EGL mapping, environment and error stream separately.

| API selection | Pass | Fail | Unsupported | Shader versions seen in logged sources |
| --- | ---: | ---: | ---: | --- |
| KHR-GL46 | 31 | 0 | 0 | 440 |
| KHR-GLES32.core | 31 | 0 | 0 | 320 es |

The 460 core compilation check is the separate points workload above.
Both CTS selections exited 0. Each stderr contained one unknown
GET_PARAM 4096 and 31 export failures in the no-device environment.
No window-system, GPU readback or conformance credit. The negative
tests intentionally exercise programs that must be rejected.

To repeat in the isolated SDK, give OUT a fresh absolute path, GLCTS
the pinned executable, VENDOR a private EGL vendor JSON for 6ee60462,
LIBS the isolated c6068867 GL loader path including a3647e20 GBM and
ADB60E8A Expat, and SHIM the same absolute path as above. Retain
the gl_cts data directory beside the executable.

```bash
set -eu
test ! -e /dev/dri
rustc --edition=2021 -Dwarnings --test link.rs -o "$OUT/link-tests"
"$OUT/link-tests"
rustc --edition=2021 -Dwarnings link.rs -o "$OUT/link"
for api in gl46 es32; do
    "$OUT/link" "$api" > "$OUT/$api.txt"
    (cd "$(dirname "$GLCTS")" && timeout -k 2 32 env \
        __EGL_VENDOR_LIBRARY_FILENAMES="$VENDOR" EGL_PLATFORM=surfaceless \
        MESA_SHADER_CACHE_DISABLE=true LD_LIBRARY_PATH="$LIBS" LD_PRELOAD="$SHIM" \
        "$GLCTS" --deqp-caselist-file="$OUT/$api.txt" \
        --deqp-log-filename="$OUT/$api.qpa" --deqp-surface-type=pbuffer \
        --deqp-gl-config-name=rgba8888d24s8ms0 --deqp-log-images=disable \
        --deqp-surface-width=64 --deqp-surface-height=64 \
        >"$OUT/$api.out" 2>"$OUT/$api.err")
    "$OUT/link" "$api" "$OUT/$api.qpa"
done
```

M5 QPA SHA-256 records in `link1.root`, including session-specific paths and times

```text
4c4a5e94136b4bf2900e031fdcbb1b4933efa626939d6e360c25502b86c28839  gl46-main.qpa
f1630474c77424523b8951444c7e80c4ca51044259a06d566bf90601fae5a8b7  gles32-khr-main.qpa
```

## Replay the five remaining g26 failures

Use the pinned Surfaceless glcts executable above. The set is the four
remaining stage failures plus cull distance coverage from the
[g26 report](../../gl46/STATUS.md). The earlier named uniform block
failure passed on g26. For the literal replay use [g26.txt](g26.txt).
It preserves the original GL40 identifiers from [gl40-codex](../../gl46/cts-lists/gl40-codex.txt)
and GL46 cull coverage. For the separate all-GL46 selection substitute
`stages` for `g26` in both the reader and filenames. Receipts cannot
be exchanged across the two profiles. Build and run the reader
separately from the supervised renderer.

```bash
rustc --edition=2021 -Dwarnings link.rs -o "$OUT/link"
"$OUT/link" g26 | cmp - g26.txt
# Under the operator's supervisor with the selected GL provider
EGL_PLATFORM=surfaceless MESA_SHADER_CACHE_DISABLE=true timeout -k 2 60 \
  "$OUT/glcts" --deqp-caselist-file="$PWD/g26.txt" --deqp-watchdog=enable \
  --deqp-log-shader-sources=disable --deqp-log-filename="$OUT/g26.qpa" \
  --deqp-surface-type=pbuffer --deqp-gl-config-name=rgba8888d24s8ms0 \
  --deqp-log-images=disable --deqp-surface-width=64 --deqp-surface-height=64
# Preserve the original exit status, stdout, stderr and QPA even on failure
"$OUT/link" g26 "$OUT/g26.qpa"
```

The reader returns 0 for five passes, 1 for any non-pass in a complete
selection and 2 for an invalid receipt. Check process status, external
observation, provider mapping and diagnostics independently. The M5
no-device rehearsal needed only the ELF and list in addition to dynamic
libraries. Both selections returned five failures with no GPU readback.
These exercise the negative reader path and give no hardware verdict.
The g26case.root QPA SHA-256 was
`5266f594758a77946923322365d93a35b3319b497ae8e3c93ac28ef0bc7bee3e`.

## Additional compiler and API controls

The M5 ran a second selection from the same pinned mustpass lists and
glcts with the original c6068867 GL provider in the no-device shim.
The GL selection covers cull distance, six base-vertex argument rules,
FP64 errors and constructors, atomic counter errors and subroutine rules.
The ES selection covers indexed draw buffers, layered geometry framebuffer
errors, uniform precision, qualifiers, initializers and integer mix.
Use the link run above with `contract-gl` and `contract-es` as reader
modes and the corresponding .txt files. Keep test data available as in
the original link run. The reader enforces exact case membership. Neither
these tests nor the link runs qualify any rendering results. The shim
reported export errors and has no GPU.

| M5 pair1.contract | Pass | QPA SHA-256 |
| --- | ---: | --- |
| [Desktop](contract-gl.txt) | 23/23 | 4a0eec55f499dab9d6f9ee11c70d7af274b1ec5bfb8e97db4cb91cba98a6a5f6 |
| [ES](contract-es.txt) | 11/11 | 711a4e56ce048330667379619941cfe0964e9fc2b4f83370b9efe9b10d06455d |

## Signed base vertex and point-mode tessellation

[index.patch](index.patch) isolates base vertex, range and instanced
calls in the existing five-stage test. It reads a nonzero element-buffer
offset and uses bases +2 and −3. A distinct integer attribute and
gl_VertexID both contribute to the value passed through tessellation
and the optional geometry stage. The host adjusts the input uniform
independently so the final feedback, pixels and hash must still match the
original draw-arrays control. The test does not substitute for the CTS
AEP_shader_stages case.

Make private copies of points.cpp and point_read.rs outside the checkout.
Use `git apply /absolute/path/to/index.patch` in that directory, then
check [indexed.sha](indexed.sha). Use the original compiler commands
and guard path above. Retain the unpatched guard and input files. The
separate reader demands INDEX_PASS, so a points transcript cannot qualify
an indexed draw even with the same final hash. Reverse the patch with
`git apply -R` and compare both originals.

In M5 index1.root both c6068867 profiles compiled 121 draws with no
unsupported draw or stage messages. The only shim error was the expected
GET_PARAM message. Mesa 25.0.7 llvmpipe passed two runs per profile
(GL 4.5 control and ES 3.2), including the 123,904 pixels per run. Both
short-buffer controls observed two primitives when four were expected.
The reader rejected the regular draw-arrays transcripts. Use only
[indexed-products.sha](indexed-products.sha) for these two device
clients and their reader, with the same individual supervision and
separate stdout, stderr, status, DRM and clock evidence described above.
No indexed device result yet.

The [dynamic Vulkan discard test](dynamic/README.md) is a separate
private driver comparison. It uses no GL or ES binaries.

## Independent software replay control

For M5 sw26.root the same f07752f2 glcts ran with the pinned Debian
Mesa 25.0.7 llvmpipe software stack, no device, no shim, no version
overrides and no GL CTS data directory. Keep the same timeout and
surface flags as g26 and use `link software-g26` to generate the list.
This renderer's maximum core version is 4.5. It ran the four original
GL40 test IDs plus KHR-GL45.cull_distance.coverage. All five passed,
exit zero and empty stderr. QPA SHA-256 was
`f9a4a17defeae24c2172a303bb48d5fba1715854143da7804739e11df37f4f4a`.
The reader requires the software renderer in that mode and rejects
this receipt in both V3D modes. This cannot close the GL46 cull case.

The same run deliberately corrupted the indexed shader's input by
one. Both software profiles detected the first mismatched feedback word.

## Build Vulkan and Gallium together

The [GL and ES discard test](glstore/README.md) and
[dynamic Vulkan test](dynamic/README.md) share the Broadcom compiler.
Use [joint.series](joint.series) once on a private, clean Mesa tree at
5040b58efe5f8b3894ef58aafa6b9ea67698f25f with the de4ef023 export.
This sequence includes the static discard patch in full. Do not apply
its compiler hunks a second time. The Vulkan counter and scheduling
changes also affect code linked into Gallium.

Use an absolute path for FIVE and a private SDK build directory for BUILD.
Verify the starting tree before applying changes. Use a fresh tree if a
check fails. Do not overwrite a packaged library or reuse a shader cache.

```bash
set -euo pipefail
(cd "$FIVE" && sha256sum -c joint.series)
test "$(git rev-parse HEAD)" = 5040b58efe5f8b3894ef58aafa6b9ea67698f25f
test -z "$(git status --porcelain)"
echo "de4ef02374f76eb69ad70fbd8f215482aed8a1b53ed455ae50cb00082d8e9234  $EXPORT" | sha256sum -c -
git apply "$EXPORT"
sha256sum -c "$FIVE/glstore/a.sha"
while read -r hash file; do
    git apply "$FIVE/$file"
done < "$FIVE/joint.series"
grep 'src/broadcom/vulkan/v3dv_pipeline.c$' "$FIVE/dynamic/after.sha" | sha256sum -c -
ninja -C "$BUILD" -j3 src/broadcom/vulkan/libvulkan_broadcom.so \
    src/gallium/targets/dri/libgallium-27.0.0-devel.so
# Run the private checks before undoing the patches.
tac "$FIVE/joint.series" | while read -r hash file; do
    git apply -R "$FIVE/$file"
done
sha256sum -c "$FIVE/glstore/a.sha"
git apply -R "$EXPORT"
test -z "$(git status --porcelain)"
```

On the M5, glstore/combo.display built both libraries in one Linux ARM64
tree. V3DV matched 6373abfde9945959665b86e90762de860ba558f912ef369af3a6ec75f3a6de45
byte for byte. The joint Gallium library was
777d7e209ebaccac8dc3c49c84e4085bb6f793f68f214be30d96d9c253bb943e.
For GL 4.6 and ES 3.2 the full storage-write compiler logs matched
the isolated 01fee3cb logs byte for byte, including all 14 programs
per API. All 967 earlier point-mode shader statistics records per
API also matched. All four compiler runs completed their 121 draws
without a device. The build verified source reversal and empty
temporary mounts. This combined library is separate from the private
01fee3cb device comparison and has no physical readback yet.

## Exact five-case software comparison

The M5 ran the original list including KHR-GL46.cull_distance.coverage
with Zink over lavapipe in z1.root. This second reference requires
neither the GL45 substitution nor a version override. It tests the case
list and expected behavior through an independent renderer. It does
not test the Pi's Gallium or Vulkan driver.

The guest had no /dev/dri. Use the same glcts, command line, case
lists and surface settings as the historical replay above. In private
scratch use Debian ARM64 Mesa 25.0.7-2+deb13u1. Set ROOT to the extracted
usr/lib/aarch64-linux-gnu, VENDOR to its 50_mesa.json, LVP to the
lavapipe ICD manifest with an absolute path and LIBS to the remaining
loader dependencies. Keep the whole environment separate from the
hardware supervisor. Do not inject the shim.

```bash
test ! -e /dev/dri
test -z "${LD_PRELOAD:-}"
export LIBGL_DRIVERS_PATH="$ROOT/dri" LD_LIBRARY_PATH="$ROOT:$LIBS"
export __EGL_VENDOR_LIBRARY_FILENAMES="$VENDOR" VK_DRIVER_FILES="$LVP"
export LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=zink MESA_LOADER_DRIVER_OVERRIDE=zink
export LP_NUM_THREADS=3 EGL_PLATFORM=surfaceless MESA_SHADER_CACHE_DISABLE=true
# After running the four selections separately with their pinned lists
for p in g26 stages contract-gl contract-es; do
    "$OUT/link" "zink-$p" | cmp - "$p.txt"
    "$OUT/link" "zink-$p" "$OUT/$p.qpa"
done
```

The two five-case selections overlap. All four commands exited zero
with empty stderr. The reader checked the renderer string, release,
case identifiers and results, then refused each software log in V3D mode.

| Selection | Passed | QPA SHA-256 |
| --- | ---: | --- |
| Historical GL40 and GL46 | 5/5 | f7325955297facd67c30b130a00dc3771801f43920d621f8578035e52cc8379e |
| Current GL46 | 5/5 | afb682f8c3263b504709773014a709dac650146aac599cf5c68b57e20a65602f |
| Desktop compiler and API controls | 23/23 | 5fbf2e8b0e91c0ae3cab9133ea8def18b802979cf9e85dbf9e138cb295da49c2 |
| ES compiler and API controls | 11/11 | 7622aadffe4ef9526ee4fd171d01c9a1166852b73c3c8f30db33831bcea10a41 |

Pinned reference libraries

```text
a8c1b59f6a80a0685d87735c4f6026ebc8f6508394f10f113eef345345f9a86d  libgallium-25.0.7-2+deb13u1.so
3a2c60d5ace3507ed808014ff1e7e151f2b1c52c69a141e75b3323c6bcdb3963  dri/zink_dri.so
77229fa4fd9136f8e471ea0d9f95909d0966db401259d5bef3b14382d9d71f64  libEGL_mesa.so.0
22b6ce3145007566e3e47ce1f379135ba9b83e734cba2edc2d0c3e1b28ffeea7  libvulkan.so.1
c358e5a70683135b4ac224acdf4fa30ffd4115ce9469f4084c6ba35c744eb4ad  libvulkan_lvp.so
```

The original four GL40 names were also matched exactly against
gl/khronos_mustpass/main/gl40-main.txt at
ecaf3c8040b2d532e18b3e5d27606b1c371964a9d62dac5af550d10b8e40338a.
The GL46 cull name and every entry in stages.txt matched gl46-main.txt.
These are small selections within the respective suites.

## Compare full shader profiles in software

Use [zink.patch](zink.patch) only on private copies of the three
workloads. It requires GL 4.6 core with GLSL 4.60 or ES 3.2 with
GLSL ES 3.20 and checks the exact Zink software renderer. Compiling
this patch with DEVICE is an error. The original clients, including
their provider checks, are unchanged. No shader math, tolerances or
pixel expectations differ. The independent [Rust test](zink.rs)
uses the original CPU calculation from each point_read.rs and
rejects cross-use of the software results.

Starting in a fresh directory with the Zink environment above on the
device-free ARM64 guest, set FIVE to this source folder. The common
patch ends at the shader version line because each workload has
different code immediately afterwards. Check the generated file hashes
before compilation.

```bash
set -euo pipefail
cp "$FIVE"/{zink.rs,zink.patch,zink.sha} .
for t in point index store; do
    mkdir "$t"
    cp "$FIVE"/{points.cpp,point_read.rs,zink.rs} "$t/"
    (
        cd "$t"
        case "$t" in
          index) git apply "$FIVE/index.patch"; sha256sum -c "$FIVE/indexed.sha" ;;
          store) git apply "$FIVE/glstore/client.patch"; sha256sum -c "$FIVE/glstore/client.sha" ;;
        esac
        git apply --unidiff-zero ../zink.patch
    )
done
sha256sum -c zink.sha
for t in point index store; do
    g++ -std=c++17 -O2 -Wall -Wextra -Werror "$t/points.cpp" -lGL -lEGL -o "$t/run"
    for api in gl es; do
        for i in 1 2; do
            timeout -k 2 22 "$t/run" ref "$api" >"$t.$api.$i" 2>"$t.$api.$i.err"
        done
    done
    WORKLOAD="$t" rustc --edition=2021 -Dwarnings --test "$t/zink.rs" -o "$t/check"
    "$t/check"
done
```

In M5 zwork1.root, each of the six workload and profile pairs ran
twice. All 12 runs exited zero with empty stderr. Repeats matched
byte for byte. Every draw hash also matched the direct llvmpipe
GL 4.5 or ES 3.2 control. The Rust tests independently verified
the full Zink logs and refused the earlier direct reference headers.
The guest returned running with no scratch mounts. Across all runs,
1,452 draws checked 1,486,848 integer pixels.

| Workload | GL 4.6 and GLSL 4.60 | ES 3.2 and GLSL ES 3.20 | Final hash |
| --- | ---: | ---: | --- |
| Point-mode feedback | 2 × 121 | 2 × 121 | 936cb519 |
| Signed base vertex | 2 × 121 | 2 × 121 | 936cb519 |
| VS and GS stores with discard toggled | 2 × 121 | 2 × 121 | 0ce74f6b |

The exact number of operations here is a regression expectation for
these clients and builds. Other implementations can invoke pre-raster
stages more than once. In particular, the
[Vulkan shader invocation rules](https://docs.vulkan.org/spec/latest/chapters/shaders.html)
do not require a universal one-to-one vertex execution count. Preserve
a difference for diagnosis and check missing writes separately from
additional invocations.

## Tessellation and feature-dependent Vulkan caches

The [follow-up](tess/README.md) documents the two private compiler
builds, an isolated Vulkan cache fix against the exact installed
source, and the GL and ES replay lists. Both V3D no-device runs had
17 GL failures, including four component limits below the required
minimum. Preserve those results independently of the successful
software runs. Neither trial changes the physical driver.
