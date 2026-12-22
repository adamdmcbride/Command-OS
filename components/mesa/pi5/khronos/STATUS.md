# Pi 5: the other Khronos standards (lane `claude/pi5-khronos`)

Target: Raspberry Pi 5, VideoCore VII (V3D 7.1.10.2), Command OS r26, through our own drivers
(Mesa 5040b58efe + `components/mesa/pi5/next/Pi5-next.patch`, private copy on the Pi at
`~/claude-combined/prefix-next/`). Owner direction R-0667: every feature of every standard working
natively on the Pi's GPU through our drivers. A CPU-only reference backend is not an answer, only
a stepping stone that is labelled as such.

Other lanes own OpenGL 4.6 (`pi5-gl46`), Vulkan 1.4 (`pi5-vk14`), OpenGL ES 3.2 / EGL / VA-API
(`pi5-standards`), Vulkan Video (`pi5-vkvideo`) and OpenCL (`pi5-opencl`). Driver features this lane
needs go to them as requests through the coordinator (section "Requests").

Where things run: builds on the M5 guest (Debian 13 aarch64) or on the Pi itself at nice 15; GPU runs
on the Pi only, through `~/claude-khronos/env/gpu.sh` (flock `~/claude-gpu.lock`, `command-fan-max`,
no DISPLAY/WAYLAND_DISPLAY/LD_PRELOAD, private driver env from `env/drv.sh`).

## Inventory (2026-12-18, from khronos.org's own standards list)

Order = usefulness for Command (Godot RTS) and the Command OS gaming image. "Working" always means
on the V3D GPU through our drivers unless the row says otherwise.

| # | Standard | What it is | Best open-source implementation | Conformance suite | "Working on the Pi" means |
|---|---|---|---|---|---|
| 1 | SPIR-V (+ SPIR) | Shader/kernel IR | SPIRV-Tools, glslang, SPIRV-Cross, SPIRV-Headers (Khronos) | Each project's own test suites; driver side is VK-CTS/GL-CTS (other lanes) | Current tools built and their tests pass on the Pi; every SPIR-V version 1.0-1.6 the tools emit is accepted by V3DV and by GL `GL_ARB_gl_spirv`; round-trips (glslang -> spirv-opt -> SPIRV-Cross GLSL/ESSL) run on the GPU |
| 2 | Slang | Shading language (Khronos-hosted since 2024) | shader-slang/slang | `slang-test` (its own suite, has Vulkan/GL render tests) | slang compiler built; `slang-test` Vulkan and GL backends pass on V3DV/GL |
| 3 | KTX 2.0 + Data Format | GPU texture container, Basis Universal supercompression, Khronos Data Format descriptors | KTX-Software (libktx, ktx tools, dfdutils, basisu) | KTX-Software unit tests (`unittests`, `texturetests`, `transcodetests`), `vkloadtests`/`glloadtests` | All tests pass; Basis/UASTC/ETC1S transcode to the GPU's native formats (ETC2/EAC, ASTC if exposed) and upload through V3DV and GL/ES |
| 4 | glTF 2.0 + glTF PBR (all ratified KHR_ extensions) | 3D scene/asset format | Khronos glTF-Validator; native renderer: Godot (Command's engine) and/or Filament gltf_viewer; Khronos glTF-Sample-Viewer is WebGL (needs #6) | glTF-Validator on glTF-Sample-Assets; visual comparison against Khronos reference renders | Sample assets validate; every KHR_ extension's sample asset renders correctly on V3DV and GL |
| 5 | 3D Commerce | Asset guidelines + viewer realism certification | Khronos 3DC certification test models (glTF) + the renderer from #4 | 3DC viewer certification test set (rendered images compared to reference) | Our renderer passes the certification image tests on the Pi GPU |
| 6 | WebGL 1/2 | Browser GL | Chromium or Firefox (ANGLE / native GL), running on our GLES 3.2 | Khronos WebGL conformance suite (WebGL/sdk/tests) | A private browser runs the WebGL 1.0.4 and 2.0.0 conformance suites on our GLES driver headless |
| 7 | OpenXR | VR/AR runtime API | Monado (runtime, Vulkan compositor) + OpenXR-SDK loader | OpenXR-CTS (conformance_test) | Monado with a simulated device renders through V3DV headless; CTS passes |
| 8 | Vulkan SC | Safety-critical Vulkan | KhronosGroup VulkanSC-Emulation (ICD over Vulkan) + VulkanSC loader + Mock PCC | VK-GL-CTS `vulkan-sc` branch (dEQP-VKSC) | Emulation ICD on V3DV passes the Vulkan SC CTS |
| 9 | SYCL | C++ heterogeneous compute | AdaptiveCpp (OpenCL SPIR-V backend) or DPC++ (OpenCL backend) over our OpenCL | Khronos SYCL-CTS | SYCL kernels run on V3D through our OpenCL; SYCL-CTS passes |
| 10 | OpenVX (+ NN, NNEF import) | Vision/inference graph API | Khronos OpenVX-sample-impl (has OpenCL target) and AMD MIVisionX amd_openvx (OpenCL backend) | Khronos OpenVX-cts | Graphs execute on the GPU via our OpenCL; CTS vision + NN + import feature sets pass |
| 11 | NNEF | Neural network exchange format | KhronosGroup NNEF-Tools (parser, converters) | NNEF-Tools tests; models executed through #10 (OpenVX NNEF import) | NNEF models parse, convert and execute on the GPU |
| 12 | ANARI | Scene-based rendering API | ANARI-SDK + VisGL device (OpenGL 4.3 / GLES 3.2) | ANARI-SDK CTS (`cts/`) | VisGL device on our GL passes the ANARI CTS image tests |
| 13 | OpenVG 1.1 | 2D vector graphics | ShivaVG (OpenVG on OpenGL) or its forks | No public OpenVG CTS (member-only); use the implementation's tests + reference images | OpenVG renders on our GL via EGL surfaceless |
| 14 | COLLADA 1.4/1.5 | XML 3D interchange (still listed active) | OpenCOLLADA, assimp, COLLADA2GLTF | COLLADA CTS (old, Windows-only harness) | Assets load, convert to glTF and render on the GPU |
| 15 | EGL | Window-system API | Mesa (ours) | GL-CTS EGL | Owned by `pi5-standards`; not this lane |
| 16 | OpenGL SC 2.0 | Safety-critical GL ES 2.0 subset | No open implementation; a thin SC profile over our GLES | No public CTS | Record only, see "Out of reach" |
| 17 | SYCL SC | Safety-critical SYCL | No implementation exists yet | None public | Record only |
| 18 | Kamaros | Embedded camera API | Not released (1.0 planned 2026, not found ratified) | Planned | Record only; re-check |
| - | OpenCL, OpenGL, OpenGL ES, Vulkan | | | | Other lanes |
| - | Inactive: OpenKCAM, OpenKODE, OpenMAX, OpenML, OpenSL ES, OpenWF, StreamInput, WebCL | Retired by Khronos | | | Assessed, see below |

## Progress

(updated per standard; GPU results only count when run on the Pi through `gpu.sh`)

- Environment: Pi `~/claude-khronos/{env,src,build,inst,logs}`, private ICD/EGL vendor JSONs in `env/`.
  Checked on the Pi GPU (2026-12-18): V3DV `V3D 7.1.10.2`, Vulkan 1.4.370, conformanceVersion 1.4.6.2;
  GL 4.0 core and OpenGL ES 3.2 on surfaceless EGL 1.5; Mesa 27.0.0-devel git-5040b58efe.
  V3DV features that matter here: ETC2 yes, ASTC LDR yes, ASTC HDR no, BC no (BC1-3 formats are
  sampleable, BC4-7 are not), tessellation no, geometry yes, float64/int64 no. GL has `GL_ARB_gl_spirv`.
- MacBook (Command OS Intel, `command-mbp`): no compiler on the machine; everything is cross-built on the
  M5 guest with `scripts/x86_64.cmake` (Debian x86_64-linux-gnu-gcc 14) and tested with
  `scripts/ctest-lite.py` (the Mac has no ctest; it also runs gtest_discover_tests binaries whole and the KTX
  `launch.cmake` wrapper). Kits go M5 → machine with `scripts/push-kit.sh` (sha256 checked on arrival).
  Mac runs go through `scripts/mac-run.sh` (user unit, heat guard). No Mac GPU runs yet.
- Language (R-0663): every harness and integration file of this lane is C++ (`*.cpp`, g++ -std=c++20); no C.
- Downloads (R-0673): official upstream sources only; each is recorded here with URL, size, licence, checksums.

### 1. SPIR-V tools (SPIRV-Tools 9752427, SPIRV-Headers ce4f29c, glslang 3bd74a3 = 16.7.0, SPIRV-Cross 41c2648)

Projects: KhronosGroup SPIRV-Tools / SPIRV-Headers / glslang / SPIRV-Cross, built from source
(`scripts/build-spirv.sh`, gtest 1.15.2 because gtest main ICEs Debian GCC 14).

| Check | Pi (aarch64) | MacBook (x86_64) |
|---|---|---|
| SPIRV-Tools unit tests (24 gtest binaries) | 24/24 | 24/24 |
| SPIRV-Tools symbol-export checks (need the .a files) | 7/7 in the build tree (M5 guest, aarch64) | not run (static libs not shipped) |
| glslang gtests | 2250/2252; the 2 `spv.debuginfo*include` cases only fail because the kit was moved (compiled-in include path); 2252/2252 in the build tree | 2250/2252, same 2 |
| SPIRV-Cross reference tests (`test_shaders.sh`: GLSL, ESSL, MSL, HLSL, reflection, UE4 sets; 3054 shaders), with the glslang 31b9aac / SPIRV-Tools ef96ed7 / Headers 04fd3ca it pins (`scripts/build-spvc-pinned.sh`) | all pass (rc 0); also all pass in the M5 guest build tree | all pass (rc 0) |
| Driver accepts the SPIR-V (spvpipe, V3DV pipelines) | corpus being generated | - |

### 3. KTX 2.0 + Basis Universal + Data Format (KTX-Software 7078dfd, KTX-Software-CTS 1815a62)

Project: KhronosGroup KTX-Software (libktx, ktx tools, dfdutils, basisu, astc-encoder).
LFS test images (owner approval R-0667 follow-up): 110 files / 98 objects, 50.5 MB, fetched from
`https://github.com/KhronosGroup/KTX-Software.git` LFS batch API by `scripts/lfs-fetch.py`; every object checked
against its pointer's sha256 oid and size (0 bad, Pi and MacBook); the per-file list is in
`~/claude-khronos/logs/ktx-lfs.txt` on both machines.

| Check | Pi | MacBook |
|---|---|---|
| ctest (unit, texture, transcode, stream, thread tests + ktx tools CTS) | 687/687 | 687/687 (421 ctest entries + 266 gtest cases: unit 60, texture 140, stream 11, transcode 55), cross-built `scripts/build-ktx-x86.sh` |
| GPU, `ktx/ktxvk.cpp` over the KTX CTS goldens: upload with `ktxTexture_VkUploadEx`, every level/layer/face copied back byte-exact; Basis transcoded to every target and sampled on the GPU | running | not run |

### 7. OpenXR (Monado c01b327, OpenXR-SDK-Source 040046b, OpenXR-CTS 056bc21)

Projects: freedesktop Monado (runtime, `simulated` HMD driver, compositor on Vulkan), KhronosGroup
OpenXR-SDK-Source (loader, hello_xr), KhronosGroup OpenXR-CTS; built on the Pi by `scripts/build-openxr-pi.sh`
(Eigen 3.4.0 and Jinja2 3.1.6 from their upstream git). The CTS only configures with its xlib presentation
backend (its wayland/xcb backends switch the CTS off); it still runs headless against Monado.
CTS LFS assets (owner approval 2026-12-19): 55 files / 48 objects, ~36 MB (glTF test models and reference PNGs,
`brdf_lut.png`, composition images, Android icons) from `https://github.com/KhronosGroup/OpenXR-CTS.git` at
056bc21f4d9dff43cee7c21b72cf5cab71caa2aa through its LFS batch API; all sha256/size checked, 0 bad; list with
checksums in Pi `~/claude-khronos/logs/oxr-cts-lfs.txt`. Licences: repo `LICENSES/` (Apache-2.0, CC-BY-4.0,
CC0-1.0, MIT, BSD-3-Clause, BSL-1.0, Khronos free-use). MacBook copy: not yet.
- Blocker found (api_dump, `openxr/gprio.cpp`): V3DV fails `vkCreateDevice` with VK_ERROR_INITIALIZATION_FAILED for
  queue global priority LOW, HIGH and REALTIME (MEDIUM works), on both next and lane kit vk=v87. Monado asks for
  REALTIME and falls back only on VK_ERROR_NOT_PERMITTED. Native fix requested from the Vulkan lane (accept LOW,
  NOT_PERMITTED for unprivileged HIGH/REALTIME).
- Temporary integration-only scaffolding (off by default, drop once V3DV returns NOT_PERMITTED):
  `openxr/monado-no-realtime.patch`, env `KHR_MONADO_NO_REALTIME_PRIORITY=1` skips the REALTIME request.
  hello_xr with it (lane kit vk=v113): Monado now creates its device ("COMPUTE queue with
  VK_QUEUE_GLOBAL_PRIORITY_MEDIUM"), hello_xr gets the instance, system and both 896x1007 swapchains, then
  stalls before the first session state change within 25 s; rerun with 90 s and XRT_LOG=debug queued.

### 2. Slang (shader-slang/slang 7e77f5d, slang-rhi 3cee449)

MacBook, HasVK (`slang-test -api vk -skip-api-detection`, groups in `slang/mac-slang-gpu.sh`; render-test's
start-up probe wrongly reports vk "Not Supported" on HasVK, hence `-skip-api-detection`):

| Build | Passed | Failed |
|---|---|---|
| installed `mesa27-7fb148e3-native-v` (Mesa 27.0.0-devel Command HasVK, Vulkan 1.4.370) | 2721 / 2827 | 106 |

Failures, triaged with gdb one file at a time (`slang/mac-slang-crash.sh` under `scripts/mac-gpu-cool.sh`), same
on the installed kit and the Intel Vulkan lane's v25:
- A: cooperative-matrix: SIGSEGV in elk `nir_opt_copy_prop_vars` (HasVK has no cooperative matrix; should not crash).
- B: neural mma, autodiff pointer, bindless: SIGSEGV in `anv_nir_apply_pipeline_layout` (RuntimeDescriptorArray).
- C: multisample texel-pointer / texture-subscript-multisample: crash in render-test (unchecked createTexture),
  draft upstream report in `slang/upstream-drafts/` (not sent).
- D: `compute/rw-texture-simple` wrong values (3,24,45,66 expected, 6,9,12,15 got); `atomicStorageBuffer.slang.2`
  and `imageDim.slang.2` lose the device.
A, B, D sent to the coordinator for the Intel Vulkan lane with SPIR-V in Mac `~/claude-khronos/logs/slang-crash/`.
A–C are excluded from Mac runs until fixed. The Intel lane's v26x build carries fixes (clean pipeline failures for
A/B and the atomic hang, shaderStorageImageReadWithoutFormat for rw-texture-simple); `slang/mac-wait-rerun.sh`
(user unit claude-khronos-slang-v26) reruns the nine cases on it as soon as `latest` points at v26*.
B is also invalid usage by the harness: the pipeline layout lacks the set the shader declares
(`__slang_resource_heap`, set 1 binding 2); added to the unsent upstream draft. Pi Slang GPU runs: see the lane-kit u2u64 item (pending).

### 4. glTF 2.0 (Filament 3cd45c52 + glTF-Sample-Assets 6927e3f)

Project: google/filament (Apache-2.0), gltfio (all KHR material extensions, KTX2/Basis, Draco, meshopt, WebP),
built for aarch64 with the official LLVM 23.1.8 clang (`scripts/build-filament.sh`); headless renderer
`gltf/gltfrender.cpp` (C++), driver `gltf/run-gltf.sh` over every model variant (352 files).
Vulkan uses Filament's headless Linux platform; OpenGL uses `PlatformEGLHeadless` (surfaceless/device EGL).
- Pi GPU, lane kit (vk=v62 gl=kit-g48p), smoke set (DamagedHelmet, MetalRoughSpheres, Box, ClearCoatTest):
  Vulkan 4/4 render. OpenGL fixes so far: PlatformEGLHeadless (default platform needed X11); gltfio's JIT
  material provider built desktop-only shaders while EGL-on-Linux runs Filament's GLES path ("material was not
  built for mobile", then SIGSEGV) -> `gltf/filament-jit-platform.patch` (build ALL for the GL backend).
  Next GL failure: `eglChooseConfig() didn't find any matching config`, then "Failed to allocate device memory
  for BO" and SIGSEGV. `gltf/eglcfg.cpp` (Pi GPU, both kits): 70 configs, all pbuffer + OpenGL, and every
  attribute set Filament uses matches, so the driver is fine. Filament bug (not ours): PlatformEGL leaves
  EGL_SURFACE_TYPE at EGL's EGL_WINDOW_BIT default, which surfaceless (pbuffer-only) configs never match.
  Test-harness fix: second hunk of `gltf/filament-jit-platform.patch` (asks for no surface type). Rebuilt;
  guarded GL smoke run queued.
- Full set, both backends, both kits: queued after the smoke run.
- glTF-Sample-Assets: `https://github.com/KhronosGroup/glTF-Sample-Assets` depth-1 clone (models under their
  own licences listed per model, mostly CC-BY 4.0 / CC0).

### 6. WebGL 1/2 (Khronos WebGL 3944321 CTS, Firefox 162.0.1)

Firefox `--headless` never gets WebGL on Linux: its gfx probe (glxtest) only tests X11 or Wayland, so headless
mode blocks native GL ("Exhausted GL driver options"). Fix: a private headless Weston (GL renderer) per run,
`scripts/with-weston.sh`, Firefox as a Wayland window (`webgl/run-webgl.sh`).
- Weston: Pi builds upstream 14.0.2 (`scripts/build-weston.sh`, MIT); MacBook uses the official Arch package
  weston-15.0.1-3 (archive.archlinux.org, 1,524,891 bytes, sha256 92fe0bfe2cf1ae02105b0e6573f6695c6bbd4637c9a6b20299a6fea8c3d23b4d,
  signature good from Arch packager key 83BC8889351B5DEBBB68416EB8AC08600F108CDF, MIT), extracted privately.
- Pi GPU (lane kit): WebGL 1.0 and 2.0 contexts on "V3D 7.1.10.2", 33 / 23 extensions (incl. ASTC, ETC, S3TC,
  BPTC, RGTC, OVR_multiview2). MacBook (installed Intel kit): WebGL 1 and 2 on the Iris 5100.
- Firefox x86_64: `https://ftp.mozilla.org/pub/firefox/releases/162.0.1/linux-x86_64/en-US/firefox-162.0.1.tar.xz`,
  93,126,232 bytes, sha256 0bba1f8c3c0187f1a1fff7de07ff4eb25a6524eb8ed2de8d638a2eed1e310d1a, MPL-2.0.
- CTS: `webgl/parts.py` splits each version into directory parts (1.0.4: 49 parts / 1043 pages; 2.0.1: 95 parts /
  2997 pages), `webgl/run-cts.sh` runs them as GPU jobs (`webgl/mac-cts.sh` as a user unit on the MacBook);
  `webgl/summary.py` counts only the pages a part ran.
- 2.0.1 calibration part conformance/attribs (15 pages, 7600 subtests): Pi lane kit 14/15 pages, 7596/7600;
  MacBook 14/15, 7596/7600; the same 4 subtests fail on both, in gl-get-attrib-location-errors.html.
- Full 2.0.1 running on the Pi (lane kit) and the MacBook (installed kit); results per part in logs/webgl/.
- Failed-subtest messages: the harness only posts counts, so `webgl/serve.py` serves the harness page with a
  hook that posts every failing subtest (page + message) to /fail, written to `<part>.txt.fails` (CTS files on
  disk unchanged). Pi GPU runs are wrapped in `scripts/guard.sh` (V3D reset rule, below).
- Pi lane kit so far: attribs 14/15 pages, 7596/7600; buffers 332/332; canvas, context done; extensions
  21/24 pages, 5742/5761 (ext-disjoint-timer-query 1, oes-texture-float-linear 2, webgl-compressed-texture-astc
  16); glsl_bugs 51/51 pages, 676/676. Messages for the 3 failing pages: guarded rerun queued.
- MacBook so far (to textures_canvas): failing pages are mostly timeouts in compositing / preserveDrawingBuffer
  pages (canvas, context, rendering, state), video pages (video-rotation 54, texture-corner-case-videos 3),
  ASTC 16, shader-precision-format 4, shader-with-double-underscore 2, ext-disjoint-timer-query 1. Triage into
  driver vs browser/harness after a rerun with messages.

### 9. SYCL (AdaptiveCpp a6ac4b3f, SYCL-CTS bf70e65)

Project: AdaptiveCpp (BSD-2) generic SSCP compiler → SPIR-V → the OpenCL lane's rusticl kit on V3D (OpenCL 3.x,
SPIR-V 1.0–1.6 IL, coarse-grained SVM, generic address space, fp64/int64). AdaptiveCpp uses coarse-grained SVM
for USM when cl_intel_unified_shared_memory is missing, so device USM works; host/shared USM do not.
Built on the Pi (`scripts/build-acpp-pi.sh`) with the Pi's clang 21.1.8 and the official LLVM 21.1.8 release's
headers/CMake (download: `https://github.com/llvm/llvm-project/releases/download/llvmorg-21.1.8/LLVM-21.1.8-Linux-ARM64.tar.xz`,
1,873,847,788 bytes, sha256 65ce0b329514e5643407db2d02a5bd34bf33d159055dafa82825c8385bd01993, Apache-2.0 WITH
LLVM-exception); LLVM's openmp runtime 21.1.8 built from source for the host backend. acpp-info sees the OpenCL
and OpenMP backends.
- Pi GPU, plain OpenCL C vector add (`sycl/clvadd.cpp`: cl_mem, coarse SVM, SVM + global offset): kit-s18 75%
  wrong (OpenCL lane's 64-wide local index bug), kit-s26/s27/s30 0 wrong.
- Pi GPU, SYCL (`sycl/vadd.cpp`): every AdaptiveCpp kernel fails clBuildProgram with "spirv_to_nir failed"
  on kit-s18, s26, s27, s28, s30, so no kernel runs. Cause found with `sycl/spvtry.cpp` (build-only) on
  variants of the dumped module (`sycl/repro-byval/`): rusticl/vtn rejects kernel parameters decorated
  `FuncParamAttr ByVal` (Function-storage pointer to a struct, as llvm-spirv emits for by-value aggregates);
  the same module without the two ByVal decorations builds. Sent to the OpenCL lane via the coordinator, with
  a request for generic address space (AdaptiveCpp SSCP emits GenericPointer).
- `sycl/cl-env.sh` defaults to kit-s26 (sha 65fd782e), the kit the coordinator named GPU-tested.
- SYCL-CTS configured (CMake policy minimum 3.5 needed) and building on the Pi at nice 15, -j2 (first attempt
  died: a `| head` in the script SIGPIPEd ninja; fixed). Known compile failures: accessor_legacy tests
  (AdaptiveCpp does not implement every legacy accessor constructor).
- MacBook SYCL: not built. The Mac has no compilers and AdaptiveCpp needs a host x86_64 clang at compile time;
  the M5 guest is aarch64. The Mac's OpenCL (Intel GL lane kit cld8) also lacks generic address space.

### 10. OpenVX 1.3.2 (OpenVX-sample-impl b0c7c18 + its cts 4a6f667; MIVisionX b6943fa)

- Khronos sample implementation (Apache-2.0), built in the M5 guest with the feature set upstream CI builds
  (`scripts/build-openvx-pi.sh`; aarch64 fix `openvx/openvx-aarch64.patch`: no -m64). It is CPU-only, so it is
  the CTS reference, not the GPU answer. Not buildable with reasons: OpenCL interop + pipelining (the Khronos
  headers give VX_KERNEL_USE_OPENCL and VX_KERNEL_PIPEUP_OUTPUT_DEPTH the same attribute value), interop alone
  (vx_lut.c compile error), the experimental OpenCL target (32-bit only, CL include not wired for 64-bit).
- CTS slices from upstream CI (`openvx/run-cts.sh`). Sample impl, M5 guest CPU (not a GPU result): base 40/43,
  graph 233/233, objects 210/210, udo 14/14, userkernel 74/74, ix 888/888, pipeline 37/37, rest running.
- GPU: AMD MIVisionX amd_openvx (MIT), the best open-source OpenVX with an OpenCL GPU backend, BACKEND=OPENCL,
  kernels on V3D through rusticl. aarch64 port `openvx/mivisionx-aarch64.patch` (C++): its x86 SSE4.2/AVX2/FMA
  CPU paths through SIMDe (simd-everywhere 6d38a12, MIT), portable pext/pdep, no cpuid. Built with the vision CTS
  (`scripts/build-mivisionx.sh`, also ARCH=x86_64 for the MacBook), AGO_DEFAULT_TARGET=GPU.
- Pi GPU (kit-s26) first run: base 33/43, filter 175/1289; every failure was the GPU target not loading, because
  LD_LIBRARY_PATH lacked the kit's own library dir (rusticl's LLVM). Fixed in `openvx/run-cts.sh`; rerun queued.
- MacBook GPU (Iris 5100, Intel GL lane's rusticl-on-crocus kit cld8 in place, `scripts/mac-cl-env.sh`):
  MIVisionX base slice 43/43 on the GPU target (CPU target also 43/43); graph 211/211, objects 195/195,
  udo 0 (not built into MIVisionX's CTS); full vision slices running.
  Codex's ~/.local/share/command-os/iris/opencl31-hsw-* kits expose no device (rusticl there has no crocus).
- Sample impl, rest of the M5 guest CPU run: streaming 24/24, nn 1912/1986, nnef 18/92, color 244/244,
  filter 1503/1503, arith 744/744, geometry 2920/2926, features 569/569, stats 21/21, image 596/596,
  pyramid 48/48, tensorop 206/210, tensor 1201/1275, enh 44/44, enh2 114/114, bilateral 505/505,
  control 186/186; pipeline-long aborted (SIGABRT).

### KTX GPU hang report (2026-12-19)

The perf lane saw V3D "Resetting GPU for hang" 19:59–20:21, inside my KTX GPU parts 01–03 on KIT=next
(not the SPIR-V corpus, which had not started). `ktx/hang-find.sh` (each of 687 candidate files alone, with
dmesg reset counts and START/END stamps): next kit 0 hangs. Exact batch repro (`ktx/hang-batch.sh`, part 01 in one
process) and the lane-kit hang-find are queued.

## Adaptive graph capability files (R-0681/R-0683)

`caps/khronos-caps-<device>.json` (schema `command-os/khronos-caps/v1`): per standard, the implementation, status
(works / partial / blocked / not_run / out_of_scope), GPU conformance counts and `engine_gaps` (what stops the
engine using it, with the owning lane). Devices: `pi5-v3d71`, `mbp-iris5100`. Updated with every result.

## SYCL-CTS compile gaps (AdaptiveCpp a6ac4b3f, first build: 318 objects failed)

By feature (objects): kernel_bundle API (102: bundle_state, kernel_id, get_kernel_bundle, build, use_kernel_bundle,
device_image); SYCL 2020 specialization constants (48: specialization_id, kernel_handler); vec<std::byte> (32
swizzles + vector_* tests: std::byte not an allowed vec element); integer and relational builtins (20 math
objects: abs_diff, add_sat, sub_sat, hadd, rhadd, mul_hi, mad_hi, mad_sat, rotate, upsample, mad24 are TODO;
bitselect, select, any, all, nan missing); multi_ptr legacy interface (17); handler (14, incl. host_task);
sycl::opencl::cl_* aliases (accessor_legacy 4); stream::size, event::get_backend, image accessors, smaller items.
Harness patch (off unless ACPP_CTS_PATCH=1 in `scripts/build-acpp-pi.sh`): `sycl/acpp-cts.patch` (std::byte in
vec) and `sycl/acpp-cts/cts_extra_builtins.hpp` (all the builtins above, portable C++, no i128; the cl_* aliases).
Checked by `sycl/acpp-cts/builtins_check.cpp` on the Pi host: 0 fails; one byte swizzle object compiles. Rebuild of
the failed objects with it running. kernel_bundle and spec constants are not small patches (AdaptiveCpp's JIT
design has no device images); recorded as upstream gaps.

## V3D reset rule (2026-12-19)

KDE's compositor aborts on any foreign GPU reset. Every Pi GPU job of this lane that could hang runs under
`scripts/guard.sh <name> <cmd>`: it refuses to start if `queue/STOP` exists or plasmashell is not running,
counts "Resetting GPU for hang" in the kernel log before and after, and on a new reset writes
`logs/SUSPECT-<name>`, creates `queue/STOP` and exits 98; runners skip SUSPECT parts. At most 2 jobs of this
lane wait on the lock (`scripts/feed.sh` runs a list one job at a time). No reset has landed in a guarded run.

## Requests to other lanes

- Intel Vulkan lane (via coordinator, 2026-12-19): HasVK SIGSEGVs A and B and wrong output / device loss D above.
- Vulkan lane (via coordinator, sent 2026-12-19): V3DV global priority LOW/HIGH/REALTIME -> INITIALIZATION_FAILED;
  wanted LOW accepted and NOT_PERMITTED for unprivileged HIGH/REALTIME (test `openxr/gprio.cpp`). Blocks Monado.

## Out of reach (with reasons)

(filled as standards are assessed)

## 2026-12-19: conformance hold (R-0642), live screens (R-0684/R-0685), SYCL spec constants + kernel_bundle

- **R-0642 hold:** the full conformance run waits until everything is done. Stopped: the Pi feed-2 chain (WebGL
  2.0.1 parts, OpenVX MIVisionX sweep, glTF 352 smoke) and the MacBook webgl-201 chain. The part already running
  on the MacBook (deqp_functional_gles3-01) was allowed to finish. Queued jobs are in Pi
  `~/claude-khronos/queue/held/`. Only targeted checks of a specific fix run now.
- **Screens:** `scripts/with-screen.sh` takes WAYLAND_DISPLAY/XDG_RUNTIME_DIR/DBUS from plasmashell (Pi: kde02,
  /run/command-kde) or Hyprland (MacBook: wayland-1 in /run/user/1000); `--term` shows text output in a konsole.
  WebGL, OpenVX, glTF and OpenXR runners use it; headless weston is no longer used for new runs.
- **SYCL 2020 specialization constants** (AdaptiveCpp harness patch, `sycl/acpp-cts.patch`): values reach the
  SSCP JIT as an annotated kernel parameter, hashed into the kernel cache id, folded by an LLVMToBackend
  applicator. spec_check: fails=0 (Pi, OpenMP host JIT, CPU, not GPU).
- **SYCL 2020 kernel_bundle** (`sycl/acpp-cts/new/kernel_bundle.hpp`): host facade, kernel ids registered per
  submit site, every state, build/compile/link/join, bundle spec constants, use_kernel_bundle. kb_check: fails=0
  (same CPU host). Not yet: device_image spec-constant queries per image, attribute-based is_compatible
  (device_has / reqd_work_group_size), the SYCL-CTS parts (held by R-0642), GPU runs (wait for OpenCL b26/s35).
- The host JIT's ld.lld (LLVM 21.1.8 release) needs libxml2.so.2: private copy in `inst/compat`.

### OpenVX HalfScaleGaussian on the GPU (2026-12-19, open)
- Failing on the MacBook (MIVisionX on rusticl crocus, cld8): all 16 k=3/k=5 BORDER_UNDEFINED HalfScaleGaussian
  cases and the 8 GaussianPyramid HALF cases built on them. The first interior output pixel (1,1) is 0, so the
  GPU kernel probably writes nothing. k=1 and the CPU target pass.
- `openvx/mivisionx-hsg-portable.patch` (opt-in, MIVX_HSG=1): replaces the generated misaligned global
  `(__global uint/uint2 *)` loads (gbuf starts one byte before the row; undefined behaviour in OpenCL C) with uchar
  vloadn, and moves the 5x5 local write-backs after a barrier (neighbours' 16-byte reads overlap them). Targeted
  check on crocus (HalfScaleGaussian.* + GaussianPyramid.*, 50 cases): 26/50 before and after, the same 24 fail.
  So the zero output has another cause. Next to check: CL_KERNEL_WORK_GROUP_SIZE vs reqd_work_group_size(16,16)
  and the unchecked enqueue status in MIVisionX. The installed libraries were put back to the tested build for
  the R-0687 run.
- A CPU repro through rusticl llvmpipe is not possible: the OpenCL lane's kit ships no llvmpipe.
- The Pi check was withdrawn before it ran (R-0687 full run).
