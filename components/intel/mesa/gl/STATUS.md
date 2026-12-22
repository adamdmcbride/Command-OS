# Intel GL / ES / EGL / OpenCL / video lane (MacBookPro11,1, Iris 5100): status

Branch `claude/intel-gl` (Command-OS worktree `intel-gl`, from `claude/intel-port`).
Target: Command OS MacBook, i5-4258U, Intel Iris 5100 (Haswell GT3, Gen7.5, 8086:0a2e rev 9),
Linux 7.4.0-rc7-command-hsw13, i915.
Owner requests: R-0667 (every standard and feature natively), R-0668 (hardware first),
R-0669 (the same on the Intel MacBook Linux).

## Where things are

| What | Where |
|---|---|
| Mesa source | M5 guest `/mnt/command-os/work/claude-intel-gl/mesa`: a `cp -a` of `claude-elk/mesa` (upstream 7fb148e3 + Codex core27 + On-N = the stack the Mac runs), with the elk lane's experimental `claude-hsw-l3-dc.patch` **reversed** so the base equals the Mac stack. A local git (`3ec3217` = base) tracks this lane's patches; exported patches go to `patches/`. |
| GL build | `scripts/build-gl.sh` (guest), run through `scripts/run-m5.sh` (build slot `gl27-claude-intel-gl`, waits for 5 GB free guest memory). Same options as Codex's mesa27 gl64 recipe plus `-Dtools=intel`, `-march=haswell`. |
| VA build | `scripts/fetch-va-src.sh`, `scripts/build-va.sh` (guest). Sources in `work/claude-intel-gl/src`. |
| OpenCL deps | Codex's verified capsule `work/intel74-mbp/hardware/iris16/iris66/rebuild-typed.tar.zst` (sha256 bf923f19…, checked with its `capsule-typed.sha256`), extracted read-only-copy to `work/claude-intel-gl/capsule`: Debian trixie amd64 LLVM/Clang 19.1.7, libclc 19, LLVMSPIRVLib 19.1.6, libstd-rust-dev 1.85.1 amd64, spirv-tools/headers (48 packages, `build-record/packages.sha256`), native rustc 1.85.1/bindgen, OpenCL-CTS source and builds. Nothing downloaded from the internet so far (owner allowed it for missing pieces). |
| Probes | `probes/` (cross-built by `scripts/build-probes.sh` into `work/claude-intel-gl/probes-bin`). |
| Mac | `~/claude-intel-gl/` on command-mbp: `kit-*` private kits, `scripts/` (`mac-gpu.sh`, `kit-env.sh`, run scripts), `logs/`. Nothing in /opt or the system. |
| GPU runs | Every run goes through `scripts/mac-gpu.sh LIMIT LOG cmd…`: takes `~/command-hardware-test/iris16/run.lock`, shares `/run/command-cooling.request`, runs the command in its own process group with a hard limit (≤ 1200 s), and guards x86_pkg_temp (pause at 95 °C, resume < 90 °C, kill at 98 °C, refuse to start ≥ 92 °C). |

## Learned from

- crocus/ELK (this Mesa), iris and rusticl-on-iris (`iris_set_global_binding`, `load_kernel_input`
  handling in `iris_program.c`), the Pi lanes (`pi5-gl46` extension-gap method, `pi5-standards`
  rusticl enablement and dependency sysroot), Codex's mesa27 recipe and its rusticl-on-Zink-on-HasVK
  OpenCL 3.1 trial (`iris16/iris66`), intel-vaapi-driver (irql-notlessorequal fork 2.4.6, the one
  Arch ships), intel-hybrid-driver + cmrt (Haswell hybrid VP8 encode / VP9 decode), Mesa genxml
  `gen75.xml`, ISL format tables. Beignet (Haswell OpenCL; source cloned from
  gitlab.freedesktop.org/beignet/beignet, fc5f430c, LGPL-2.1, read only): on pre-BDW it binds one
  surface per buffer argument ("legacyMode ... do not support stateless memory access") and
  rebases pointers to their argument; I kept Mesa's BTI 255 A32 stateless path instead, because it
  measures correct on the Iris (below) and needs no per-pointer provenance. Markstein's
  correction steps (as in IA-64 / GPU fp64 libraries) for correctly rounded fp64 div/sqrt.

## Baseline (2026-12-18, on the real Iris)

Runs: `results/baseline-mesa27.txt` (Codex's mesa27 launcher = current Mac stack) and
`results/egl-kit-gl1.txt` (this lane's own build `git-3ec3217895`, kit `kit-gl1`). Both identical
in GL/ES/EGL versions and extension lists.

| API | Reported now |
|---|---|
| OpenGL core | **4.6 Core**, GLSL 4.60, 217 extensions |
| OpenGL compat | **4.6 Compatibility**, 298 extensions |
| OpenGL ES | **3.2**, GLSL ES 3.20, 161 extensions |
| EGL | **1.5**, driver crocus; surfaceless 32 display extensions, GBM adds EGL_EXT_buffer_age, EGL_KHR_image, EGL_KHR_image_pixmap; client: device enumeration/query, platform gbm/surfaceless/wayland/x11 |
| OpenCL | **none**: system ocl-icd 2.3.4 has 0 platforms. (Codex's separate rusticl-over-Zink-over-HasVK profile exists in `~/.local/share/command-os/iris/opencl31-*`; layered on Vulkan, not native.) |
| VA-API (system libva 2.24 + i965 2.4.5; and own build libva 2.25 + i965 2.4.6 `kit-va1`) | decode: MPEG-2 Simple/Main, H.264 CB/Main/High/MultiviewHigh/StereoHigh, VC-1 Simple/Main/Advanced, JPEG Baseline; encode: MPEG-2 Simple/Main, H.264 CB/Main/High/MVC/Stereo; VideoProc (VEBOX denoise, deinterlace, colour balance, skin tone; shader sharpening/scaling/CSC) |

Kernel (`probes/i915caps.c`, read-only GETPARAMs): PPGTT **aliasing** (type 1), context GTT
2^31 bytes, softpin/no-reloc/handle-LUT/fence-array/timeline-fences reported, BSD (MFX) and VEBOX
rings present, LLC, cmd parser v10, CS timestamp 12.5 MHz, 40 EUs, 4 subslices.

## Hardware audit (Gen7.5) — what the hardware does, and what that means

Sources: genxml `gen75.xml`, ISL `isl_format.c` gen columns, ELK compiler, crocus/iris caps.

| Feature | Gen7.5 hardware | Status / plan |
|---|---|---|
| Tessellation (HS/TE/DS), GS (vec4, 4 streams, 32 invocations) | yes | exposed (GL 4.6, ES 3.2) |
| fp64 | yes (DF ALU, vec4/SIMD8) | exposed; Codex has a rounding fix candidate (iris60) |
| int64 | no 64-bit integer ALU (Gen8+) | ARB/AMD_gpu_shader_int64, ARB_shader_ballot, CL int64 need NIR int64 lowering to 32-bit pairs (MUL/MACH for 32×32→64). Plan: enable. |
| fp16 arithmetic | no (HF ALU is Gen8+); F32TO16/F16TO32 conversions yes | cl_khr_fp16 / AMD_gpu_shader_half_float: compute in fp32 and round (exact for + − × ÷ √) |
| Subgroups (vote, ballot, shuffle, arithmetic, clustered, quad) | yes (SIMD8/16; HasVK exposes them on HSW) | KHR_shader_subgroup missing in crocus: plan to enable |
| Programmable sample positions | yes: 3DSTATE_MULTISAMPLE carries per-sample X/Y offsets (u0.4) | ARB_sample_locations / NV_sample_locations missing: plan |
| Pixel-ordered UAV (PixelSync) | 3DPRIMITIVE "UAV Coherency Required" + `sendc`; ELK already has the interlock fence path | ARB/NV_fragment_shader_interlock, INTEL_fragment_shader_ordering: plan, verify on Iris |
| YCbCr 4:2:2 sampling | YCRCB_NORMAL / YCRCB_SWAPY sampler formats | MESA_ycbcr_texture missing: plan |
| LATC | BC4/BC5 + HSW shader channel select | EXT_texture_compression_latc (compat) missing: plan |
| Stencil export from PS, post-depth coverage, conservative raster, sampler min/max reduction, float atomics, int64 atomics, depth bounds, mesh shaders, sparse (needs full PPGTT; this kernel gives aliasing), render-target read | Gen9+ / Gen12 only | not hardware; record, no emulation unless asked |
| R8/R8G8 sRGB textures | not in HSW format table | EXT_texture_sRGB_RG8 not hardware |
| ASTC (LDR/HDR), ETC2/EAC | ETC2/EAC: Gen8+; ASTC LDR Gen9+; HDR Gen9.5+ | ES 3.2 needs ETC2/ASTC LDR: currently handled by Mesa's transcode; HDR and astc_decode_mode not exposed |
| Global memory for OpenCL | no A64 (stateless 64-bit) messages; data-port stateless BTI 255 with 32-bit offsets from General State Base, and RAW buffer surfaces up to 2^31 | crocus `address_bits` = 32 already. Plan: 32-bit global pointers = GTT addresses (2^31 context GTT), lowered to BTI 255 stateless or a whole-GTT RAW surface; kernel-argument addresses patched by execbuf relocations (aliasing PPGTT makes softpin unsafe) |
| Atomics for CL | 32-bit untyped/typed atomics (add, sub, min/max, and/or/xor, xchg, cmpxchg, inc/dec); no float atomics | cl_khr_*_int32_*_atomics native; float/64-bit atomics optional, CAS-loop only |
| Images for CL | typed surface read/write for R32 formats; others via ELK's untyped lowering | image support plan with rusticl |
| MFX video (BSD ring) | decode MPEG-2, H.264 (incl. MVC), VC-1, JPEG; encode H.264 (incl. MVC), MPEG-2. VP8/VP9 only as EU "hybrid" (intel-hybrid-driver + cmrt). No HEVC, no VC-1/JPEG encode. VEBOX: DN/DI/ACE/STE/colour | all MFX paths already exposed by i965; hybrid VP8 enc / VP9 dec: plan (needs meson port of cmrt + hybrid, no autotools in the guest) |
| Zero-copy | i965 exports DRM PRIME 2 surfaces; crocus EGL has EXT_image_dma_buf_import(_modifiers) | plan: verify NV12 VA surface → EGLImage → GL sample on the Iris |

## Gaps (from `results/`; extension-gap vs Mesa's extension table)

- GL core 62 / compat 60 / ES 37 extensions in Mesa's table not exposed. Hardware-backed ones to
  add: KHR_shader_subgroup, ARB_gpu_shader_int64 + AMD_gpu_shader_int64 + ARB_shader_ballot
  (int64 lowering), ARB/NV_sample_locations, ARB/NV_fragment_shader_interlock, MESA_ycbcr_texture,
  EXT_texture_compression_latc, INTEL_shader_integer_functions2, EXT_shader_image_load_store /
  load_formatted (check), NV_timeline_semaphore (i915 timeline fences present), EXT_YUV_target.
  Not hardware (Gen9+): the rest of the list above; Windows-only (win32 memory/semaphores);
  tiler-only (pixel local storage, tile raster order).
- OpenCL: no device. rusticl has no crocus enable option; crocus lacks `set_global_binding`,
  kernel-input handling, and ELK asserts ver ≥ 8 for global loads/stores.
- Video: hybrid VP8 encode / VP9 decode not built; zero-copy and real decode/encode not yet run.

## Owner rules applied
- R-0663 (C++ and Rust only for new driver code): no new C files. The ELK pass is
  `elk_nir_lower_global_stateless.cpp`; crocus OpenCL logic is `crocus_cl.cpp` (+ C-callable
  `crocus_cl.h`), and `crocus_state.c` keeps only the per-generation genxml glue that calls it.
  Edits to existing C files are small call sites/caps only.
- R-0673 (downloads allowed from official upstream/distribution sources): each download is
  recorded below with URL, size, licence and sha256. None yet; everything so far came from local
  verified copies (see the OpenCL entry).

## Progress log

### 2026-12-18
- Copied and snapshotted the Mesa tree; built GL (crocus, EGL, GBM, GLX/glvnd, GLES2, Intel tools)
  on the M5 (`ninja rc=0`); shipped `kit-gl1`; eglinfo on the Iris: GL 4.6 core + compat, ES 3.2,
  EGL 1.5 (`results/egl-kit-gl1.txt`).
- Built libva 20c92c8a, intel-vaapi-driver bf0fd25f (2.4.6, gen6/7/75, hybrid hook on),
  libva-utils 6a47d74; `vainfo` on the Iris (`results/vainfo-va1.txt`).
- Baseline + audit written (this file).
- OpenCL on crocus (rusticl), first slice, patches in `patches/series`:
  - `../shared/elk-ver7-global.patch`: ELK lowers NIR global load/store/atomic (incl. cmpxchg, all
    bit sizes/widths) to A32 stateless SSBO messages for Gfx7.5 (BTI 255 + zero header, see 2026-12-19); 64-bit NIR addresses are
    truncated to the low 32 bits. Address space note in its header: aliasing PPGTT = one GTT shared
    by every context, so addresses come from presumed offsets + relocations, never self-chosen.
  - `0002-crocus-opencl.patch`: `set_global_binding` (presumed `gtt_offset` + offset written into
    the frontend's handle), kernel input (compute cbuf0) copied into the batch state buffer with one
    `RELOC_32BIT|RELOC_WRITE` per address slot, global BOs in the validation list, CL `__local`
    (static + variable) in the IDD SLM size, compute caps, rusticl `crocus` enable + linked target.
    Learned from: iris `iris_set_global_binding`/`iris_use_global_bindings`, rusticl
    `rusticl_lower_inputs` (all CL sysvals arrive as kernel inputs in cbuf0), crocus `emit_grid`.
  - `0003-crocus-hsw-caps.patch`: `int64` cap on Gfx7.5 (ELK lowers int64 everywhere);
    KHR_shader_subgroup caps for FS+CS only (the vec4 stages are SIMD4x2 in hardware), same op set
    as HasVK on HSW. ARB_shader_ballot stays off (all-stage extension; vec4 has no subgroup ops).
  - Toolchain: Codex capsule (LLVM/Clang 19.1.7 amd64, rustc 1.85.1, bindgen 0.71.1); bindgen uses
    arm64 libclang 19 from `hasvk/clchost` with `--target=x86_64-linux-gnu --sysroot=capsule/sys64`.
    Runtime deps not in the capsule (libedit2, libz3-4, libxml2 from Debian trixie amd64) are copied
    from Codex's verified Mac kit pack (`scripts/ship-cl-extras.sh`; sha256 prefixes edit 4cde661d,
    xml2 8f2643af, z3 7accc397). Link stub for probes: the Mac's own ocl-icd 2.3.4 (0951f854).
  - Iris run 1 (`clprobe vadd`): platform found, 0 devices ("crocus: driver missing") — crocus was
    not linked into the rusticl target. Fixed in 0002; rebuilding.

### 2026-12-19
- Crocus OpenCL fixes found on the Iris, one run each (debug build `cl64d`, asserts + NIR validation):
  - rusticl panic: missing `get_compute_state_info` / subgroup size hooks -> `crocus_cl.cpp`.
  - SIGSEGV in `fs_nir_emit_cf_list`, then `elk_prog_data_size` assert: kernels arrive as
    `MESA_SHADER_KERNEL`; crocus now turns them into COMPUTE at CSO creation.
  - kernel input relocations need the input as user memory (rusticl stream-uploads cbuf0 when
    `prefer_real_buffer_in_constbuf0`): rusticl now keeps user memory for 32-bit-address devices.
  - `query_memory_info` was an empty stub (global mem showed 0 MiB): now the GTT aperture
    (`I915_GEM_GET_APERTURE`, 2048 MiB).
  - NULL sampler deref when an image is read without a sampler (`crocus_fill_clamp_mask`).
  - General State Access Upper Bound programmed (0xfffff000) on Gfx6-7, like HasVK.
  - **Stateless BTI (measured):** A32 stateless untyped read/write and byte-scattered through
    BTI 252 or 253 read 0 and drop writes on the Iris; BTI 255 with a message header works. ELK
    sends no header for those BTIs and gave global byte-scattered the scratch header (adds the
    thread's scratch offset). `elk-ver7-global.patch` now keeps 252 only as a NIR marker and
    `elk_lower_logical_sends` sends BTI 255 with a zero header (scratch keeps its own header).
  - **fp64:** add/mul/fma exact, but div 1143/4096 and sqrt 1047/4096 wrong (ELK fp64 lowering is
    `a * rcp(b)` with Newton steps, 1 ulp off; sqrt of negatives gave +inf). OpenCL needs them
    correctly rounded. `crocus_cl_lower_ddiv` (CL kernels only) adds Markstein corrections on the
    hardware's fused DF MAD (`fp64fma` probe: fused for every sign order), guarded on exponent bits
    (float compares against 2^-1021 were later evaluated in single precision and always failed),
    and returns nan for sqrt of negatives. Cost: div +3 DF fma +1 mul, rcp +2 fma, sqrt +2 fma
    +1 rsq, plus integer guards.
  - Result, Iris 5100, kit `kit-cld` (debug build of the series below), `RUSTICL_FEATURES=fp64`,
    shader cache off: `clprobe` **12/12 pass** (vadd 4M, bytes 8/16-bit, vload3, atomics incl.
    cmpxchg and min/max, local memory, two_buffers, subbuffer, int64, fp64 with random exponents
    ±300, fp64fma, 256 MiB buffer, image), max 77 C. Final full run on the last build: `results/clprobe-kit-cld-2026-12-19.txt` (12/12, max 69 C).
  - Device still reports **OpenCL 1.2 EMBEDDED_PROFILE**: FULL needs 128 read / 64 write images
    (crocus gives 32/32), so rusticl drops to embedded and then to 1.2 (no 2D-array image
    writes). Next: raise compute-stage sampler-view/image limits within the 240-entry binding
    table, then CL 3.0 FULL.
  - fp64 is still opt-in (`RUSTICL_FEATURES=fp64`, rusticl's global default); to be made default
    for crocus after the CTS math tests.
- Shared ELK patches from the Vulkan lane stacked in `patches/series` (all apply cleanly on mine):
  `elk-gfx7-hf-fallback`, `elk-hsw-vec4-bindless-sampler`, `elk-gfx7-vec4-16bit-and-waterfall`.
  The crocus GL with/without comparison (assembly + Iris probes) is not run yet.

- **GL with/without the Vulkan lane's shared ELK patches** (Iris 5100, `scripts/gl-ab.sh` +
  `scripts/gl-ab-mac.sh`: kit A = `patches/series-novk`, kit B = `patches/series`; INTEL_DEBUG
  assembly of every glprobe shader, then a diff). All four Vulkan-lane patches plus
  `hsw-exact-jumps` apply cleanly on `elk-ver7-global`. Assembly differs in exactly one shader:
  the vertex-stage 1D-array image shader, where B also copies the layer into .z (the
  vec4-1d-array fix). Probe results: `image1darray_vs` **fails on A** (512/512 texels, every
  layer's atomics land in layer 0) and passes on B; `image1darray_cs`, `int64_cs`, `int64_vs` pass
  on both. Nothing got worse. (The earlier int64_vs zeros were a probe bug: a surfaceless context
  has no framebuffer, so draws were dropped; glprobe now binds a 1x1 FBO.)
- **GL bug fixed (crocus): KHR_shader_subgroup compute width.** The GLSL linker fixes
  `gl_SubgroupSize` to the screen value (32), but crocus let ELK pick SIMD16, so a SIMD16 thread
  reported 32 and half of gl_SubgroupInvocationID / gl_SubgroupID / every reduction and ballot were
  wrong (measured: add 2048/2048 wrong). `crocus_compile_cs` now requires the API size
  (min = max = api_subgroup_size). glprobe on the Iris after the fix: **5/5** (int64_cs, int64_vs,
  subgroup_cs, image1darray_vs, image1darray_cs), max 61 C.
- `hsw-exact-jumps.patch` (path-tracing session, reviewed by the Vulkan lane) taken into
  `shared/` with one change: its >8192-instruction `mesa_logi` line now prints only with
  `INTEL_DEBUG=perf`. None of the 12 clprobe kernels hit the jump limit before it.
- **OpenCL FULL profile / 3.x** (`0004-crocus-cl-full-profile.patch`): compute on Haswell gets
  128 sampler views and 64 images; binding-table group masks became 128-bit bitsets (were
  uint64, groups capped at 64), `bound_sampler_views` a 128-bit bitset, `bound_image_views`
  64-bit, `textures[]` sized PIPE_MAX_SHADER_SAMPLER_VIEWS, `surf_offset[]` = 240 (Gfx7 BTIs
  240-255 are reserved). Sampler *states* stay 32: the SAMPLER_STATE table is clamped to 32 (or
  the highest OpenCL sampler used), and an OpenCL sampler bound without a view at the same index
  is still uploaded. First Iris run: rusticl now reports **OpenCL 3.1 FULL_PROFILE** (read 128,
  write 64, samplers 32, 2D 16384, 3D 2048, arrays 2048, printf 1 MiB), OpenCL C features fp64,
  int64, images, subgroups, kernel clock, int dot product; extensions include cl_khr_fp64,
  subgroup ballot/shuffle/rotate/arithmetic/vote, depth images, device UUID, kernel clock.
  clprobe 12/12 still pass; the new `manyimages` probe (128 read + 64 write 1D images in one
  kernel) hit an assert in SAMPLER_STATE packing (the table read past the 32-entry sampler array):
  fixed as above, rebuild running.
- GL hardware features being added (built, not yet run on the Iris):
  - `0005-crocus-sample-locations.patch`: ARB_sample_locations on Gfx7 — 3DSTATE_MULTISAMPLE
    holds per-sample u0.4 offsets, so programmed locations go straight into it (1x1 pixel grid).
    Probe `sample_locations`: gl_SamplePosition per sample and coverage of a half-pixel triangle.
  - `0006-crocus-fs-interlock.patch`: ARB_fragment_shader_interlock on Haswell (PixelSync): ELK
    already emits beginInvocationInterlock as a SENDC fence on the pixel scoreboard. iris only
    enables it on Gfx9+, so this needs proof on the Iris: probe `interlock` does an
    order-dependent read-modify-write from 64 overlapping layers and runs a no-interlock control
    that must show races.
- OpenCL-CTS: sources fetched (KhronosGroup OpenCL-CTS c93fafa7, OpenCL-Headers 7bb4d0f4,
  OpenCL-ICD-Loader 0681b9e7, SPIRV-Headers ce4f29cd; Apache-2.0 / MIT-style Khronos), cross
  build script `scripts/build-cts.sh`.

- Iris results for this batch (kit-glB3 = 13-patch GL build git-42bbb250; cld3/cld4 = CL debug
  builds cl64d): glprobe 7/8 — interlock PASS (0 wrong texels interlocked vs 3920 in the
  no-interlock control: Haswell PixelSync works), float_atomics PASS (sums 512/768/1024/1280,
  min -2048, max 2047, CAS 4096, r32f image add 1024/1024), int64/subgroup/1D-array PASS;
  sample_locations FAILED on a probe bug (gl_SamplePosition matched the programmed positions
  exactly; the coverage triangle was too thin), probe fixed, re-run pending. clprobe 14/14 (adds
  `manyimages` 128+64 images and `fatomics` cl_ext_float_atomics global+local), max 74 C.
- `0007-crocus-meminfo.patch` (ATI_meminfo, NVX_gpu_memory_info), `0008-crocus-float-atomics.patch`
  (NV_shader_atomic_float, INTEL_shader_atomic_float_minmax, cl_ext_float_atomics fp32 add/min/max:
  new C++ NIR pass `crocus_nir_atomics.cpp` turns float atomics into cmpxchg loops; cost: one
  atomic read + one cmpxchg per thread without contention, +1 cmpxchg per lost race),
  `0009-crocus-cl-gl-sharing.patch` (cl_khr_gl_sharing through rusticl's dma-buf path).
- OpenCL-CTS (cross-built, all tests but test_compiler which needs spirv-as). Group 1 (cld3):
  computeinfo 5/5, events 30/30, profiling 33/33, atomics 13/13, c11_atomics 33/33,
  buffers 100/101 (image_migrate: RGBA32F image refused), api aborted (crocus asserted on an
  image from user memory). Group 2 (cld3): vectors 9/9, non_uniform_work_group 12/12,
  device_timer 2/2; workgroups and generic_address_space skip (CL 3.0 optional features not
  exposed: work-group collectives, generic address space); basic aborted (same user-memory
  assert, after 6 image tests refused RGBA32F); mem_host_flags aborted (same assert); printf
  segfault on `printf("")`; subgroups: core passes, extended_types asserts in ELK
  (`elk_vecn_reg: Invalid register width`).
  Fixes: `0010-cl-cts-api-fixes.patch` (crocus returns NULL for non-buffer user memory so rusticl
  copies; rusticl rejects CL_MEM_KERNEL_READ_AND_WRITE at creation, spec v3.1.2 #1605),
  `0011-crocus-raw-storage-images.patch` (128-bpp formats such as RGBA32F as storage images:
  bound RAW, loaded with untyped messages; this is i965's and ELK's existing path, crocus just
  refused the formats). Re-runs pending; printf and extended_types being debugged.
- OpenCL version claim (to be precise): "OpenCL 3.1" is what rusticl reports when the device has
  subgroup shuffle/relative/rotate, int dot product, extended bit ops and a UUID. OpenCL 3.1 is a
  published Khronos spec: OpenCL-Docs tag v3.1.3 (commit 588c588c, 2026-12-17;
  https://github.com/KhronosGroup/OpenCL-Docs/releases/tag/v3.1.3) is the revision claimed against. Not conformant until OpenCL-CTS passes: 3.1 makes subgroups and
  cl_khr_subgroup_extended_types core, and extended_types still asserts, so today the honest
  status is "reports 3.1, CTS failures open". If they can't be fixed the device must report 3.0.
  FULL_PROFILE minimums checked against the device (computeinfo on the Iris): read images 128
  (>=128), write images 64 (>=64), read-write images 0 (optional in 3.x), samplers 32 (>=16),
  2D 16384 (>=16384), 3D 2048 (>=2048), array 2048 (>=2048), image buffer 33554432 (>=65536),
  parameter size 4096 (>=1024), constant buffer 64 MiB (>=64 KiB), constant args 16 (>=8),
  local memory 64 KiB (>=32 KiB), max alloc 512 MiB (>= max(1/4 of 2 GiB, 128 MiB) = 512 MiB),
  single FP config INF_NAN|ROUND_TO_NEAREST|FMA (minimum INF_NAN|ROUND_TO_NEAREST),
  atomic memory/fence capabilities relaxed+acq_rel+work_group (3.0 minimum), SPIR-V 1.0-1.6
  (3.1 needs 1.0-1.4), printf 1 MiB (>=1 MiB). Not claimed: CL_FP_CORRECTLY_ROUNDED_DIVIDE_SQRT
  (optional; then divide must be <=2.5 ulp and sqrt <=3 ulp, to be checked by
  test_bruteforce), single denormals (optional, reported NO). The math accuracy is not checked
  until test_bruteforce runs.

- Batch 2026-12-19 (b), all on the Iris unless noted.
  - Shared ELK `elk-fs-scratch-write-simd32.patch` (committed af1edb3): a SIMD32 NoMask spill built
    a 32-wide MRF region (gdb backtrace on the Iris: generate_scratch_write, dispatch 32), now two
    16-wide halves. OpenCL-CTS subgroups 11/11 (was an abort); glprobe 10/10 and every glprobe
    shader's assembly identical with and without it.
  - `0013` also reads printf %s offsets at pointer size (4 bytes on this 32-bit device): CTS
    printf 20/20 (was a segfault). `0014` mix()/fp64 denormals: commonfns 19/19, geometrics 8/8
    (double variants), contractions 16/16. `0015` crocus imports buffers from handles:
    GL<->CL interop 2/2 (gl_buffer, gl_texture). test_compiler include tests 2/2 (the CTS include
    directories are now shipped next to the binaries).
  - Generic NIR, shared with the Pi lanes (`components/mesa/shared-nir/`, learned from the Pi 5
    Vulkan lane's v3dv patch 0047): `nir-fp16-split-fp64-round-to-odd.patch` narrows f64 to an
    integer round-to-odd float before f32->f16 (correct for rte/rtz/rtp/rtn; host check 80M
    doubles x 4 modes, 0 wrong; f32->f16 untouched); `nir-round-float-rtz-sign.patch` fixes
    nir_round_float_to_float(rtz), which rounded every positive value below 1 up (`src < 1`
    instead of `src < 0`). CTS half 3/13 -> 11/13 with the first; rtz cases passing with the second
    (run cut short by the 98 C heat abort; re-run queued). New clprobe test `f64conv`.
  - Video: hybrid VP9 profile 0 decode through intel-hybrid-driver on the EUs, bit-exact vs
    libvpx. VA->EGL zero copy 3/3 (NV12 planes R8+GR88 exact, NV12 on samplerExternalOES BT.601
    max 1/255, VPP output). VC-1 7/8 bit-exact; SMM0005 (WMV3 main, Rangered=0): only 7 B-frames
    differ (2-23 % of pixels, no drift into I/P frames) - open. JPEG 4:2:2 76.9 dB vs software
    (new i965 planar VAImage patch `patches/va/0001`, C++); JPEG 4:4:4 decodes but reads back
    wrong (ffmpeg maps the 444P surface via vaDeriveImage) - open.
  - Hybrid VP8 encode: i965 had entry points (irql fork, I965_VP8_ENCODE=1) but never wrapped
    the config, so it asserted in gen75_vme. intel-hybrid-driver has the Gen7/7.5 VP8 encode
    kernels (media_drv_encoder_vp8_g7/g75), so `patches/va/0002` (C++) forwards VP8 encode
    contexts to it with surface/coded-buffer ID translation; also compiles i965's C++ with the
    C flags (without -DPTHREADS the C++ side saw a different object_heap layout; the other C++
    files of this lane are in Mesa, whose meson passes the same project arguments to C and C++).
    Status on the Iris: config, context, wrapped surfaces and every parameter buffer reach the
    hybrid driver; it then asserts because it takes `coded_buf` as a surface. Reason it is not a
    finished encoder: the Gen7.5 kernels (ME, mode decision, transform/quant: "MbCode", per MB
    204 dwords = 16 bytes of mode data + 25 blocks x 16 int16 coefficients, plus 16 MVs) do not
    write a VP8 bitstream; the bool coder (frame header, modes/MVs, coefficient tokens,
    probabilities) was done by the client (Chrome's old hybrid path, private
    `VAEncMiscParameterVP8HybridFrameUpdate`); no public client exists (GitHub code search for
    VAEncMbDataLayout / the private types finds only the driver; libyami has only a getOutput
    hook "vp8 hybrid driver may need entropy code the coded buffer", no packer, in its full
    history). Haswell's MFX has no VP8 PAK.  Now: i965 keeps the client's coded buffer and gives
    the kernels a scratch MB-data surface (`I965_HYBRID_VP8_DUMP=dir` writes it per frame); the
    kernels also write the recon surface, so the packer is checked bit-exactly: libvpx decoding
    its bitstream must give the recon frame.
    Plan (agreed): C++ CPU entropy coder inside i965 after the kernels (learned from libvpx
    vp8/encoder/bitstream.c + tokenize.c, BSD), ME/RDO/transform/quant stay on the EUs; checked by
    decoding with libvpx and comparing PSNR with libvpx's own encode at the same QP.
  - JPEG on the Iris with libjpeg `cjpeg` files: 4:4:4 1x1 76.4 dB, 4:2:2 75.3, 4:2:0 75.5,
    4:1:1 75.2, grey 77.5 vs libjpeg's own decode (IDCT differences only). The broken case is
    FFmpeg's mjpeg yuvj444p: every component sampled 1x2 (MCU of 2 blocks per component).
    MFX_JPEG_PIC_STATE has eight fixed chroma types (400, 420, 422H_2Y, 444 = 1x1, 411, 422V_2Y,
    422H_4Y, 422V_4Y); none has Y 1x2 with Cb/Cr 1x2, and the BSD object takes the MCU interleave
    from the type. Splitting the scan per block row or describing a taller 4:4:4 MCU does not
    help: the block order inside the entropy data differs and DC prediction follows that order,
    so the Huffman data must be re-ordered. Hardware route kept for later: a lossless C++ re-pack
    of the entropy data to the 1x1 interleave, then MFX decodes it (IDCT and colour on the
    hardware). Until then `patches/va/0003` (C++ `i965_jpeg_layout.cpp`) refuses layouts MFX
    has no type for (gen75_mfd.c matched by ratios only, so these decoded into garbage).
- Batch 2026-12-19 (c).
  - OpenCL-CTS conversions on cld8 (Iris): FAILED 455 of 900. 416 build failures: every
    integer-to-integer `convert_*_rt{e,z,p,n}` stays an unresolved import (libclc leaves
    conversions to llvm-spirv, which maps only the names without a rounding mode). Fixed by the
    Pi OpenCL lane's generic `clc-int-convert-rounding.patch` (claude/pi5-opencl 5a5a690),
    stacked here with its `vtn-byval-pointer-width.patch` (32-bit-pointer devices given spirv64
    ByVal parameters; this device is 32-bit too) and its ByVal probe.  18 failures: double->float
    rtp/rtn/rtz near the f32 denormal range (rtp of a tiny double gave 0x1p-126, rtz of a tiny
    negative double gave +0x1p-126 in vectors): new generic `nir-round-f64-to-f32-directed.patch`
    (components/mesa/shared-nir) rounds the 53-bit significand with integer arithmetic for
    ru/rd/rtz (rte unchanged); host model vs the C library under fesetround: 60M doubles x 3
    modes, 0 wrong.  36 failures: vec3 widening 8/16-bit -> 32-bit conversions lose one element;
    new clprobe `vec3conv` reproduces the CTS kernel shape.
  - test_half on cld8: 11/13 (vstore_half_rtp/rtn under the 98 C abort in the first run).

- Batch 2026-12-19 (d).
  - GL CTS surfaceless needs GLES1: the CTS surfaceless platform (VK-GL-CTS
    `framework/platform/surfaceless/tcuSurfacelessPlatform.cpp`) picks EGL_RENDERABLE_TYPE by
    the context's major version (3 -> ES3_BIT, 2 -> ES2_BIT, anything else -> EGL_OPENGL_ES_BIT),
    so KHR-GL4x needs configs with EGL_OPENGL_ES_BIT, which Mesa only gives with gles1 built.
    Kits are now built with `-Dgles1=enabled` (owner's coordinator: "GLES 1.1 on is right").
  - Texel-offset A/B (series vs +`shared/elk-runtime-texel-offset`), Iris: GLES texture-offset
    CTS groups identical, 901 cases, 893 pass, 8 fail on both. The 8 are all sampler3D
    `textureOffset`/`textureProjOffset` in the fragment shader; the vertex-shader versions and
    the FS lod/grad offset versions pass, header DW2 is packed right (0x873 for (-8,7,3)), so
    the fault is the implicit-LOD `sample` message with a 3D offset. glprobe `tex3d_offset`
    isolates it per offset component and message kind.
  - TES payload (`shared/elk-vec4-tes-payload`) and HSW 64-bit MOV_INDIRECT
    (`shared/elk-hsw-64bit-mov-indirect`, same file as the Vulkan lane, sha256 c659b0bb): glprobe
    13/13 and 14/14 on the Iris incl. tess (0 of 768 wrong) and `fp64_indirect` (0 of 512);
    GL asm unchanged by the MOV patch (crocus GL uniforms are UBO 0 through
    `lower_uniforms_to_ubo`, so indirect uniforms are pull loads, not MOV_INDIRECT).
  - Pi OpenCL lane's `rusticl-spirv64-on-32bit.patch` (sha256 ca611f37, made with git diff)
    applies to this tree unchanged (their earlier 18d1f90c export had an end-of-file-anchored
    rusticl_nir.h hunk that failed here).
  - New generic NIR address format `shared-nir/nir-32bit-generic-address-format.patch`
    (coordinator-approved): `nir_address_format_32bit_generic`, a 32-bit pointer with the mode
    in bits 31:30 (00/01 global, 10 shared, 11 scratch; NULL 0), every case mirrored from
    upstream's 62bit_generic. Valid because HSW global addresses are GTT addresses below 2^31.
    `patches/0016-rusticl-crocus-generic-address-space.patch` (C/Rust, crocus-gated by a new
    `pipe_compute_caps.generic_address_space`): vtn and rusticl lower global/local/private and
    generic pointers with it (constant stays 32bit_global), `__local` argument offsets carry
    tag 0b10, and the device reports `CL_DEVICE_GENERIC_ADDRESS_SPACE_SUPPORT` and
    `__opencl_c_generic_address_space`. Learned from upstream 62bit_generic (Intel iris/anv) and
    the Pi OpenCL lane's generic plumbing. Test: clprobe `generic`, CTS generic_address_space.
  - SVM on crocus — what blocks it (Linux master `drivers/gpu/drm/i915/i915_pci.c`):
    `GEN7_FEATURES` (IVB, HSW) sets `ppgtt_type = INTEL_PPGTT_ALIASING, ppgtt_size = 31`; full
    PPGTT is gen8+ only. The Mac's i915 reports the same (aliasing, 2 GiB). So every context
    shares one 2 GiB GTT with every other client and scanout, and crocus places buffers by
    relocation (addresses move between execbufs).
    * Fine-grain system SVM: impossible on this hardware (47-bit host pointers, 31-bit GPU).
    * Coarse-grain SVM / `cl_ext_buffer_device_address`: i915 accepts EXEC_OBJECT_PINNED on
      aliasing PPGTT, but the pinned range is the shared GTT, so a fixed address can't be
      reserved and can collide (ENOSPC/eviction) with other clients: fragile, not shippable.
    * Kernel item (owner's decision, later; no kernel change on the Mac meanwhile): HSW
      `ppgtt_type = INTEL_PPGTT_FULL`. `gen6_ppgtt.c` already builds per-context 2 GiB gen6/7
      PPGTTs; full PPGTT on gen7 was default once and turned off for stability, so it needs a
      soak. With it: crocus softpins CL buffers in a private 2 GiB VM (a VMA allocator instead
      of relocations for those buffers), rusticl's VM path (`is_vm_supported`, host VA range
      reserved below 2 GiB) gives coarse-grain SVM and device addresses, enough for
      AdaptiveCpp USM (the SYCL repros compile today but need USM to run).

### Batch 2026-12-19 (e): R-0687 FINAL_SERIES, byte-read bug, samplers-64, fp16, piglit
- **FINAL_SERIES** committed (1036153): base 8246fd2 (tree d8ea3a6 = 3ec3217 = ce121db), 31 patches = series-mov
  + the Pi rusticl-spirv64 patch. Applies in order on the base. With intel-vk's 17 final/shared patches first,
  13 shared ELK/NIR patches are ALREADY_IN and `elk-hsw-vec4-bindless-sampler` conflicts (intel-vk's own variant of
  the same header write). Iris evidence is from two kits: kg-series-mov (GL) and cld13b (CL). Held out until
  they pass on the Iris: 0016 generic address space, 0017 half float, samplers-64, gcm pin.
- **Owner R-0642 (no full conformance yet):** the cts256 chain and the broad piglit offset run were stopped while
  still waiting for the lock. Only small targeted lists remain.
- **vec3race / vec3conv root cause (Iris dump, `logs/v3asm.raw`).** Every failing case is a sub-dword global load,
  down to a plain `dest[i] = src[i]` uchar copy (0 returned on 20k-45k of 262k channels with small or partial
  work-groups; local 64 passes). Those loads are stateless (BTI 255) DC byte-scattered reads with an all-zero
  header. The passing dword loads are untyped surface reads whose header sets M0.7 = 0xffffffff. Two candidate
  fixes are built on the M5 and wait for the Iris A/B: (A) `shared/elk-hsw-global-byte-header-mask` (M0.7 = sample
  mask for HSW global byte-scattered messages; keeps the native byte reads; preferred) and (B)
  `shared/elk-hsw-global-subdword-loads` (8/16-bit global loads as aligned dword loads plus shifts). The PRM's
  byte-scattered header text is not confirmed; neither ELK nor Beignet (which sends these headerless) says.
- **0016:** the clprobe `generic` failure was a probe bug. It checked CL_DEVICE_OPENCL_C_VERSION, which stays at
  1.2 on a 3.0 device by design; it now checks CL_DEVICE_OPENCL_C_ALL_VERSIONS. The CTS generic_address_space
  output was hidden by a grep filter; it needs a rerun.
- **0017 / fp16:** `shared/elk-nir-lower-fp16-gfx7` is the HasVK pass moved into ELK, with the names changed and the
  behaviour byte-identical (entry points `elk_nir_widen_16bit_temps_gfx7`, `elk_nir_lower_fp16_gfx7`). crocus runs it
  on HSW and exposes GL_AMD_gpu_shader_half_float (confirmed by eglinfo on kg-series-f16); mediump stays fp32.
  Its piglit group (288 compile tests + 1 execution test) did not run: see piglit below.
- **samplers-64** (generic `components/mesa/shared/mesa-core-max-samplers-64` + `shared/elk-crocus-samplers-64`):
  PIPE_MAX_SAMPLERS stays 32 (drivers report it directly, d3d12 uses it as a bitfield width, zink derives binding
  numbers from it). New frontend ceiling PIPE_MAX_SHADER_SAMPLERS 64; 64-bit sampler masks; combined units
  clamped to 32 x stages; YUV external lowering only below unit 32 (shared nir_lower_tex masks are 32-bit).
  sizeof(gl_context) is unchanged (844448); gl_program goes from 2048 to 2128. The patch applies to the Pi base
  5040b58efe, and a Pi g94 build with it has identical caps and shader output. crocus reports 64 on HSW through
  the sampler-state-pointer offset in the message header, so ELK's index limit is unchanged. The GL kit is built;
  glprobe `samplers64` waits for the Iris.
- **piglit:** built (1849 binaries), but waffle's surfaceless_egl fails at eglInitialize on the Mac while
  eglinfo/glprobe/glcts initialise fine. waffle is now rebuilt with GBM (`scripts/build-waffle-gbm.sh`, Mac
  `piglit/waffle-gbm`); `piglit-run.sh` takes PIGLIT_WAFFLE=gbm. Not yet run on the Iris.
- **Learned from (this batch):** Beignet's byte-gather encoding (headerless, real binding-table surfaces), the HasVK
  fp16 pass (intel-vk), upstream nir 62bit_generic, i965/ELK's sampler-state-pointer offset for samplers >= 16.

### Batch 2026-12-19 (f): far-loop pads extended to SIMD32 and the vec4 generator
- **What:** Gen7 jumps are 16-bit, so a WHILE reaches at most ~16K instructions back. intel-vk's
  `shared/elk-gfx7-far-loop-pads.patch` puts landing pads (ELSE JIP=UIP=+2, then an unpredicated WHILE) inside long
  loops every 16384-512 instructions. I extended that file in place (sha256 c33c881435b543a4, was 3cde037d31b0387c):
  pads now go up to SIMD32 (CL kernels), and the vec4 generator (HSW VS/TCS/TES/GS) emits them at exec size 8 and keeps
  the access mode; it no longer refuses programs over 16K instructions, but checks each jump as it is set (as FS does).
  Forward IF/BREAK/CONTINUE jumps over 16K still fail cleanly ("Shader too large to encode its jumps"); those need NIR
  restructuring (intel-vk's v51 dispatcher does this by hand).
- **Probes:** glprobe `farloop` (CS), `farloop_vs` (vec4 VS), clprobe `farloop` (+ `INTEL_SIMD_DEBUG=cs32`): a
  bottom-exit loop with a 20830-instruction body and divergent trip count, checked against a CPU reference.
- **Run (Mac CPU only, Intel noop drm shim, no GPU):** with pads, CS SIMD16 and VS vec4 compile (20830 instructions,
  1 pad each); without pads (kg-series-final) both fail with "too large to encode its jumps". Asm A/B (`scripts/ab-asm.sh`, kg-series-final vs
  kg-series-far, clkit-final vs clkit-far): all 15 other GL probe programs and all 17 other CL probe kernels are
  byte-identical (the GL files differ only in the git-hash line of the version string). The far-loop kernels fail
  without pads and compile with them at SIMD8, SIMD16 and SIMD32 (pads else(8)/else(16)/else(32); SIMD32 needs two). **Not run on the Iris yet** (queued in `scripts/check-after-run.sh`).
- **Review:** intel-vk reviewed and adopted c33c8814 (claude/intel-vk 671cef7, reported): no blocking problems; HasVK
  sample2 asm A/B byte-identical over 471 programs (their run). Behaviour change they noted: vec4 programs over 16K
  instructions that used to be refused now compile when every jump fits.
- **Probe caveat:** in GLPROBE_COMPILE_ONLY mode crocus's backend error does not fail the GL link, so glprobe prints
  PASS; the A/B and the logs are checked for "Failed to compile" instead.

- **vec3race shader dump analysed** (`~/claude-intel-gl/logs/v3asm.raw` from cld13b, captured 06:27): every HSW
  global byte access is a `DC byte scattered read/write, bti 255` whose header is all zero (148 reads), while
  the dword untyped store in the same kernel sets header M0.7 = 0xffffffff (`mov(1) g27.7 0xffffffffUD`). That
  matches the measured pattern: full 64-wide workgroups lose nothing, small or partial workgroups (local 2, scalar
  auto-local) lose bytes. So the header mask is the likely cause, and fix A (set M0.7 = sample mask for HSW
  global as for surface access) is the hardware route; fix B (dword loads + shifts) is the fallback. The Iris
  check in check-after-run.sh decides. Device-free reading only; nothing run.
- **piglit startup fixed by using waffle GBM** (Mac CPU only, noop drm shim, kg-series-final): piglit `glinfo -auto`
  with `PIGLIT_PLATFORM=gbm` and `piglit/waffle-gbm/lib` creates a context (GL 4.6 compat, HSW GT3); with
  `surfaceless_egl` it fails eglInitialize (EGL_NOT_INITIALIZED) through either waffle build, so the failure is in
  waffle's surfaceless path, not in the GPU or the driver. `scripts/piglit-run.sh` now defaults to GBM
  (`PIGLIT_WAFFLE=surfaceless` keeps the old route). Not yet run on the Iris.
- **series-next: every held patch stacked** (`patches/series-next`, `scripts/next.sh`): FINAL_SERIES + far-loop pads +
  byte-header fix A + fp16 (+0017) + samplers-64 (core + ELK) + CL generic (nir 32-bit generic format + 0016). M5:
  applies and builds as one GL kit (5f35879) and one release CL kit, rc 0. Mac CPU-only asm A/B against the far kits
  (shim, no GPU): GL native code identical for all 16 shared probes (only the version line and the 64-bit
  `samplers_used` print differ); samplers64 now compiles. CL: every kernel gains only fix A's `mov(1) gN.7 0xffffffff`
  before byte-scattered sends, except where the CL generic patches change the NIR (cl-local: more SLM untyped
  reads, f64conv, fatomics, vec3conv): 0016 turns on CL C generic address space, so clang emits generic pointers that
  are lowered later. Correctness and cost of that change wait for the Iris (cl14t on cld14 had 15/18 before).
## Not yet run
- Release build of the CL series (only debug cl64d tested). OpenCL-CTS still queued/open:
  conversions, bruteforce (decides the 3.1 math claim), integer_ops, images (streams, copy,
  read_write), basic/relationals/thread_dimensions (timed out at 400 s, re-run at 1100 s).
  piglit, GL CTS / dEQP not built. Video: MVC (no open-source VA client), VP8 encode, VC-1
  SMM0005 B-frames, JPEG 4:4:4 readback.
