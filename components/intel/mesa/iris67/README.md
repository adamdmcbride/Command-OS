# Iris67 on the MacBookPro11,1

This is a Linux Mesa 27.0.0-devel build for Intel 8086:0a2e. Its Vulkan
registry and headers are updated together to 1.4.371. The runtime probes
record what each library advertises. No version overrides are required.

## How the builds differ

Follow the [source replay](../README.md). All three exports include the following work
after the original 39 patches.

* `unified-vk.patch` adds the Iris66 GPL B and compute image changes to
  Claude's HasVK v48. Graphics pipeline libraries can be linked with the
  experimental ray-tracing pipeline disabled. The default 2D limit is
  8,192 with 8× depth/stencil. Only the Iris 5100 compute profile sets
  `HASVK_HSW_COMPUTE_IMAGES=true` before instance creation. Its 16,384 limit
  excludes 8× depth/stencil from both device and format queries. Both profiles
  use the same HasVK library. BGRA8 storage texel writes use typed surfaces.
* `unified-zink.patch` widens sampler and storage image binding bookkeeping
  for the OpenCL workloads.
* `unified-rusticl.patch` handles file sizes in 64 bits, specializes typed
  reads for Zink on this PCI ID and caches the current format combination.
  It preserves the other series' NIR address size and Crocus queue selection.
* `rusticl-meson.patch` restores the four Mesa build definitions for syn,
  quote, proc-macro2 and unicode-ident from the Iris66 build source. The Git
  base has their wrap files but omits their packagefiles. Meson needs both
  when using the offline cache. The crate contents remain external.
* `recovered.patch` carries over the remaining changes from the Iris CM,
  Iris65 and Iris66 sources. It handles absent independent descriptor sets,
  maps just the requested arena range for 32-bit clients and preserves
  geometry stream statistics in the GS key. Other changes cover image
  formats, tessellation barrier ordering, trailing Crocus unbinds, half
  packing in the vec4 backend, synchronization, presentation and the
  1.4.371 Vulkan registry. The Mesa feature generator looks up instance
  extensions in the instance table. Editing generated C files would lose
  that fix on a fresh build. The mock DRM relocation checks live in the
  test shim, outside the device runtime.

The 14 entries in [EXTRA.sha256](EXTRA.sha256) include v49–51, the shared
ELK FP16 lowering and long-loop pads, clustered boolean reductions, unsized
uniform arrays, global byte-read header mask A, generic OpenCL addressing,
Crocus FP16, sampler limits, LATC and integer functions. The [59th patch](byte-read.patch) adapts the
[alternative sub-dword load implementation](../shared/elk-hsw-global-subdword-loads.patch).
For small stateless loads it uses aligned untyped reads on Haswell. When the
address is dynamic, it selects the next word only if the requested bytes
actually straddle the boundary. This avoids a speculative read beyond the
allocation's last page. The separate header fix remains for stores. The vec4 sampler variant
conflicts with the selected implementation. The earlier HasVK development
patches are incorporated in the consolidated v48 series. The VA and hybrid
video changes target separate repositories. Applying those files to Mesa
would mix independent drivers. The two extra ELK scheduling experiments
were held back for lack of measured hardware improvements in the
[performance report](../perf/STATUS.md). See [the historical experiments](../experiments/iris16/README.md).

### Separate Highwater experiment

`--export-highwater` applies the externally maintained Highwater compiler
patch on top of the byte-read variant. It requires the separately supplied
file `components/intel/mesa/vulkan/final/post/hasvk-hsw-highwater.patch` at
SHA-256 `c7e38906dd49a1396e2e869557fa80327156605f2f064cb7f05c5b1f8380831a`.
The export must match tree `4819f188c4e6412f61fc9aa28a3c48f2b15b2467`.
Other exports have no dependency on this file. The M5 checked the source
merge and its reversal and built HasVK for both widths. The combined
experimental build lost six passes in the optional RT selection.
Keep it out of the regular launchers. See [the results](RESULTS.md).

## Build inputs and targets

The M5 Linux VM uses an ARM64 host with GCC 14 Linux cross compilers for
x86_64 and i686, Meson 1.7, Ninja, host Mesa CLC tools, Rust 1.85.1 with
both GNU targets, bindgen 0.71.1, and target LLVM, Clang and SPIR-V
translator 19.1. Each width needs matching target headers, libraries and a
pkg-config sysroot. Use Expat 2.8.2 headers with the Command OS system
runtime. The newer headers introduced an unavailable
`XML_GetCurrentByteIndex64` reference in a previous build.

The three Meson configurations are separate builds of one source export.
Use a clean build directory per API and width. Set `CROSS` to the matching
Meson machine file. The graphics machine files use `-march=haswell
-mtune=haswell`, with `-fno-semantic-interposition` for HasVK. Run the
following from the parent of the exported `mesa` directory. Set `BITS` to
32 or 64 and `JOBS` to the available CPU count.

```sh
meson setup "vk$BITS" mesa --cross-file="$VK_CROSS" \
  -Doptimization=3 -Dbuildtype=release -Dplatforms=wayland,x11 \
  '-Dgallium-drivers=[]' -Dvulkan-drivers=intel_hasvk -Dglx=disabled \
  -Degl=disabled -Dgbm=disabled -Dllvm=disabled -Dmesa-clc=system \
  -Dspirv-tools=disabled -Dintel-rt=disabled -Dbuild-tests=false \
  '-Dvideo-codecs=[]' -Dcpp_std=c++17 -Dwrap_mode=nofallback
ninja -C "vk$BITS" -j "$JOBS" src/intel/vulkan_hasvk/libvulkan_intel_hasvk.so

meson setup "gl$BITS" mesa --cross-file="$GL_CROSS" --buildtype=release \
  -Doptimization=2 --wrap-mode=nofallback -Dplatforms=wayland,x11 \
  -Dgallium-drivers=crocus '-Dvulkan-drivers=[]' -Dglx=dri \
  -Degl=enabled -Dgbm=enabled -Dglvnd=enabled -Dgles1=enabled \
  -Dgles2=enabled -Dllvm=disabled -Dmesa-clc=system -Dintel-rt=disabled \
  -Dbuild-tests=false '-Dvideo-codecs=[]' -Dcpp_std=c++17 \
  -Dgallium-va=disabled -Dlibdir=lib -Dprefix=/opt/command-os/intel-gl
ninja -C "gl$BITS" -j "$JOBS"
DESTDIR="$PWD/pkg$BITS" meson install --no-rebuild -C "gl$BITS"
```

For Rusticl supply the four source archives named and hashed in the Mesa
wrap files under `mesa/subprojects/packagecache`. Set
`BINDGEN_EXTRA_CLANG_ARGS` for the chosen target, sysroot and Clang resource
include directory. The cross file must specify target Rust and llvm-config.

```sh
meson setup "cl$BITS" mesa --cross-file="$CL_CROSS" --buildtype=release \
  --wrap-mode=nodownload --prefix=/opt/command-os/iris-cl27 --libdir=lib \
  -Doptimization=2 '-Dplatforms=[]' -Dgallium-drivers=zink,crocus \
  '-Dvulkan-drivers=[]' -Dglx=disabled -Dopengl=false -Dgles1=disabled \
  -Dgles2=disabled -Degl=disabled -Dgbm=disabled -Dgallium-rusticl=true \
  -Dgallium-va=disabled -Dllvm=enabled -Dshared-llvm=enabled \
  -Dmesa-clc=system -Dintel-rt=disabled '-Dvideo-codecs=[]' \
  -Dcpp_std=c++17 -Dbuild-tests=false -Dmesa-clc-bundle-headers=enabled \
  -Dstatic-libclc=all
ninja -C "cl$BITS" -j "$JOBS" src/gallium/targets/rusticl/libRusticlOpenCL.so.1.0.0
```

## Stage a private Command OS runtime

Build `graphics.cpp` and `compute.cpp` as Linux x86-64 C++20 executables
named `iris-graphics-unified` and `iris-opencl31-unified`. Place both in
`BINARIES` with the following files from **one** source tree and build.

| Files in BINARIES | Source |
| --- | --- |
| `hasvk{32,64}.so` | The two `libvulkan_intel_hasvk.so` files |
| `rusticl{32,64}.so` | The two `libRusticlOpenCL.so.1.0.0` files |
| `lib{32,64}/` | GL install's `lib*.so*`, `dri/` and `gbm/`, preserving relative symlinks |

Compile `stage.rs` for x86-64 Linux with Rust 2021. Run the following as
the normal Command OS user. Set `PACKAGE` to a new directory on the
same filesystem as the Iris66 packs. Staging shares those two archives
via hard links, checks the target ELF headers, assembles the two ICD paths
from the same library per width and checks SHA-256 inventories. Verify
the build hashes against your own build record before staging. The [58-patch lab inventory](BUILD58.sha256) records the six core
libraries from the M5 build. It can be checked from the binaries directory
with `sha256sum -c` and the absolute path of the inventory. A rebuild with
different compiler inputs can have different digests.

```sh
./stage "$BINARIES" "$HOME/.local/share/command-os/iris/opencl31-hsw-27-full-v3" "$PACKAGE"
(cd "$PACKAGE/graphics" && sha256sum --quiet -c installed.sums)
(cd "$PACKAGE/compute" && sha256sum --quiet -c installed.sums)
```

Select the package explicitly for a single program. To revert, launch
the program normally. Leave the runtime and device defaults intact while
running experiments.

### Use the staged builds on the Intel Mac

The test installations keep the 58-patch graphics package and the
[59-patch Rusticl experiment](RUSTICL59.sha256) separate. Set `APPLICATION`
to the absolute path of an executable. Run a compute program from a
dedicated working directory under your home directory.

```sh
iris="$HOME/.local/share/command-os/iris"
"$iris/iris67-58/graphics/iris-graphics-unified" "$APPLICATION"
"$iris/iris67-59/compute/iris-opencl31-unified" --info
"$iris/iris67-59/compute/iris-opencl31-unified" --test 64 RW
```

The third command runs the typed read-write image check. For new hardware
tests use the shared device lock, cooling service and monitor below. Avoid
running the workload alongside another job's measurements.

## Per-process tests

The C++20 launchers live next to their libraries. The graphics package
uses `lib32` and `lib64` from the GL install, puts HasVK in each as
`libcommand_hasvk27.so` and selects the local ICD and EGL JSON files. It
disables the external shader-object layer. The OpenCL package reuses the
Iris66 runtime packs, ICD loader, test executables and libc files. Replace
`typed{32,64}/libRusticlOpenCL.so.1`, update the corresponding digest in
`files.sums` and use the same HasVK files as `clbg/hasvk{32,64}.so`.
The packed runtime is verified at launch in a temporary filesystem.
`--crocus` requests the direct Crocus compute path. The default is Zink.

The launchers require the Command OS Linux user environment and its existing
runtime dependencies. They do not edit system profiles or the boot image.

* Build `profiles.cpp` for each width with C++20, Mesa headers and `-ldl`.
  Run the resulting binary through the graphics launcher with `graphics`
  and `compute` separately. It checks the device, sample masks, D32 extent,
  format support, GPL and the default RT pipeline setting.
* The [C++ probes](tests/) include the Project 4 dither workload, the linked
  pipeline test and OpenCL operations. Compile the Vulkan programs with
  `-lvulkan` and the compute programs with OpenCL 3.1 headers and `-lOpenCL`.
  Build `screen.vert` and `screen.frag` with `glslangValidator -V --target-env
  vulkan1.2` into `vert.spv` and `frag.spv` respectively. Assemble
  `kernel.spvasm` with `spirv-as --target-env opencl2.2` into `kernel.spv`.
* The [targeted case lists](tests/lists/) pin the graphics, compute and
  optional RT selections. Copy each graphics list to the corresponding
  result directory as `list.txt`. Keep the 32-bit and 64-bit logs separate.
* The C++20 `watch.cpp` is for short runs under the existing device and
  cooling locks. Run `watch --self-test` first. It takes a timeout up to
  210 seconds, the expected library path, executable and arguments. It
  requires AC power, the maximum fan setting, temperature limits, 3 GiB
  available and small logs. It collects driver mappings and i915 activity.
  Preserve the larger reserve in the separate full campaign controller.
* Compile `cases.rs` with Rust 2021 and pass directories containing
  `list.txt` and `results.qpa`. It requires exactly one complete record
  per requested ID, reports unsupported cases separately and fails on
  errors. Use `cases --compare REFERENCE CANDIDATE` to also require that
  every passing ID from a previous run is present and still passes. The
  candidate can have additional tests. `rustc --edition=2021 --test cases.rs` builds its unit tests.

See [the test record](RESULTS.md) for which checks ran on hardware.
