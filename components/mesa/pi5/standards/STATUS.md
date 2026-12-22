# Pi 5 "other standards" lane (OpenCL, ES 3.2/EGL gaps, video, extras)

Branch `claude/pi5-standards` (Command-OS worktree `pi5-standards`). Patches here stack on
`../combined/next/Pi5-next.patch` (sha256 d9fc6f7a…, commit 5bfdeb5) over clean Mesa `5040b58efe`,
in this order: cl, es, mv, sem, tess, clfix, memobj, tespos, tfusync, snorm, tessfix2, tessfix3, esext2.
GL 4.6 and Vulkan 1.4 belong to the other two lanes.

M5 directory: `work/claude-standards/` (build lane `gl27-claude-standards`). Pi directory: `~/claude-standards/`.

## Files

| File | What |
|---|---|
| `cl.patch` | OpenCL: rusticl enabled for v3d by default, CL profiling timer, 64-bit integers (full profile), 64-bit kernel arguments |
| `cldeps.sha` | the Debian trixie packages (Rust 1.85, bindgen 0.71, LLVM/Clang 19, libclc 19, SPIRV-LLVM-Translator 19, ocl-icd, SPIR-V headers) unpacked into a private sysroot on the M5; Codex's SDK is untouched |
| `scripts/fetch-cl-deps.sh` | downloads/unpacks those packages (M5 guest, no root) |
| `scripts/build-cl.sh` | rusticl build in its own build dir (`build-cl`), private sysroot overlaid on /usr in a mount namespace |
| `scripts/build-clcts.sh` | OpenCL-CTS at Mesa CI's pin `43111c0c` for aarch64 |
| `scripts/make-cl-kit.sh` | packs `libRusticlOpenCL.so.1` plus the libraries the Pi lacks (LLVM 19, clang-cpp 19, LLVMSPIRVLib 19, libedit, libxml2.so.2, libz3, libtinfo) |
| `scripts/clinfo-shim.sh` | clinfo on the M5 under Codex's V3D no-device shim |
| `scripts/pi-cl.sh` | Pi: runs OpenCL-CTS binaries against the private kit (OCL_ICD_VENDORS, LD_LIBRARY_PATH; nothing installed) |
| `scripts/check-stack.sh` | strict stacking check on a clean `5040b58efe` + Pi5-next |
| `probes/tesscount.cpp` | ES probe of the CTS tessellation vertex counter (PRIMITIVES_GENERATED, 1-vertex patches) |
| `scripts/build-glcts.sh` | M5: Khronos ES CTS `opengl-es-cts-3.2.14.1` (Mesa CI's GLES pin), surfaceless target, glcts + deqp-gles31 |
| `scripts/glcts-shim.sh` | M5: runs CTS cases one by one under the no-device shim and records where the driver refuses a draw (no pixels) |
| `scripts/trace-route.py` | debug only: adds a stderr trace to every failing return of the V3D patch route (tess/GS emulation) |
| `scripts/cts/run-list.sh` | Pi: CTS case-list runner (private kwin + Xwayland); the fan is left to `command-fan-max` |
| `probes/snorm.cpp` | ES probe of EXT_render_snorm (six formats: clear, draw, blend, MSAA resolve) |
| `probes/tessmulti.cpp` | ES probe: many patches/instances/draws/indexed through TCS+TES with XFB, checks ids, vertex data and a barrier() peer value per point |
| `probes/ycbcr.cpp` | GPU: what the TMU returns for YCBCR_LUMA/420_CHROMA (needs `scripts/ycbcrprobe.patch`, debug only) |
| `probes/sandbuf.cpp` | GPU timing: drawing 4K straight from SAND planes as texel buffers vs a tiled blit |
| `probes/sepxfb.cpp` | Separable VS/TCS/TES/GS pipelines vs linked programs: which stage's capture lands in the buffer |
| `probes/dmaq.cpp` | EGL dmabuf formats/modifiers for NV12 and P030 on a GBM render node (what a compositor imports) |
| `probes/vaplane.cpp` | Wayland client: VA frames as linux-dmabuf buffers to the compositor; prints dmabuf feedback tranches and wp_presentation zero-copy |
| `va/tfu.patch` | libva-v4l2-request, on top of sand128.patch: vaGetImage detiles SAND128 with the V3D TFU (new C++ unit `src/tfu_sand.cpp`); the CPU detile stays as the fallback (`V4L2R_SAND_CPU=1` forces it) |
| `scripts/va-tfu.sh` | Pi: vaGetImage TFU vs CPU, bit-exact against the software decoder (framemd5), wall time; `CLIPS=` picks clips and free CMA is logged |
| `scripts/va-msp.sh`, `scripts/mkmsp.py` | Pi: HEVC Main Still Picture clips (x265 Main intra picture with the profile idc rewritten to 3) and their VA decode check |
| `scripts/one-probe.sh` | Pi: one probe against a private Mesa kit (private EGL vendor json, throwaway HOME) |
| `probes/p030gl.cpp` | GL client: a real P030 SAND128 decoder frame as ONE EGLImage through samplerExternalOES; fits the colour matrix/range and prints V3D ms per frame (de-risks kwin's 0002-p030-yuv-import.patch) |
| `probes/vagetimg.cpp` | vaGetImage timed directly with 2 extra surfaces; per-frame hash against software (NV12/P010) |
| `lists/es-xfb.txt` | the six ES CTS cases tessfix4 targets |
| `clock.patch` | EXT_shader_clock / ARB_shader_clock: a per-invocation read counter, subgroup-uniform in FS/CS (C++ unit `shader_clock.cpp`) |
| `probes/clock.cpp` | ES probe of clock2x32ARB: strictly increasing reads per invocation and subgroup-equal reads, VS/FS/CS |
| `probes/vafence.cpp` | VA: the fence a consumer reads from each CAPTURE dmabuf after each re-decode |
| `scripts/va-gi5.sh`, `scripts/chain12.sh`, `scripts/chain13.sh` | Pi chains: GetImage/CMA/fences; es-xfb on kit-f11; clock + kit-va7 |
| `probes/esext.cpp` | ES probe of EXT_texture_sRGB_R8/RG8, EXT_texture_compression_bptc, EXT_shader_samples_identical |
| `oomclean.patch` | v3d: a failed GPU allocation becomes a clean error. CL BOs record into CPU memory and the job is dropped at submit (`job->lost`); tile state, spill, shared memory and timestamp queries are checked; the BO log names the kind, size and errno |
| `esreg.patch` | ES extensions from the registry audit: EXT_shader_texture_lod, EXT_shader_non_constant_global_initializers, EXT_multiview_timer_query, OES_fragment_precision_high, OES_stencil1/4 |
| `oomfault.patch` | `V3D_FAIL_BO=name:n[,…]` fault injection (C++ unit `v3d_fault.cpp`) to prove every caller fails cleanly; EGL_IMG_context_priority at the one level V3D has |
| `probes/esreg.cpp` | GPU checks for every esreg/oomfault extension (pixels, errors); also the GL lane's INTEL_blackhole_render (draws/clears/blits/compute dropped, uploads kept) when a kit has it |
| `probes/f32probe.cpp` | what the TMU returns for RGBA32F with LINEAR filters, wrap modes and mip LOD (input for the GL lane's float filter) |
| `probes/extlist.cpp` | now also EGL device extensions and the GBM, Wayland and X11 display lists (built as `bin/extlist2`) |
| `scripts/registry-audit.py`, `audit/*.txt` | the Khronos registry cross-check and its two gap lists (ES 168, EGL 112 before esreg) |
| `scripts/chain21.sh`, `scripts/chain21-queue.sh` | Pi: kit-f23 checks (esreg, V3D_FAIL_BO sweep, P030 with injected failures, extlist2 on every platform, touched dEQP/KHR cases) |

## Progress log

### 2026-12-18 (M5, no GPU)

- rusticl was not in the build (Codex builds with `-Dllvm=disabled`). Upstream Mesa already runs
  rusticl on v3d in CI (`src/broadcom/ci/deqp-v3d-rusticl.toml`, `v3d-rpi5-opencl-cts-quick`), with
  known OpenCL-CTS fails listed in `broadcom-rpi5-fails.txt`, but only behind `RUSTICL_ENABLE=v3d`.
  So the work is enabling and extending, not porting.
- `cl.patch`:
  1. `gallium-rusticl-enable-drivers` accepts `v3d`; the build uses it, so no environment variable is needed.
  2. `timer_resolution = 19` (upstream Mesa main): CL profiling reported a 0 ns timer.
  3. `caps.int64` on the 7.1.10.2 soft-FP64 screen: the 64-bit integer lowering is already in the
     compiler options and already runs there (the FP64 library needs it). This turns the device
     from EMBEDDED_PROFILE into **FULL_PROFILE**. Side effect: GL also gains `GL_ARB_gpu_shader_int64`.
  4. 64-bit kernel arguments: `load_kernel_input` of 64-bit values became a 64-bit `load_uniform`
     that the backend can't emit (`Unknown NIR ALU inst: unpack_64_2x32_split_x`, hit by rusticl's
     own builtin kernels once int64 was on). Now read as 32-bit pairs and packed.
- Under the shim on the M5, clinfo reports: platform rusticl OpenCL 3.1, device V3D 7.1.10.2
  **OpenCL 3.0 FULL_PROFILE**, OpenCL C 1.2 (+3.0 feature set), SPIR-V 1.0–1.6 IL, 32-bit addresses,
  long vectors 1, profiling timer 19 ns. Images: no (v3d has `texture_sampler_independent = false`;
  see below). This is not a Pi result.
- OpenCL-CTS built (all 50 test binaries).
- ES: the KHR tessellation failures on the Pi (`glMapBufferRange` INVALID_OPERATION, "zero
  vertices") come from one place: the CTS sizes its buffers from a GL_PRIMITIVES_GENERATED query
  around a 1-vertex-patch draw (`TessellationShaderUtils::captureTessellationData`). A count of 0
  makes `bo_size` 0, and `glMapBufferRange(length = 0)` is INVALID_OPERATION by the ES 3.0 spec. The
  dEQP `tesscoord`/`winding` failures map length 0 the same way. Common factor of the failing
  groups versus the passing ones (dEQP `invariance`, `user_defined_io`): the TCS takes its
  tessellation levels from default-block uniforms. Probe `probes/tesscount.cpp` written to test
  that on the Pi.

### 2026-12-18 later (M5; Pi rebooting for the /home split)

- Scope widened by the owner: every optional OpenCL 3.0 feature, every ES/EGL extension, all 313 ES
  failures, video through the HEVC block.
- `cl.patch` now also has:
  5. OpenCL images. Upstream MR !29933 (Karol Herbst, draft) changes the shared compiler key and
     v3dv. Instead, Gallium-only: `cl_samplers.c` gives each (image, sampler) pair used by an OpenCL
     kernel its own combined unit, and the launch remaps bound views/samplers into those units
     (`v3d_launch_grid_cl`). Sampler-less reads get a default nearest/clamp sampler. GL never reaches
     it (only `MESA_SHADER_KERNEL` NIR). Codex's per-view formatless image store variants
     (`images.cpp`) already cover `image_store_formatted`. `texture_sampler_independent` is only read
     by rusticl.
  6. Subgroups: `max_subgroups` (compute caps); the shader subgroup features were already there.
  7. Device/driver UUIDs (device UUID identical to v3dv's) and `cl_gl_sharing`.
- Under the shim, clinfo now lists images (2D/3D writes, depth images, unorm_int_2_101010),
  cl_khr_subgroup_{ballot,non_uniform_arithmetic,non_uniform_vote,shuffle,shuffle_relative,extended_types},
  cl_khr_gl_sharing, cl_khr_device_uuid. Not yet a Pi result.
- GL/Vulkan check after these: `run-combine-m5.sh s2 cl.patch` -> T1..T5 PASS, same T1/T2/T3a/T3c/T4
  outputs as the claude-combine18/s9 reference. GL extension list gains only GL_ARB_gpu_shader_int64
  and GL_AMD_gpu_shader_int64 (from caps.int64). (The UUID/cl_gl_sharing change came after s2.)
- VA-API: `va/sand128.patch` on libva-v4l2_request (sofus13 1.3, GPL-3.0):
  * decode without a format converter for Broadcom SAND128 surfaces; GetImage untiles
    NV12MT_COL128 / NV12MT_10_COL128 to NV12 / P010 on the CPU;
  * VIDIOC_QBUF/DQBUF with the format's plane count (rpi-hevc-dec CAPTURE has 2 planes; length 1
    gave EINVAL);
  * mainline rpi-hevc-dec reads `bit_size` as the size after `data_byte_offset` for the NV12MT
    formats (raspberrypi/linux rpi-6.18.y hevc_d_h265.c, `old_bits`); the driver sent the whole slice,
    and the kernel rejected every slice ("data_byte_offset + bits > bytesused"). GStreamer 1.28's
    v4l2slh265dec on this Pi fails the same way ("No valid frames decoded"). Fixed in a
    `before_queue` hook once the CAPTURE format is known.
  * On the Pi before the reboot: vainfo lists VAProfileHEVCMain and HEVCMain10 / VLD. 30 frames
    decode through ffmpeg -hwaccel vaapi without errors but were not bit-exact yet; the bit_size fix
    was built but its run was interrupted by the reboot.

### 2026-12-18 evening (M5; Pi GPU reserved for timed speed tests)

- Base moved to Pi5-next d9fc6f7a (5bfdeb5, nir_unlower_io_to_vars clip/cull sizes); `cl.patch`
  (e42c2532) still stacks strictly (`check-stack.sh cl.patch` -> STACKS).
- `cl.patch` additions: `cl_khr_fp16` (compute-stage `fp16` cap only; V3D 7.1 has native 16-bit
  fadd/fmul/fmin/fmax, the shared compiler widens the rest, the same as v3dv's shaderFloat16),
  `cl_khr_subgroup_clustered_reduce` and `cl_khr_subgroup_rotate` (CLUSTERED/ROTATE features: the
  shared compiler already lowers them for v3dv; this also adds them to GL_KHR_shader_subgroup).
  clinfo under the shim lists them. Not yet a Pi result.
- EGL_KHR_partial_update (in progress, separate `egl.patch`): `set_damage_region` stores the damage
  bounding box on the back buffer, and the RCL skips supertiles outside it (they keep their old
  content). The approach follows lima's `lima_resource_set_damage_region`.
- ES/EGL extension list under the shim (`scripts/extlist-shim.sh`, s2 kit): 149 ES extensions,
  including GL_ANDROID_extension_pack_es31a and all of its parts. Missing compared with the best Mesa
  drivers: OVR_multiview/multiview2 (V3D has no multiview hardware; v3dv replays each draw per view
  with a broadcast GS; not ported yet), EXT_multisampled_render_to_texture, EXT_memory_object(_fd) /
  EXT_semaphore(_fd), EXT_clip_cull_distance, EXT_texture_compression_bptc, OES_texture_float_linear,
  EXT_render_snorm. GL compat profile reports 3.1.

- s3 (cl.patch on Pi5-next d9fc6f7a) and s4 (cl.patch + egl.patch): T1..T5 PASS, the same results as
  the s9 reference; Vulkan library unchanged (dbabe38d); GL extension list gains only the two
  gpu_shader_int64 entries; the EGL list gains EGL_KHR_partial_update (shim, `ext-s4.txt`).
- MSAA lead (read-only, no GPU): upstream Mesa CI runs the whole gles31-khr list on rpi5 with no
  shader_multisample_interpolation or sample_variables failures (`broadcom-rpi5-fails.txt`), and the
  base 5040b58efe already exposes sample shading. So the 49 Pi failures most likely come from the
  stack. Candidates: the Pi5-next interpolation changes in nir_to_vir.c (perspective weight at an
  offset, centroid Jacobian). The `samples_1` "check" and `position` cases fail too. To be bisected on
  the GPU with `probes/msinterp.cpp` and the CTS cases.
- Pi staging (copies only): `~/claude-standards/kit-s4` (GL/VK kit with egl.json/icd.json),
  `kit-cl` (rusticl 4d6f6ebc), `kit-va` (59abc6f1), `bin/{tesscount,msinterp,extlist}`,
  `pi-probes.sh`, `cts/run-list.sh` (the parent's runner).

- EXT_multisampled_render_to_texture(2) added to `es.patch`: `surface_sample_count`; a surface with
  `nr_samples > 1` on a single-sampled texture makes the job 4x and the color store resolves
  (DECIMATE_4X; depth/stencil keep sample 0). s5 (`cl.patch es.patch`): T1..T5 PASS; ES and GL lists
  gain only EXT_multisampled_render_to_texture and ...2. The reload of the single-sampled texture into
  the 4x tile buffer uses SAMPLE_0 load mode; `probes/msrtt.cpp` checks that it is preserved.
- Video: V3D has no video block. The HEVC decoder (rpi-hevc-dec, V4L2 stateless, /dev/video19) is
  usable through V4L2 directly and through VA-API with `va/sand128.patch`. Mesa has no V4L2-backed
  Vulkan Video driver (radv/anv/nvk drive their own video engines), so Vulkan Video decode on the Pi
  would need a new V4L2 stateless bridge in v3dv; that work now belongs to the Vulkan Video lane
  (branch `claude/pi5-vkvideo`), which reads `va/` and these notes on the decoder. There is no hardware encoder in the
  Pi 5 (H.264 encode was removed with the BCM2712), so no encode path in any API.
- Not done, with reasons: OES_texture_float_linear (V3D TMU cannot filter 32-bit float; v3dv marks
  R32* unfilterable; would need shader emulation); EXT_texture_compression_bptc on ES (GL core has
  it through Codex's compute decoder, `st_command_bc.cpp`, gated to API_OPENGL_CORE and fp64; an ES
  port of its shaders is needed); OVR_multiview: now in `mv.patch` (below).

- OVR_multiview / OVR_multiview2 / OVR_multiview_multisampled_render_to_texture: `mv.patch` (6f39bed2,
  stacked on cl+es; written by a helper agent on the M5). Ported from v3dv: a broadcast GS copies the
  VS outputs and writes gl_Layer from the view index (`pipeline_add_multiview_gs`), and each draw is
  replayed once per view with QUNIFORM_VIEW_INDEX (`cmd_buffer_set_view_index`). It also rewrites
  the state tracker's TGSI layered-clear GS (`util_make_layered_clear_geometry_shader`) in NIR:
  tgsi_to_nir has no GS support, so scissored clears of any layered framebuffer looped on v3d.
  M5 run mv2 (`cl.patch es.patch mv.patch`): T1..T5 PASS; GL/ES lists add only the OVR_multiview*
  entries. Pixel check `probes/mvprobe.cpp` not yet run on the GPU. Known limits: queries count each
  view's replay; quads/quad strips/polygons are refused with multiview.

### 2026-12-18 night (Pi GPU free; every run under `flock ~/claude-gpu.lock`, `scripts/pi-batch.sh`)

- **MSAA regression found and fixed** (`tess.patch`, v3dx_draw.c): the Pi 5 is 2712D0 (V3D 7.1.10),
  which takes the `GL_SHADER_STATE_RECORD_DRAW_INDEX` branch of `emit_shader_state_record`. That branch
  never set `enable_sample_rate_shading` (the older-record branch and both v3dv records do), so every
  `sample`/gl_SampleID/interpolateAtSample shader ran once per pixel. Upstream CI boards take the other
  branch, which is why CI passes. GPU, kit-f1: `probes/msinterp` all modes match (was cond_fail=all,
  gl_SampleID constant); `lists/es-msaa.txt` **49/49 Pass** (kit-mv2 without the fix: 49 Fail).
- **Tess PRIMITIVES_GENERATED = 0, root cause 1** (`tess.patch`, patches/vertex.hpp): with constant
  positions the GLSL linker folds gl_Position into the TES and leaves the VS empty; the patch route's
  vertex fetch refused an empty VS (`!writes`), so the whole draw was dropped (PATCH_BAD_STAGE; found
  with `scripts/debug-trace.patch` on the GPU and under the shim). Now an empty VS is accepted when
  the TCS reads no VS output. The counter still reads 0 on the GPU with that fix (kit-f1), so a second
  cause remains; tracing next.
- **VA-API HEVC: bitexact on the GPU.** kit-va (sand128.patch 8e6b0d27, debug dump removed):
  Main 1280x720 60 frames and Main10 1920x1080 30 frames decode through rpi-hevc-dec
  (/dev/video19, SAND128 Nc12/Nc30) and match ffmpeg's software decoder frame for frame
  (`pi-batch.sh va`, runs/b2).
- **EXT_multisampled_render_to_texture** (`probes/msrtt`): GPU pass (diag_partial 64/64, bad=0).
- **OVR_multiview/multiview2** (`probes/mvprobe`): GPU ALL=PASS (2 and 4 views, MSRTT multiview).
- **OpenCL on the GPU**: kernel compiles failed (`opencl-c-base.h` not found): the kit uses shared
  LLVM, so mesa-clc did not bundle the OpenCL C headers. `build-cl.sh` now sets
  `-Dmesa-clc-bundle-headers=enabled`; rebuild pending.
- **sem.patch** (new): `semaphore_create`, `fence_server_signal` and opaque-syncobj import for v3d,
  following Asahi's agx_fence.c. Turns on GL/ES `EXT_semaphore(_fd)` and rusticl `cl_khr_semaphore`
  (`cl_khr_external_semaphore_sync_fd`, `cl_khr_external_memory*` with it). M5 build f1: T1..T5 pass;
  GPU check pending.
- es-other (3): texture_cube_map_array textureSize in TCS/TES returns 0 and separable_programs_tf
  geometry_active still fail on kit-f1; looks like the same dropped-tess-draw class.
- **Tess root cause 2 fixed** (`tess.patch`): the patch grid required a position slot
  (`Grid::fits`), so a VS with no position write still failed. The grid now always has the slot and
  the VS fetch backs it with zeros. GPU, kit-tr5 (cl+es+mv+sem+tess, with debug trace):
  `tesscount` 96/96 non-zero (13..20 primitives, was 0); es-other: both cube-map-array textureSize
  cases **Pass** (separable_programs_tf.geometry_active still fails); `lists/es-tess.txt`
  (261 cases): **65 Pass, 184 Fail, 12 crashed** (was 261 Fail). Top remaining messages:
  `Invalid gl_Position data exposed in TE stage` and `Invalid gl_PointSize ...` (36 each,
  TCTE gl_MaxPatchVertices_Position_PointSize), image verification (11), image comparison (4).
  The 12 crashes are exit 137 in tessellation_shader.vertex.vertex_ordering/vertex_spacing and
  point_mode cases (long runs, next to look at).

### 2026-12-18 night: VA-API full range, speed, zero-copy (`scripts/pi-va.sh`, `probes/vaegl.cpp`)

- **4K (3840x2160) Main/Main10, 30 and 60 fps: blocked by CMA on Command OS r26.** The decoder fails
  `hevc_d_start_streaming` with `rpi-hevc-dec: Failed to alloc 0x800000 Coeff1 buffer`; dmesg shows the
  CMA pool is 64 MB (16384 pages) with ~640 pages free. 4K HEVC needs a larger pool (Pi OS players run
  with a bigger `cma=`/`dtoverlay=vc4-kms-v3d,cma-…`). That is a boot-config change plus reboot, which
  this lane must not do: **needs the owner/parent** (BLOCKER). Clips are ready on the Pi
  (`va-out/test-3840x2160-{main-60-120,main10-30-60,main10-60-120}.mkv`), and `va4k.sh` re-runs all
  checks in one step once CMA is raised.
- 1080p60 (120 frames, `pi-va.sh 1920x1080 120 main|main10 60`): **bitexact** Main and Main10.
  `ffmpeg -hwaccel vaapi -f null` reports 524 fps (Main) / 465 fps (Main10) at 0.24 / 0.18 CPU cores,
  but that loop does not wait on each surface, so treat it as a submission rate. The synchronised
  loop below (vaSyncSurface per frame) is the trustworthy number.
- **Zero-copy display path works.** `vaExportSurfaceHandle` gives two DMA-BUFs (luma, chroma) with
  `DRM_FORMAT_MOD_BROADCOM_SAND128` (column height 0, pitch = column height 1088 rows), NV12 or P030.
  EGL reports `EGL_EXT_image_dma_buf_import(_modifiers)`; v3d imports them, and its TFU detiles
  SAND128 in hardware when sampled. `vaegl` byte check (luma as R8, chroma as GR88, copied texel by
  texel): **0 wrong bytes over 3 frames** against the CPU download (itself bitexact vs software).
  Whole-surface `samplerExternalOES` import (what players use): mean |RGB - BT.601 limited| = 1.56,
  edges up to 118 from chroma filtering. Synchronised decode + export + import + draw at 1080p:
  **291 fps Main, 221 fps Main10** (110 frames each).
- Export detail to fix later: the modifier carries column height 0 (v3d then takes the plane pitch, so
  GL is right); KMS/vc4 scanout expects `DRM_FORMAT_MOD_BROADCOM_SAND128_COL_HEIGHT(h)`. mpv is not
  on the Pi and nothing may be installed, so no mpv run.
- Vulkan Video belongs to the new lane (`claude/pi5-vkvideo`); this lane keeps VA-API.

### 2026-12-19 early (Pi GPU runs under the lock until the CMA restart; then M5 only)

- **OpenCL-CTS on the GPU** (kit-cl2: rusticl with bundled clang headers; `pi-batch.sh … "cl1 cl2 cl3"`,
  `runs/cl3`). The earlier rc=127 everywhere was CRLF in Mesa's CTS list (`./test_basic\r`); `pi-cl.sh` strips it.
  Results: Compute Info 4/4, API 151/151, Common Functions 18/18, Geometric 8/8, Relationals 17/17,
  Thread Dimensions 6/6, Atomics 13/13, Events 30/30, Device Partitioning 9/9, Images (API Info) 6/6,
  Mem (Host Flags) 9/9, Select 22/22, Half Ops 13/13, C11 Atomics 33/33, Non Uniform Work Groups pass,
  Device timer 2/2, **cl_khr_semaphore 27/27** (sem.patch), SPIR-V new 231/232.
  Failing: Basic (timeout at 600 s in `vector_creation`; `readimage3d` UNORM_INT8 and `mri_one` failed before it),
  Compiler 71/73 (the include-directory tests: the CTS folders were not copied to the Pi; copied now),
  Profiling 32/33 (`write_image_float` ULP), Buffers 101/102 (`image_migrate`), Contractions 8/16,
  Printf crash in `%s` with an empty string, Subgroups crash (`pack_64_2x32_split` not lowered).
- **Fixes made for those (clfix.patch, built, T1–T5 fail=0; GPU re-run pending):**
  - CL contexts (`PIPE_CONTEXT_COMPUTE_ONLY`) now read images with 32-bit TMU returns, as CL needs full
    float precision (the UNORM_INT8 3D/multi-read and float ULP failures were 16-bit returns);
    sampler-less reads take their return size from their own unit (`backend_flags`).
  - 64-bit subgroup operations: `lower_shuffle_to_32bit`, then int64/pack lowering again after
    `nir_lower_subgroups` (sub_group_reduce of long made 64-bit ALU ops after int64 lowering had run).
  - A first build of that put the new context field before `pipe_context base`, which crashed every
    context (caught by T3 under the shim, fixed before any kit went out; kit-cl3/kit-cl4 discarded).
  - Contractions: V3D keeps fp32 denormals (v3dv reports shaderDenormPreserveFloat32) while rusticl reports
    no CL_FP_DENORM, so the CTS expects flushed results. Same rusticl code upstream. Not changed yet.
- **GL_EXT_memory_object / _fd** (memobj.patch, after freedreno's fd_resource_from_memobj): v3d imports
  v3dv memory as buffers and as tiled/linear textures with v3dv's slice rules. GL and Vulkan driver UUIDs
  are now the same hash ("V3D-MESA-DRV" + version, as radeonsi/radv share `ac_compute_driver_uuid`); the
  old build-id UUIDs never matched because GL and Vulkan are different libraries. This touches
  `v3dv_device.c` (driverUUID only). Probe `probes/memobj.cpp` (buffer + six image sizes/mip counts,
  dedicated and not, GL read and GL-write/Vulkan-read) is built on the Pi; GPU run pending.
- **ES tessellation** (kit-f2: + point size through the patch route): es-tess 67 Pass / 182 Fail (was 65).
  The big group (144) is `gl_MaxPatchVertices_Position_PointSize`: its TES writes no gl_Position, which
  the route refused (tespos.patch now supplies one). A probe of that case (`probes/tcte32.cpp`) under the
  shim still shows BAD_STAGE in `control::lower` for the 32-vertex TCS; tracing it now.
- es-msaa 49/49 Pass again on kit-f2; probes on kit-f2: tesscount zero=0 of 96, msrtt pass.
- **VA-API 4K after the CMA change (512 MB), run by the coordinator with `va4k.sh` (reported):** 4K Main 60,
  Main10 30 and Main10 60 bitexact; synced decode 143.8 / 123.2 / 128.3 fps at 0.13–0.21 cores. Zero-copy
  103/103 imported, bad=0; decode+export+import+draw 70.3 fps (8-bit), 56.5 fps (10-bit).
  - Why 10-bit is slower: every TFU SAND detile waited for all earlier rendering (`in_sync = out_sync`),
    so detile and draw ran strictly one after the other each frame, and the 10-bit detile moves 25%
    more input and writes 16-bit planes. The 8→10-bit time ratio (14.2 → 17.7 ms) equals the input ratio.
  - Fix (tfusync.patch, built, T1–T5 fail=0): a SAND detile no longer waits for earlier rendering (the
  kernel already orders the TFU job against its two buffers through their reservations); `out_sync`
    becomes the merge of the previous fence and the detile, so fences/glFinish still cover everything.
    Frame N+1's detile now overlaps frame N's draw.
  - vaegl now also checks 10-bit frames (external sample vs the P010 download) and prints a per-phase CPU
    breakdown and a GL-only import+detile+draw rate. Re-run on the Pi when it is free.

### 2026-12-19 (M5 only: the Pi is lent to the path-tracing session)

- **Fan rule** (owner, via the coordinator): every heavy Pi command runs as
  `flock ~/claude-gpu.lock command-fan-max -- env -u DISPLAY …`. `pi-batch.sh` and `va4k.sh` do this; the
  direct fan writes in `pi-cl.sh`, `pi-probes.sh` and `cts/run-list.sh` are gone.
- **tespos fix:** the default gl_Position added for a TES that writes none was not in the expected outputs,
  so `evaluation::lower` still refused it. All 12 `gl_MaxPatchVertices_Position_PointSize` variants of
  `probes/tcte32.cpp` now take the route under the shim (144 CTS cases on the Pi had this failure).
- **A local ES CTS for refusal hunting:** `build-glcts.sh` builds Mesa CI's GLES CTS pin for the surfaceless
  target in the guest; `glcts-shim.sh` runs cases under the no-device shim with a route-traced kit
  (`trace-route.py`). Results there are meaningless (no GPU) but every refused draw shows. On the 261-case
  ES tessellation list, f7 refused 4 cases (both GLES31/GLES32 copies of two tests):
  - `tc_barriers.barrier_guarded_write_calls`: NIR turned `tcs_result[gl_InvocationID]` inside
    `if (gl_InvocationID == 0)` into a constant index, and `control::lower` accepted only
    `load_invocation_id` as a store index. GLSL lets a TCS write only its own vertex, so tessfix2 accepts
    any index and addresses per-vertex stores by the invocation number itself.
  - `max_in_out_attributes`: its TES writes a 15-element output array in a loop the compiler leaves
    dynamic, and leaves undefined loop values. tessfix2 splits dynamic TES output stores into guarded
    constant-slot stores (as `nir_lower_indirect_derefs` would); tessfix3 turns undefined values into zero
    (not between TES and GS, where Codex's masked-lane check stays).
  - After both, the shim run of all 261 cases shows no refused draw (`gs6`). Builds f7/f8s: T1–T5 fail=0.
- **What the hardware failures are that the shim cannot show** (from the kit-f2 Pi run, read from its qpa):
  - zeros where later patches' data should be (data_pass_through index 20, barrier reads), and 65535 for
    gl_InvocationID/gl_PrimitiveID (a UINT32_MAX padding record read through a 16-bit TMU return, or a
    wrong patch row): next on the GPU, with a probe built from those tests.
  - the 10 "crashes" are the dEQP watchdog (touch interval) in vertex_ordering, quads vertex_spacing,
    identical_triangles and points_verification; the same cases take 30–70 ms on the shim, so the time
    is GPU work or waiting. Next on the GPU: the same cases with `--deqp-watchdog=disable` and timing.
  - `xfb_captures_data_from_correct_stage`: captured zeros where the GS stage's data was expected.
- **EXT_render_snorm** (snorm.patch): R8/RG8/RGBA8 SNORM render through 8I tile buffers with shader
  conversion, as V3D already does for 16-bit norms (V3D has no 8-bit snorm tile type); clears pack as snorm;
  blending goes through the existing software blend. ES now lists GL_EXT_render_snorm (f7). `probes/snorm.cpp`
  checks clear/draw/blend/MSAA resolve per format; GPU run pending.
- **Four more ES extensions** (esext2.patch, f9, T1–T5 fail=0): EXT_texture_sRGB_R8 and _RG8 (R8/RG8 sRGB
  sampled through the TMU sRGB bit, the same table entries v3dv already has), EXT_texture_compression_bptc
  (Mesa's CPU BPTC decode needed a sampled R16G16B16X16_FLOAT for the float modes; added as sampled-only so
  no existing format choice changes), EXT_shader_samples_identical (always false, which the extension
  allows; V3D has no compression state to consult). `probes/esext.cpp` runs without GL errors under the shim;
  pixels need the GPU.
- ES/EGL extensions Mesa knows that the kit still lacks, and why (from `extlist` on f7 vs `extensions_table.h`):
  OES_texture_float_linear (V3D does not filter
  32-bit float), EXT_texture_filter_minmax (no reduction mode; v3dv lacks it too), EXT_shader_clock /
  realtime_clock, EXT_clip_cull_distance (GL lane, ARB_cull_distance), KHR_texture_compression_astc_hdr
  (no HDR decode), EXT_window_rectangles, conservative raster,
  NV/INTEL/AMD vendor extensions, mesh shaders, Win32 handles, protected textures, YUV_target.

- **Upstream baseline for OpenCL on the Pi 5:** Mesa main already has manual CI jobs `v3d-rpi5-rusticl-full`
  and `v3d-rpi5-opencl-cts-quick` (`RUSTICL_ENABLE=v3d`, the same Mesa CTS list), with expected failures in
  `src/broadcom/ci/broadcom-rpi5-fails.txt`: API (queue properties, immutable-memory negative test),
  Basic (bufferreadwriterect, enqueued_local_size), all 8 contractions_float, Device timer, Math atan2/atan2pi,
  Profiling. Against that, this lane's kit passed API 151/151 and Device timer 2/2 on the GPU (kit-cl2);
  contractions_float fails here for the same reason as upstream (V3D keeps fp32 denormals, rusticl never
  reports CL_FP_DENORM for fp32 on any driver). cl.patch's change is enabling v3d by default plus the extras listed below.
- **kit-cl6** (rusticl from the full stack, `libRusticlOpenCL.so.1` sha256 9a0101a1…): clinfo under the shim
  reports OpenCL 3.1 (rusticl's own version at this Mesa). Staged for the Pi once it is free.

- **All KHR ES cases under the shim (gs-khr, f9 kit, 6603 cases of KHR-GLES31 + KHR-GLES32):** no case shows
  a refused draw (no STAGETRACE/EVALTRACE/CTRLTRACE). Pass/Fail there means nothing without a GPU. Six cases
  ended abnormally:
  - `nearest_edge.offset_left/right` (GLES31 and GLES32, rc137): the CTS stops itself with "Unable to map pixel
    format to texture format" for the surfaceless pbuffer. That is the harness config, not the driver.
  - `texture_cube_map_array.sampling` (GLES31 and GLES32, rc139): segfault after five "Export failed" from the
    shim's BO export. Check on the GPU whether the driver handles a failed export; if it crashes there too,
    it needs a NULL check.
- **es-sep (gs7):** `separable_programs_tf.{geometry,tessellation}_active` and
  `xfb_captures_data_from_correct_stage` print only ROUTETRACE lines from predicates that answer "no"
  (`v3d_patch_keep_gs` for a non-GS stage, `primitive_ids::uses`), not refusals. trace-route.py marks every
  `return false`, so a ROUTETRACE line alone does not mean a refused draw. The zeros captured on the Pi in
  `xfb_captures_data_from_correct_stage` are therefore a data problem on the GPU, not a refused route.

- **4K VA-API re-check on the GPU (`va4k.sh`, GLK=kit-f9 with tfusync, runs/n1218, 2026-12-19 02:11-02:34Z):**
  CmaFree 49,416 kB before and 339,644 kB after (the Pi session's desktops share CMA). The 1-second sampler's lowest
  reading was **1,952 kB**, during the first 4K decode. Every allocation still succeeded and dmesg shows no CMA or hevc
  errors, but the margin is small. All bitexact: 4K Main 60 at 143.5 fps synced, Main10 30 at 118.3, Main10 60 at 127.6,
  1080p Main at 510.6 (0.14-0.27 cores). vaegl (P030 now checked): 103/103 imported, bad=0. decode+export+import+draw
  ran at 72.7 fps for 8-bit (was 70.3) and **57.1 fps for 10-bit (was 56.5)**. GL-only import+detile+draw ran at
  80.3 / 61.4 fps, and the CPU waits 7.7 / 9.9 ms per frame on decode. tfusync's overlap gains only about 1-3%, so
  10-bit 4K is limited by GL detile and draw (61 fps alone), not by ordering. Next P030 step: a cheaper 10-bit detile
  (the TFU writes 16-bit planes; sampling P030 SAND directly or a 10-bit-packed target would halve the writes).
  Export still reports col_height=0 (`EXPORT ... modifier=0x0700000000000004`).

- **ES tessellation on the GPU, kit-f9 (full 13-patch stack, runs/n1218/batch/es-tess):** 225 Pass / 24 Fail /
  12 watchdog timeouts of 261 (kit-f2: 67 Pass / 182 Fail). The TCTE `gl_MaxPatchVertices_Position_PointSize`
  group, data_pass_through, tc_barriers and the gl_InvocationID/PrimitiveID cases now pass. Still failing:
  - KHR: `xfb_captures_data_from_correct_stage`, `separable_programs_tf.tessellation_active`,
    `inner_tessellation_level_rounding`, `max_in_out_attributes`, quads `fractional_odd_spacing` (each GLES31 + GLES32);
  - dEQP-GLES31: `shader_input_output.barrier`, three `misc_draw.fill_overlap_quads_*`, two
    `invariance.inner_triangle_set.*_fractional_odd_spacing`, six `tessellation_geometry_interaction.render.limits.*`,
    three `...render.scatter.*`;
  - the 12 timeouts are the `es-wd` list (vertex_ordering, quads vertex_spacing, identical_triangles,
    points_verification).
- **The 12 watchdog timeouts are slow, not wrong (es-wd, DEQP_WATCHDOG=disable, kit-f9):** 8 ran and all pass,
  taking 42-245 s each (vertex_ordering 221/245 s, points_verification 150 s, quads vertex_spacing 44-76 s,
  identical_triangles 42 s). The 15-minute box stopped the remaining four GLES32 copies. The time goes into the compute
  emulation, so the hardware-tessellation lane (claude/pi5-hw, R-0668) owns it. This lane does no emulation-only
  speed work.
- **tessmulti was a probe bug, not a driver one:** the first GPU run failed all 58 configurations with
  generated=0. Bisected on the GPU (TM_NOBAR, TM_NV, TM_DRAW, TM_PLAIN, TM_NOXFB, TM_MIN): nothing drew in any
  variant, because a surfaceless context has no default framebuffer. With a complete FBO (as tesscount has),
  **all 58 pass on kit-f9**: many patches, instances, indexed draws, split draws, barrier() peer values,
  gl_PrimitiveID restarts.
- **Probes on kit-f9 (GPU):** memobj fail=0 (UUIDs match), esext fail=0 (sRGB R8/RG8, BPTC, samples_identical),
  snorm fail=0 (all six formats: clear, draw, blend, MSAA resolve), tesscount zero=0/96, msrtt bad=0, clgl 0/4096 bad.
  EXT_memory_object, EXT_render_snorm and the esext2 extensions are confirmed on the hardware.
- **OpenCL-CTS on kit-cl6 (clfix in; runs/n1218/batch/cl1..cl4):** now passing: Compiler 73/73 and Profiling 33/33
  (clfix's 32-bit TMU returns). Still passing: Compute Info, API 151/151, everything else listed under kit-cl2, and
  cl_khr_semaphore 27/27. Unchanged: Basic (timeout at 600 s), Buffers 101/102, Contractions 8/16 (fp32 denormals,
  as upstream), SPIR-V new 231/232, Printf crash at `printf("%s","")`. Subgroups still aborts:
  `Unknown NIR ALU inst: pack_64_2x32_split` in subgroup_functions_core, so clfix's second int64/pack lowering does not
  reach this case; work_item_functions_core also reports "expected sub group id's are missing". Run for the first
  time (cl4): Kernel Methods, clCopyImage 2D, clFillImage float pass; Kernel 2D float 0/2 and clReadWriteImage 3/6
  fail (CL_MEM_WRITE_ONLY samples do not validate). Under the no-device shim the CTS Subgroups binary hangs on the
  first kernel (`scripts/clcts-shim.sh`, rc 124), so the compile has to be reproduced another way (next: print NIR
  from a standalone clBuildProgram of the CTS kernel).

- **Can the TMU sample the decoder's SAND output directly? (R-0668; read from Mesa 5040b58efe + stack)**
  - V3D 7.1's TEXTURE_SHADER_STATE has `Texture Data Format YCBCR_LUMA` (39) and `YCBCR_420_CHROMA` (40), plus
    `texture base pointer Cb/Cr` and `Chroma offset x/y` (v3d_packet.xml). No driver uses the two formats. v3dv
    sets the Cb/Cr pointers to the plane's own base and samples YCbCr planes as R8/RG8
    (v3dvx_image.c, v3dvx_formats.c `format_table_ycbcr`).
  - The TMU's only memory layouts are Raster, Lineartile, UB-linear and UIF (`enum Memory Format`). None is a SAND
    column layout. SAND appears only as a TFU *input* format (`V3D71_TFU_ICFG_FORMAT_SAND`, v3dx_tfu.c
    `tfu_sand`). So the YCbCr formats do not remove the detile by themselves: they still read a raster or UIF plane.
  - A SAND128 plane is still a raster layout the TMU can read, if each 128-byte column is treated as one layer of a
    2D array: width 128 bytes, height = column height, array stride = 128 x column height (64-byte aligned).
    8-bit: luma R8 128 wide, chroma RG8 64 wide. P030: each 32-bit word holds three 10-bit samples, so RGB10_A2
    texels 32 wide, with the shader picking the component. The cost is driver-side lowering of
    samplerExternalOES for SAND imports: layer = x / column width, manual bilinear across column edges (a
    four-texel fetch on P030), and the YCbCr matrix. No TFU pass and no 16-bit intermediate planes (about 25 MB
    written and read again per 4K 10-bit frame today). Next: a driver experiment with the luma plane as a
    128-wide R8 array, and a TMU probe of what YCBCR_LUMA/420_CHROMA return with Cb/Cr pointers set (is the
    hardware doing the colour conversion?), each measured against the 61.4 fps GL-only figure.

- **YCbCr TMU formats and direct SAND sampling, measured on the GPU (runs/n1219, 2026-12-19):**
  - `probes/ycbcr.cpp` with the debug-only `scripts/ycbcrprobe.patch` (kit-y1: the full stack plus an env override
    that sets texture type 39/40 and Cb/Cr pointers on raster R8 textures): the override never applies. v3d gallium
    copies every non-1D raster texture into a tiled shadow before sampling (v3dx_state.c: "V3D still doesn't support
    sampling from raster textures"), and v3dv gives linear images no SAMPLED bit ("Raster format is only supported
    for 1D textures"). The baseline values are exact (R = Y, G = B = 0, A = 1 for fetch, nearest and linear). Testing
    YCBCR_LUMA/420_CHROMA needs a UIF/LT plane set, and the decoder writes SAND, so even if they work they do not
    remove a copy.
  - **SAND planes read directly as texel buffers** (`probes/sandbuf.cpp`: SAND column addressing, bilinear
    filtering in the shader, BT.709 limited range, 3840x2160 RGBA8 target; pixels match a CPU reference with
    maxerr 0-1): **26.1 fps 8-bit, 16.0 fps 10-bit**. The TFU detile path does 80.3 / 61.4 fps GL-only. A plain
    tiled RGBA8 full-screen draw costs 2.4-2.5 ms (400 fps). Texel buffers have no hardware filtering, so each
    pixel takes 12 (8-bit) or 16 (10-bit) dependent fetches. Direct sampling is 2.3-3.8x slower, so the TFU detile
    stays the GL path. (Also seen: GL_MAX_TEXTURE_BUFFER_SIZE reports 65536, but 11 MB buffers fetch correctly.)
  - **Next lever for 10-bit 4K at 60+: KMS scanout.** The Pi 5 display hardware (HVS) scans out
    SAND128/P030 directly, which is how the Pi OS players reach 4K60 without the GPU. That needs the export
    modifier fixed to `DRM_FORMAT_MOD_BROADCOM_SAND128_COL_HEIGHT(h)` (today col_height=0) and a plane-scanout test.
    In GL, the remaining lever is the TFU's 16-bit output for P030.
- **texture_cube_map_array.sampling on the GPU (kit-f9, runs/n1219/cube):** GLES31 and GLES32 both pass. The
  segfault was the shim's failed BO export, not the driver.
- **ES tess failure triage (kit-f9):** `xfb_captures_data_from_correct_stage`: the logged link error
  ("BLOCK_INOUT.value undeclared") is the expected failure the test asks for (XFB from the TCS). The real failure is
  zeros captured from the GS program of a separable VS|TCS|TES|GS pipeline. `separable_programs_tf.tessellation_active`
  is the same pattern, so it is the XFB layout of separable tess+GS pipelines in the route, not the GLSL frontend.
  `max_in_out_attributes` captures values from the wrong vertex/attribute (14880 vs 8160). `inner_tessellation_level_rounding`
  finds no marker triangle. quads `fractional_odd_spacing` gives 31 segments instead of 29, at inner (32, 64): level
  rounding. The dEQP image failures (fill_overlap_quads, barrier, tess+GS limits/scatter) need images. Upstream
  nouveau gm20b lists the same `xfb_captures_data_from_correct_stage`, `max_in_out_attributes` and quads
  `inner_tessellation_level_rounding` as fails.

- **SAND export modifier: column height 0 is correct for the two-plane export (read from raspberrypi/linux
  rpi-6.12.y vc4_plane.c).** For SAND128, vc4 and vc6 put a nonzero `fourcc_mod_broadcom_param` into the pitch of
  *both* planes. With param 0 they use each plane's own `fb->pitches[i]` as its column height. Our export already
  gives luma pitch = column height (2160 / 1088) and chroma pitch = half (1080 / 544), so a nonzero
  `SAND128_COL_HEIGHT(h)` would give chroma the luma column height and break it. v3d GL takes the same per-plane pitch
  (`sand_col128_stride = whandle->stride`). No change made; the earlier "fix later" note was wrong.
- **Through the compositor (`probes/vaplane.cpp`, runs/n1219/vaplane.txt):** a fullscreen Wayland client on the
  desktop kwin (`/run/command-kde/kde02`, no DRM master, no setting changed) wraps each VA frame as a linux-dmabuf
  wl_buffer, with no GL in the client. debugfs (`/sys/kernel/debug`, root:perf) is not readable, and kwin's debug logs
  would need a restart, so the evidence is dmabuf feedback v4 and wp_presentation flags:
  - kwin's default and surface feedback have **no scanout tranche** (3 tranches, all render-only, also when
    fullscreen). The renderer tranche offers NV12 + SAND128 and NV12 linear, but **not P030 + SAND128**.
  - 4K **P030 is rejected** ("importing the supplied dmabufs failed"). kwin's own GL stack cannot import 10-bit SAND.
  - 4K and 1080p **NV12 SAND128 are composited, not scanned out**: every frame has flags 0x7 (vsync, hw clock,
    hw completion) and zero_copy=0. They presented at 54.7 fps (4K) and 55.9 fps (1080p) on a 1920x1080 output.
  - So with this desktop, 10-bit 4K needs (a) kwin's GL stack to import P030 SAND (our v3d does, so kwin on the
    stack's driver) and (b) kwin direct scanout or HVS planes, which belongs to the upscaling session's
    claude/upscale-display lane.

- **Separable tess pipelines lost their capture (tessfix4.patch, kit f10, T1-T5 PASS).** `probes/sepxfb.cpp`
  copies the CTS shaders (VS -> TCS -> TES isolines point_mode -> optional GS, `BLOCK_INOUT.value`). On kit-f9
  (runs/n1219/sepxfb-f9.txt), linked programs and pipelines where only the last stage declares capture were right.
  But every tess pipeline where a VS or TES program also declares capture drew nothing (written=0): 6 of 19
  configurations. VS -> GS pipelines without tessellation were right. GL captures only from the last vertex
  stage, and a linked program keeps capture only there. The route refused the draw when the VS had TF specs
  (`v3d_patch_access`), and the TES/GS check rejected a TES with `xfb_info`. Fix: the route's VS copy drops
  capture (the VS is never last there). With a GS bound, the draw uses a TES copy without capture, and the
  VS-TF refusal only applies when no TES is bound. Covers xfb_captures_data_from_correct_stage (GLES31/32) and
  separable_programs_tf.tessellation_active.
- **max_in_out_attributes was a limit mismatch, not wrong data.** Route limits were TCS in/out 64/128 and TES
  in/out 128/64 components. The CTS reference only matches the shader when TES input equals TCS input or the
  TCS limits are equal. Modelled in Python: GLSL gives 14880 for (64,128,128,64), exactly what the GPU
  captured; the reference says 8160. TES input is now 64 (the ES minimum, and what the VS can feed),
  TCS output stays 128.
- **Not taken on (R-0668): the tessellator-pattern failures.** quads fractional_odd 31 vs 29 segments,
  inner_tessellation_level_rounding, fill_overlap_quads x3, invariance inner_triangle_set x2. Reading the CTS:
  it expects each inner quad ring to be subdivided afresh (n-2k segments, with two short ones at each
  fractional level). The route instead builds the quad interior as one grid that reuses the outer 1D lattice,
  so ring 1 at inner 32 gets 31 equal segments. That needs a ring-based quad generator in the emulated
  tessellator, so it is emulation-only and goes to claude/pi5-hw with the fixed-function tessellator. The
  same goes for shader_input_output.barrier (TCS barrier in the compute emulation) and the tess+GS limits x6
  and scatter x3 image cases (route GS path).

- **Why kwin refuses P030 SAND (2026-12-19).** The driver is not the cause.
  - `probes/dmaq.cpp` on the GBM render node with the system driver (`/opt/command-os/graphics/current` ->
    mesa-command, installed 2026-12-18 17:13) offers NV12 with UIF, LINEAR and SAND128, and P030 with SAND128
    only (external-only). This is base Pi5 v3d code (`v3d_screen_query_dmabuf_modifiers`), not a patch from
    this lane. vaegl imports P030 SAND as one EGLImage at 61 fps.
  - The desktop kwin started at 16:51, before that install. Its `/proc` maps and fdinfo are unreadable
    (it holds CAP_SYS_NICE, so it is non-dumpable). Which build it has mapped can't be read; it is the
    prefix from before 17:13.
  - kwin 6.6 (`opengl/eglbackend.cpp`) does not import an external-only dmabuf as a single EGLImage. It
    imports each plane with the format's `yuvConversion` from `FormatInfo`
    (`utils/drm_format_helper.cpp`), which lists NV12 (GL_R8) and P010 (GL_R16) but has no P030 entry.
    So NV12 SAND imports plane by plane (v3d offers R8/RG8 SAND128 for exactly this), and P030 SAND fails
    the import test.
  - Fixing it is a kwin change, not a Mesa change. Either add P030 with a plane path that unpacks three
    10-bit values per 32-bit word, or let kwin sample external-only images as one external texture. Direct
    HVS scanout of P030 SAND is supported in vc4_plane.c, but kwin tests the import before it tries a plane.

- **tessfix4 on the GPU (kit-f10, 2026-12-19).** sepxfb: 6 failing configurations -> `RESULT sepxfb fail=0`.
  CTS (runs/n1219/f10/es-xfb): xfb_captures_data_from_correct_stage GLES31 and GLES32 Pass,
  separable_programs_tf.tessellation_active and geometry_active Pass. max_in_out_attributes became
  NotSupported: the test needs GL_MAX_TESS_CONTROL_OUTPUT_COMPONENTS == GL_MAX_TESS_EVALUATION_INPUT_COMPONENTS.
  The M5 tessfix4 is now amended to 64 components in and out of both tess stages (kit f11, T1-T5 VERDICT rc=0);
  its GPU check is queued. The lane's `tessfix4.patch` is still the f10 version that was tested.
  **es-tess on kit-f10 (261 cases, runs/n1219/f10/es-tess): 228 Pass / 19 Fail / 2 NotSupported / 12 watchdog**,
  against kit-f9's 225 / 24 / 0 / 12. Case by case, the only changes from f9 are: xfb_captures_data_from_correct_stage
  GLES31 and GLES32 and separable_programs_tf.tessellation_active Fail -> Pass, and max_in_out_attributes x2
  Fail -> NotSupported. No regressions. The 19 left are all tessellator-pattern or route-GS cases left to the
  hw path (quads fractional_odd x2, inner_tessellation_level_rounding x2, inner_triangle_set x2,
  fill_overlap_quads x3, TCS barrier, tess+GS limits x6, scatter x3). The 12 watchdog cases are the same slow ones as f9.
- **Scanout through kwin, measured with V3D time (vaplane2, runs/n1219/vaplane2.txt).** kwin's fdinfo can't be
  read (non-dumpable), so the probe reads the V3D sysfs `gpu_stats` runtime per queue from frame 30 on.
  The V3D was idle before each clip (0 ms in 5 s).
  - 4K NV12 SAND128: 59.1 fps presented, V3D render 8.20 ms + bin 0.39 ms per frame (52% busy): composited by kwin
    on the GPU, not scanned out. 1080p: 59.4 fps, render 7.77 ms per frame, also composited.
  - kwin sent one feedback update per surface and no scanout tranche, so there was no format to reallocate into.
  - 4K P030 still rejected by kwin.
- **TFU GetImage (va/tfu.patch, kit-va3, 2026-12-19).** From the hw lane's tfuprobe result: vaGetImage imports both
  SAND planes' dmabufs, submits one TFU job per plane (R8/RG8; R10X6/RG10X6 for P030 -> P010) into a v3d BO, waits on a
  syncobj and copies into the VAImage. 1080p NV12: bit-exact vs software for TFU and CPU, 120 frames each.
  4K failed in the decoder itself (`resource allocation failed`, CPU path too), with 173 MB CMA free while the CTS
  run and kwin were resident; rerun queued with CMA logged. Before the failure, 4K Main10 ran 135.8 fps
  end to end through the TFU vs 32.2 fps through the CPU detile (not yet proven bit-exact).
- **Client route for kwin (vaplane3, `VAPLANE_TFU=1`).** Each SAND128 frame is detiled by the TFU into a linear
  NV12 or P010 dmabuf from a pool of 4 v3d BOs. kwin imports P010 linear with its per-plane R16 path. Queued.
- **HEVC Main Still Picture.** libva has no MSP profile, so ffmpeg refuses an MSP stream through VA
  (`No support for codec hevc profile 4`). x265 can't write MSP (`profile=msp` writes Main, `mainstillpicture`
  writes Rext), so `scripts/mkmsp.py` rewrites a one-picture Main intra stream's profile idc to 3. VA check queued.
- **Client TFU route through kwin, measured (vaplane3, runs/n1219/vaplane3.txt).**
  - 4K P030 -> P010 LINEAR: kwin imports it. 29.8 fps presented. V3D per frame: render 15.8 ms (kwin samples P010)
    + TFU 21.2 ms + bin 0.6 ms, 113% busy. The TFU job took 17.5 ms per frame against 8.3 ms in the quiet hw-lane
    probe (it shares memory bandwidth with kwin).
  - 4K NV12 -> NV12 LINEAR: 47.6 fps (TFU 8.3 ms + render 9.3 ms), worse than handing kwin NV12 SAND directly (59.1).
  - With P010 linear, kwin sent a scanout tranche at frame 7: XR30/AB30/XB30/AR30, AB24/XR24/AR24/XB24, and
    NV12 linear + NV12 SAND128 + RG16. There is no P010 or P030 in it, so kwin would put 8-bit NV12 (even SAND) on a
    plane but no 10-bit YUV. That goes to the upscaling session's kwin work.
- **P030 SAND128 as one EGLImage (probes/p030gl.cpp, no compositor; de-risks kwin's 0002-p030-yuv-import.patch).**
  - Import and samplerExternalOES work on the system driver and on kit-f11, with the same numbers.
  - Colour is right and Mesa follows the EGL hints. No hint gives BT.601 limited (the EGL default), and the 709 and
    2020 hints give BT.709 and BT.2020 limited. Against the software decode with bilinear chroma, BT.2020 limited:
    mean 1.09, p99 7.9, p99.9 10.4, max 14 (10-bit codes). Every other matrix or range is 15-70 codes off. An earlier
    590-code max came from a nearest-chroma reference at a sharp edge.
  - Cost is per draw, not per import: 1/2/4 draws per frame take 23.5/44.6/87.4 ms of V3D (render 14.4/28.3/55.2,
    TFU 7.4/13.1/25.5). Each draw that samples the image converts SAND30 again (~6.5 ms TFU + ~14 ms render).
    That is a v3d conversion step; the perf lane takes the fix, and this lane keeps the measurement.
- **4K Main10 GetImage "stall" is CMA exhaustion, not a leak.** The driver log reads: `failed to allocate CAPTURE
  buffer #8 (16588800 bytes; already 8 buffers ~126 MiB): Cannot allocate memory`, with CmaFree at 13 MB while
  other jobs ran. The VA driver binds one CAPTURE buffer per VA surface the first time it decodes into it, and
  ffmpeg's surface pool is LIFO, so the buffer count is the most frames the client holds at once. The ffmpeg CLI
  (decoder -> filter queue) holds ~15, which is ~250 MB at 16.6 MB per 4K P030 buffer. 4K NV12 (12.4 MB) fits.
  The buffer size is already minimal (40 columns x 128 B x 2160 + 1080 rows). The HEVC block
  (`1000800000.codec`, brcm,bcm2712-hevc-dec) has no `iommus` property and the running device tree has no IOMMU
  groups at all, so the decoder needs contiguous CMA. A non-CMA path or a bigger CMA would need a device-tree or
  boot change, which is the owner's call.
- **vaGetImage timed directly (probes/vagetimg.cpp, kit-va4, runs/n1219/va-gi.txt).** Each mode ran 60 frames,
  every frame hashed against the software decode: 0 mismatches everywhere. Mean per frame:
  - 4K P010: in-place TFU 10.34 ms, TFU + copy 27.4 ms, CPU detile 389 ms.
  - 4K NV12: in-place 3.44 ms, TFU + copy 14.1 ms, CPU 15.3 ms.
  - 1080p NV12: in-place 0.91 ms.
  - In place, the VAImage is a cached memfd shared through `/dev/udmabuf` (video group) and imported into v3d. The
    TFU writes both planes and a DMA_BUF_SYNC invalidates the CPU view. This is the default; `V4L2R_TFU_COPY=1`
    selects TFU + copy and `V4L2R_SAND_CPU=1` the CPU path.
  - The client needed 6 CAPTURE buffers. The ffmpeg CLI failed at #7 (~110 MB) under the shared CMA load.
  - The 10-bit CPU path did a 4-byte memcpy per sample from the uncached mapping. kit-va5 moves the CPU detile into
    the C++ unit (R-0663) and reads each 128-byte column row once; its check is queued.
- **f11 (tessfix4 with 16 in/out tess attributes): KHR max_in_out_attributes now passes.** runs/n1219/f11 (chain12):
  all six es-xfb cases Pass, including the two KHR-GLES31/32 tessellation_shader max_in_out_attributes cases that f10
  reported NotSupported. sepxfb on kit-f11: fail=0. tessfix4.patch in the lane is the f11 version
  (sha256 c8c6ed48...).
- **Write fences on CAPTURE dmabufs (kit-va6) do nothing; kit-va7 turns them off by default.**
  - runs/n1219/va-gi5.txt, probes/vafence.cpp: 30 decodes, 24 re-decodes of the same 6 surfaces. The fence read
    back is the same signalled stub every time (`detached-driver/signaled-timeline ts=51000000`) on kit-va5 (no
    fences) and on kit-va6 (fence imported at each DQBUF): fence_changed=0 on both.
  - Why: a syncobj created signalled holds the kernel's one shared stub fence, and EXPORT_SYNC_FILE skips
    signalled fences (the perf lane's finding). A signalled write fence cannot mark new content.
  - kit-va7 (va/tfu.patch): `v4l2r_mark_written` runs only with `V4L2R_WRITE_FENCE=1`. chain13: vafence shows the
    same stub with fences off and with `V4L2R_WRITE_FENCE=1` (fence_changed=0 both). vagetimg in place, 0
    mismatches: 1080p NV12 0.92 ms, 4K NV12 3.48 ms. The kwin playback line printed nothing (KDE was being
    restarted by the Pi session to free CMA); kit-va6 playback was 59.6 fps, and kit-va7 only skips that code.
  - Playback did not change with kit-va6: vaplane2 4K NV12 through kwin 59.6 fps, render 8.28 ms + bin 0.45 ms per
    frame (59.1 fps / 8.20 ms before).
- **CMA 600-frame check (coordinator's instructions, runs/n1219/va-gi5.txt): not conclusive, CMA was already low.**
  - CmaFree at the start 132,520 kB of 524,288 kB: under the ~300 MB bar, so no conclusion is drawn.
  - The ffmpeg CLI 4K Main10 run failed at CAPTURE buffer #5 (~79 MiB allocated); CmaFree fell to 10,768 kB and
    came back to 134,568 kB at the end. The vagetimg 4K Main10 runs (kit-va5, kit-va6) failed the same way at #5,
    so the kit-va5 C++ 10-bit CPU detile time is still unmeasured. 4K NV12: in-place 3.55 ms, C++ CPU 14.89 ms
    (C version 15.3 ms), 0 mismatches.
  - Who holds the memory: none of this lane's processes held a dmabuf. `/sys/kernel/debug/dma_buf/bufinfo` is
    readable. Read just after the run, it listed 383 MiB in 49 dma-bufs: 48 exported by `drm` (379.5 MiB, mostly
    8,298,496 B, which is one 1920x1080 32-bit buffer each; attached to `1002000000.gpu` or to nothing) and one 4 MB
    videobuf2 buffer (hvs + gpu). Other users' fdinfo is not readable, so the owning processes are not known.
  - The owner decides about a bigger pool. A rerun needs a moment when the desktop and the other lanes hold less
    CMA.
- **dEQP-EGL pass 1 on kit-f12 (scripts/egl-run.sh; coordinator's read-only build ~/claude-perf/deqp-egl, VK-GL-CTS
  opengl-es-cts-3.2.14.1, nullws; EGL_PLATFORM=surfaceless, pbuffer surfaces; runs/egl-kit-f12/pass1.txt):**
  4117 cases: 2037 Pass, 2078 NotSupported, 1 QualityWarning, 1 Fail, no crashes.
  - Fail `negative_api.create_pixmap_surface`: the CTS wants EGL_BAD_CONFIG/EGL_BAD_PARAMETER for config -1. Mesa
    returns EGL_BAD_NATIVE_PIXMAP first on the surfaceless platform, as EGL_MESA_platform_surfaceless requires
    ("This check must occur before checking the EGLConfig", eglapi.c). It comes from the test platform, not the
    driver; a Wayland/X11 run would test the real ordering.
  - QualityWarning `get_proc_address.core.gles`: the reason is in the logs chain14 keeps.
  - NotSupported is mostly window, pixmap and swap work that nullws cannot create (buffer_age, color_clears,
    native_*_mapping, swap_buffers*, partial_update, preserve_swap, resize, get_frame_timestamps). It also covers
    groups that may be real gaps: fence_sync 28/28, reusable_sync 23/23, robustness 58/58, image 203 of 226,
    create_context_ext 220 of 400, query_context 48, memory 10. chain14 reruns those groups with logs, on kit-f12
    and the system driver, before anything is called a driver gap.
- **CMA 600-frame check after the KDE restart (runs/n1219/chain14.txt): passes.** kwin had held ~393 MB of
  imported 1080p client buffers (found by the Pi session); its restart left 6 dma-bufs (33.4 MiB). CmaFree read
  123 MB at the start, because movable page cache sits in CMA and the kernel migrates it out on demand.
  - ffmpeg CLI 4K Main10, 600 frames (kit-va5, in-place TFU GetImage): rc=0, 46.3 s, 16 CAPTURE buffers. CmaFree
    fell to 3.5 MB, then read 315 MB after the run; the dma-buf count stayed at 6. No leak, and migration held up.
  - 4K Main10 vaGetImage, 60 frames each, 0 mismatches: kit-va5 C++ CPU detile 48.2 ms (the C version was 389 ms),
    in-place TFU 22.5 ms (kit-va5) and 17.1 ms (kit-va7). Both TFU numbers are slower and noisier than the
    10.3 ms of kit-va4 (max 42-62 ms). The desktop has been busier since the restart; see the next item.
  - kwin playback, kit-va7 4K NV12: 28.7 fps, render 15.85 ms per frame, against 59.6 fps / 8.28 ms before the
    restart. chain15 isolates it (kit-va vs kit-va7, 1080p, connector modes).
- **dEQP-EGL logs for the groups that were not Pass (chain14, surfaceless):** kit-f12 and the system driver match
  exactly (1523 Pass, 670 NotSupported, 1 Fail, 1 QualityWarning in the subset), so the stack changes no EGL result.
  - Most NotSupported cases need a window config ("No matching EGL config found": fence_sync 28, reusable_sync 23,
    robustness 58, image 190, create_context_ext 220, query_context 48, surfaceless_context 11). This lane's Wayland
    build of dEQP-EGL (scripts/build-eglwl.sh; it needs Debian wayland-protocols 1.44-1, sha256 3bbe8044...,
    unpacked privately on the M5) runs them under kwin.
  - Real EGL extension gaps, subject to that Wayland run: EGL_EXT_gl_colorspace_bt2020_linear/_pq/_hlg,
    _display_p3(_passthrough), _scrgb(_linear), EGL_EXT_surface_SMPTE2086_metadata, EGL_EXT_surface_CTA861_3_metadata,
    EGL_KHR_mutable_render_buffer. All of these are Mesa EGL platform code (per window system), not v3d.
  - memory: "OOM tests disabled" (a CTS flag). image 13: "Not Android platform". get_proc_address.core.gles
    QualityWarning: "Non-null value for unsupported function", which glvnd's dispatch stubs give and the EGL spec
    allows.
- **Pi queue rule (coordinator, 2026-12-19):** at most two of this lane's jobs on `~/claude-gpu.lock`; checks are
  chained into one script per lock hold under 19 minutes (chain11a.sh).
- **chain15, the kwin playback isolation (runs/n1219/chain15.txt): the slowdown is in kwin, not the VA driver.**
  kwin drives 1920x1080@60 (kscreen mode 6, AR30 scanout since the KDE restart; confirmed by the Pi session from
  the CRTC state). The run printed 2560x1440 because chain15 read the first line of the sysfs modes list, which is
  the monitor's EDID preferred mode, not the active one; chain15.sh now reads kscreen-doctor's active ("*") mode.
  - 4K Main10: kit-va7 renders 12.99 ms per frame (43.7 fps) and the old kit-va 12.91 ms (44.1 fps).
  - A 1080p clip on kit-va7 still costs 12.22 ms (53.5 fps).
  - So the per-frame cost stays flat whatever the clip size or VA build: a fixed compositing cost in kwin (the
    10-bit AR30 output is the suspect), not the VA driver. Passed to the perf lane and the Pi session.
- **dEQP-EGL on Wayland, first pass (eglwl1) is void:** egl-run.sh's `${WL:---deqp-surface-type=pbuffer}` gave
  deqp the socket path as an argument, so every case ended as "Crash" (moved to runs/eglwl-kit-f12-bad-argbug).
  Fixed with an `ST` variable; a two-case run under kwin passed 2/2. Budget kills (rc 124/137) are no longer
  recorded as crashes.
- **EGL colorspaces and HDR metadata (eglcs.patch, kit-f13; f13 build TESTS fail=0).**
  - Upstream Mesa has no EGL colour management: the core parses the SMPTE2086/CTA861 attributes but no platform
    exposes them. Vulkan WSI (`wsi_common_wayland.c`: colorspace_mapping, is_hdr_metadata_legal,
    wsi_wl_swapchain_update_colorspace) is the reference used.
  - New C++ units: `src/egl/main/eglcolorspace.cpp` (which colorspaces a display supports, which encode sRGB,
    the per-surface colour target) and `src/egl/drivers/dri2/wl_color.cpp` (wp_color_manager_v1).
  - Wayland mapping (EGL colorspace -> primaries / transfer function): BT2020_LINEAR -> bt2020 / ext_linear,
    BT2020_PQ -> bt2020 / st2084_pq, BT2020_HLG -> bt2020 / hlg, DISPLAY_P3 and _PASSTHROUGH -> display_p3 / srgb,
    DISPLAY_P3_LINEAR -> display_p3 / ext_linear, SCRGB -> srgb / ext_srgb, SCRGB_LINEAR -> windows_scrgb if the
    compositor offers it, else srgb / ext_linear. BT2020 and scRGB carry the SMPTE2086 mastering values and
    CTA861.3 MaxCLL/MaxFALL (unit change from EGL's 1/50000 steps). An extension is exposed only if the
    compositor advertises its primaries and transfer function (parametric creator), and the metadata extensions
    only with the parametric/mastering features.
  - Each eglSwapBuffers sends a new image description when the surface's target changed (perceptual intent).
    Metadata the compositor refuses is dropped and the description retried without it.
  - gbm/drm, surfaceless and device platforms: the colorspaces only choose the GL encoding (sRGB for SRGB_KHR and
    DISPLAY_P3, as dEQP's testFramebufferColorEncoding expects), and the metadata is stored and queryable. Those
    platforms have no compositor to send it to; a KMS client sets HDR_OUTPUT_METADATA itself.
  - C hooks: egldisplay.h 8 flags, eglapi.c 8 extension strings, eglsurface.c one call, egl_dri2.c one line,
    egl_dri2.h two pointers, egl_dri2.c pbuffer configs one line (eglcs-fix2), platform_drm/surfaceless/device one call each, platform_wayland.c registry bind,
    enable, per-swap update, destroy (about 15 lines), meson.
  - chain16 checks it: the probes/eglcs.cpp probe on surfaceless and under kwin with WAYLAND_DEBUG (whether each
    description reaches `ready`), and dEQP wide_color/hdr_metadata on both platforms.
- **EGL_KHR_mutable_render_buffer: not implementable here.** Single-buffered rendering to a window means drawing
  into the buffer the compositor is showing. Wayland forbids that: once a wl_buffer is attached and committed,
  the client may not write it until the compositor sends `release`. gbm surfaces have no front-buffer mode
  either (gbm_surface_lock_front_buffer hands the buffer to KMS). Only Android (gralloc shared buffers) supports
  it, which is why Mesa implements it only for platform_android.

### ES/EGL gaps left after pi5-gl46 (2026-12-19), read against the specs
- **EXT_shader_clock / ARB_shader_clock: emulated (clock.patch, kit-f12).** ARB_shader_clock.txt: "Time
  monotonically increments as the processor executes instructions"; "The units of time are not defined and need not
  be constant"; it is not uniform across a work group or a draw, only "across a single sub-group ... (where
  sub-group is implementation dependent and may be just one invocation)". The V3D 7.1 QPU has no readable time or
  cycle source: there is no clock signal or waddr in `qpu_instr.h`, and none in `v3d_packet.xml`. The hub
  timestamp and perf counters are MMIO registers that the TMU cannot read.
  - `src/gallium/drivers/v3d/shader_clock.cpp` (new C++ unit; hooks: 3 lines in `v3d_program.c`, 2 in
    `v3d_screen.c`, 1 in meson) lowers `nir_intrinsic_shader_clock` to a per-invocation counter that each read
    advances by one, so reads strictly increase in program order.
  - In fragment and compute shaders (16-lane subgroups exposed) the active lanes take the subgroup maximum before
    the increment, so every active lane reads the same value even after divergence. Other stages use a
    one-invocation sub-group, as the spec allows.
  - A per-submit uniform seed was dropped: nothing in the spec asks for it, and it would add a new uniform type to
    the compiler's C code.
  - pipe cap `shader_clock` (V3D 7.1 only) exposes GL_ARB_shader_clock and GL_EXT_shader_clock in GL, and
    GL_EXT_shader_clock in ES 3.1+. The GL lane should know that the GL extensions come with it (through the
    coordinator).
  - **GPU check, runs/n1219/chain13.txt (probes/clock.cpp):** the system driver does not expose it. On kit-f12:
    compute 256/256 invocations strictly increasing and 256/256 subgroup-equal; fragment 4096/4096 and 4096/4096
    (span 5 everywhere, because the divergent lanes join at the subgroup maximum); vertex 4096/4096 increasing,
    span 2..5 per invocation. RESULT clock fail=0.
  - **Not a timer: the values count clock reads, not cycles or time.** Do not use them to profile; the difference
    between two reads is the number of reads between them plus one. Use GL_TIME_ELAPSED queries or the
    `gpu_stats` runtimes for timing. If a QPU-readable time source turns up (the hw lane has not found one), the
    lowering should read it instead.
- **EXT_shader_realtime_clock: impossible on this GPU.** The GLSL spec wants "a real-time clock that is globally
  coherent" across "all invocations on the GPU". With no shader-readable time source, the only GPU-coherent values
  a shader can produce are memory counters (atomics). Those count calls, not time: two calls one second apart and
  two calls one cycle apart give the same difference. A submit-time uniform is constant for the whole draw. So
  neither gives real time, and the extension stays off.
- **Conservative raster: vendor-only in GL and ES.** The only GL/ES extensions are NV_conservative_raster(_pre_snap,
  _dilate, _underestimation) and INTEL_conservative_rasterization. They fall under the vendor exclusion, and v3d has
  no hardware mode. An emulation would add a geometry stage to every draw: each triangle is expanded by half a
  pixel diagonal per edge, and the fragment shader tests a flat bounding box, as in GPU Gems 2 ch. 42. That costs the
  GS bin/render overhead plus 4 flat varyings and a compare in the FS for every fragment. For Vulkan,
  VK_EXT_conservative_rasterization belongs to v3dv, not this lane.
- **EXT_protected_textures:** there is no secure memory or protected-content mode on V3D, so there is nothing to
  protect with. Vendor extensions (NV/AMD/INTEL/QCOM/ARM) stay out.
- **EXT_YUV_target: native NV12 (yuvtarget.patch, on top of perf 0003; kit-f17, see the chain16-18 entry).** The hw lane found the
  TMU's YCbCr formats unusable (type 39 returns zeros, type 40 reads only the base pointer), so sampling stays on
  the state tracker's per-plane views (R8 luma, RG8 chroma). New C++ unit `src/gallium/drivers/v3d/yuv_target.cpp`:
  - The luma plane is render target 0, rendered as R8 straight into the image.
  - Render target 1 is a full-resolution RG8 shadow of the chroma plane. The compiler writes the YUV output's
    .yz to it (fs key `command_yuv`); clear colours and the colour mask are swizzled to match.
  - The shadow is loaded from the chroma plane (nearest upsample) before the first draw of a binding, unless a full
    clear covers it or glInvalidateFramebuffer discarded the attachment. After a sync point it reloads, because
    another process may have written the image.
  - One linear-filtered blit resolves it into the half-resolution chroma plane: each texel samples the centre of
    its 2x2 block, which gives the exact average. It runs at the next flush, or before the next draw elsewhere or
    a compute dispatch (which may sample the image).
  - NV12 reports RENDER_TARGET only (the RT|SV query used for the extension also passes). So the DRI frontend
    imports it natively and the EGLImage path samples it by planes. The luma plane keeps the NV12 format the state
    tracker checks; the chroma plane imports as RG8.
  - SAND128 imports are now native NV12 too. Sampling still uses the TFU/SAND detile (the TFU, SAND-blit and
    shadow paths read the luma plane as R8). The TLB cannot write SAND, so rendering into a SAND image drops the
    colour buffer with a warning.
  - C hooks (1-6 lines each): v3d_screen.c (format query), v3d_resource.c (import format, cpp, destroy,
    accessor, shadow blit format), v3dx_state.c (framebuffer, shadow template), v3dx_draw.c (draw, clear, clear
    colour, compute), v3dx_emit.c (mask), v3d_context.c (flush, destroy, invalidate), v3d_program.c (key), v3d_screen.c (split-planar-samplers cap),
    src/mesa/main/clear.c (2 lines, core: glClear on YUV formats), v3d_blit.c and
    v3dx_tfu.c (format), v3d_compiler.h and nir_to_vir.c (RT1 = .yz), v3d_context.h/v3d_resource.h (fields).
  - Superseded for the no-depth case by per-plane rendering (yuvplanes.patch, see the chain16-18 entry).
  - perf 0003 rebased onto this stack. One conflict in v3d_fence.c: the server-sync epoch bump is kept ahead of
    the sem.patch syncobj path.
  - probes/yuvt.cpp checks every texel against a CPU model (sample, render, partial, clear, readback without
    flush, flush between partial draws, CPU write then partial draw) and times 1080p rendering against RGBA8/R8.

### 2026-12-19: chain16-18 (EGL colorspaces, EXT_YUV_target fixes; kits f13-f17)
- **chain16 (kit-f13), EGL colorspaces:**
  - dEQP-EGL wide_color + hdr_metadata (52 cases): Wayland under kwin 30 Pass / 22 NotSupported / 0 Fail
    (smpte2086 and cta861_3 Pass). Surfaceless 22 Pass / 26 NS / 4 Fail. The system driver 6 Pass / 46 NS.
  - probes/eglcs.cpp surfaceless: bt2020 linear/pq/hlg, scrgb, scrgb_linear, p3_linear, p3_passthrough and linear
    PASS (MaxCLL reads back 800 on the HDR surfaces). srgb and display_p3 FAIL: they rendered linear.
  - Cause, an upstream bug: `dri2_add_pbuffer_configs_for_visuals` matches only linear visuals, so surfaceless has
    no sRGB pbuffer configs. `dri2_get_dri_config` then fell back to the linear config without telling anyone.
    Fix (eglcs-fix2, in eglcs.patch): an sRGB driver config maps to the visual of its linear format
    (util_format_linear), and the fallback is gone (no sRGB config means EGL_BAD_MATCH). That is one more line in
    egl_dri2.c.
  - Wayland trace: the parametric creator gets set_primaries_named(bt2020), set_tf_named(ext_linear), MaxCLL 800,
    MaxFALL 400, the mastering primaries and luminance. kwin answers `ready` and set_image_description follows.
  - The Wayland probe hung on its first swap: a surface with no role gets no frame callbacks. It now sets
    eglSwapInterval(0) and line-buffers stdout.
- **chain17 (kit-f14 = yuvtarget, kit-f15 = the same stack without it):**
  - yuvt f14: FBO complete, render, partial, readback through the image, flush, CPU-then-partial and the second
    context's image check PASS. Sampling the chroma read 0 everywhere, so sample, clear, readback and the other
    context's flush/fence checks FAILED. vaegl 4K NV12 on f14 also sampled wrong (centre 42,0,0 against f15's
    18,15,136).
  - Cause 1: once NV12 is a supported format, the state tracker makes no chroma view for it unless the driver
    sets `needs_split_planar_samplers` (freedreno sets it too). f16 sets the cap.
  - Cause 2, a core Mesa bug: `color_buffer_writes_enabled` (main/clear.c) treats a YUV format as having no
    colour channels and drops glClear. Fixed with a 2-line hook that keeps the colour mask for YUV formats. That
    is the only core (non-driver) edit in yuvtarget.patch.
  - p030gl2 (P030 sampled by GL): the same PASS on f14 and f15 (BT.2020 limited range, mean error 1.09, max 14).
- **EXT_YUV_target cost, chain17 (ms per frame, one full-screen draw; f14 sampling bug does not affect render cost):**

  | path | 1080p | 4K |
  |---|---|---|
  | NV12 target, no sync between frames | 5.16 | 21.20 |
  | NV12 target, glFlush every frame | 11.10 | 48.54 |
  | two passes (R8 luma + RG8 half chroma), no sync | 5.93 | 23.55 |
  | two passes, glFlush every frame | 6.33 | 25.17 |
  | RGBA8 (reference) | 4.71 | 18.80 |
  | RGBA8, glFlush every frame | 6.25 | 22.18 |

  The shadow costs 4.1 MB at 1080p and 16.6 MB at 4K. Without sync points the native path is faster than two
  passes. With a flush every frame it costs almost twice as much: after a sync point the shadow reloads from the
  plane (a full-resolution read and write) before the draw, and resolves after it. f16 skips the reload when the
  app invalidates the attachment (glInvalidateFramebuffer, the usual pattern for a decoder or compositor that
  redraws the whole frame). The probe has invalidate variants; chain18 measures them.
- **f17 = f16 + eglcs-fix2** (build rc=0, TESTS fail=0; eglcs.patch sha256 3a6a0fd7..., yuvtarget.patch
  b96edbce...).
- **chain18 (kit-f17), surfaceless and GBM only (2026-12-19 11:44, no V3D reset):**
  - yuvt: all 13 checks PASS: sampling, FBO, render, partial, clear, readback without flush, readback through the
    image, flush between partial draws, CPU write then partial draw, and the second context sampling the plane
    after the first context's glFlush, after a fence (twice) and through an EGLImage. So the shadow resolves at
    flush, fence and export as the coordinator asked (check 1).
  - eglcs surfaceless: 10/10 PASS. srgb and display_p3 now encode sRGB (0.737 for 0.5 linear). The HDR surfaces
    read MaxCLL 800 back.
  - dEQP-EGL wide_color + hdr_metadata surfaceless: 22 Pass, 30 NotSupported, 0 Fail. The 4 pbuffer 8888/888
    srgb/p3 failures of f13 pass. NotSupported: window cases (surfaceless has no windows), the hdr_metadata cases
    (window only), and fp16/1010102 sRGB pbuffers (no such sRGB format).
  - vaegl 4K NV12 (decode -> dma-buf -> EGL external): f17 and f15 identical (bad=0, centre 18,15,136, mean_abs
    1.16), so the NV12 import change does not alter sampling. gl_only 61.6 vs 61.2 fps.
  - p030gl2 (P030 by GL): PASS on f15 and f17, the same error (mean 1.09, max 14).
  - vaegl 4K P030 on f17: "Failed to allocate device memory for BO" and a core dump, while f15 just before it
    passed. chain19 (f17, f15, f17): f17 passed, then f15 and f17 both failed the same way, with 240-300 MB
    CmaFree each time. So it is intermittent and not a kit regression, and not CMA (V3D BOs are shmem in one GPU
    address space). The V3D fdinfo then showed only plasmashell (51 MB), Xwayland (6 MB) and claude-pi's
    godot-clock3 (129 MB). chain20 runs it under strace (failing DRM ioctls, errno) and gdb (backtrace); a crash
    after a failed allocation is a bug here either way.
- **EXT_YUV_target cost with invalidate (chain18; ms per frame; coordinator check 2):**

  | path | 1080p | 4K |
  |---|---|---|
  | NV12 target, no sync | 5.17 | 21.12 |
  | NV12 target, glFlush every frame | 11.40 | 48.02 |
  | NV12 target, glInvalidateFramebuffer + glFlush every frame | 6.15 | 27.10 |
  | two passes, no sync | 5.91 | 23.24 |
  | two passes, glFlush every frame | 6.41 | 25.35 |
  | two passes, invalidate + glFlush every frame | 5.83 | 23.20 |
  | RGBA8, no sync / glFlush every frame | 4.71 / 5.49 | 18.80 / 22.43 |

  Without sync points the native target is 13% (1080p) and 9% (4K) faster than two passes. With invalidate and a
  flush every frame (the decoder/compositor pattern) it is 5% and 17% slower: the shadow is not reloaded, but
  the resolve blit still reads the 4.1/16.6 MB full-resolution shadow and writes the half plane. Without
  invalidate it is 1.8x/1.9x slower (reload and resolve). The extra memory traffic per synced frame is the
  shadow write by the draw plus the resolve read (8.3 MB at 1080p, 33 MB at 4K), and the reload read and write
  without invalidate (another 8.3/33 MB).
- **EXT_YUV_target rendered per plane (yuvplanes.patch; kit-f19 centre, kit-f20 box; builds rc=0, TESTS fail=0).**
  The coordinator: native NV12 must also win the invalidate + flush pattern, so the per-frame shadow resolve goes.
  - Without a depth/stencil buffer, every draw and clear on an NV12 target runs once per plane. The luma pass
    renders the luma plane as R8 at full size in its own job. The chroma pass binds the chroma plane as RG8 at
    half size (viewport and scissor halved) in its own job, and the compiler writes the YUV output's .yz to RT0
    (fs key `command_yuv_chroma`). Each job loads and stores its own plane, so a full clear or
    glInvalidateFramebuffer skips the load through v3d's normal path: no shadow, no load blit, no resolve.
  - The chroma pass counts no queries and writes no transform feedback (both suspended for it). The state is
    swapped and restored through set_framebuffer_state / set_viewport_states / set_scissor_states, so a blitter
    clear nested in it (scissored or masked clears) saves and restores correctly; while the chroma pass runs, the
    framebuffer hook keeps the bound NV12 target.
  - Box chroma (default, f20): the chroma job is 4x MSAA through the EXT_multisampled_render_to_texture path, and
    the tile store decimates 4->1. V3D's fixed 4x positions are one per quadrant of the chroma pixel (s0 top left,
    s1 top right, s2 bottom left, s3 bottom right), i.e. one per luma pixel of the 2x2 block. With sample-rate
    shading forced, the NIR pass `v3d_yuv_chroma.cpp` makes sample i shade luma pixel (2x + (i & 1), 2y + (i >> 1)):
    every smooth/noperspective input is interpolated at offset (+-0.25, +-0.25), and gl_FragCoord.xy becomes that
    pixel's centre. The resolve stores the exact 2x2 box average for any content (text and UI edges included).
    Coverage uses the hardware sample positions, so a geometric edge crossing a block can differ from the luma
    pass by one sample; interiors and even-aligned scissors are exact.
  - Centre chroma (`V3D_YUV_CHROMA=centre`, the f19 behaviour): one sample per chroma texel at the block centre.
    That is the average only for linear content. It is kept for the comparison measurement.
  - With a depth/stencil buffer the two planes can't share it at two sizes, so the full-resolution shadow path
    stays for that case (yuvt2 `depth` check).
  - C hooks: v3dx_draw.c ~80 lines (save/swap/restore and the two replay sites), v3dx_emit.c 2 lines (oversample
    on for the box pass), v3d_program.c 2 lines (key), vir.c 4 lines (pass call), nir_to_vir.c 1 line (RT0 .yz),
    v3d_compiler.h (key field), meson. The logic is in yuv_target.cpp and v3d_yuv_chroma.cpp.
- **chain18w** (the eglcs Wayland trace and dEQP on Wayland) runs as a user unit after chain19. It checks
  plasmashell and /run/command-kde/kde02 before taking the lock and again inside it.
- **GPU-reset rule (coordinator, 2026-12-19):** kwin aborts on any foreign V3D reset. Every chain now counts the
  "v3d ... Resetting GPU" kernel lines at its start and after each step, and stops if the count rises. egl-run.sh
  leaves out `robustness.reset_context.*` (hangs the GPU on purpose) unless SKIP is set. Those 52 cases run only in
  the coordinated reset slot: `chain-reset.sh` (gated on ~/claude-standards/GO-RESET) and `chain-reset-queue.sh`
  (user unit claude-standards-reset; waits for ~/claude-vk14/RESET-SLOT-DONE and plasmashell, then writes
  ~/claude-standards/RESET-SLOT-DONE and deletes GO-RESET).
- **Hardware tessellation stacked (kit-f18):** the hw lane's hw-tess-delta.patch (claude/pi5-hw d2b8243; dEQP-GLES31
  tess 437/437, KHR-GLES32 tess 259/259 on its own kit) applied after this stack as `hwtess.patch`. One conflict:
  both used dirty bit 47 (mv.patch's V3D_DIRTY_VIEW_INDEX, the hw lane's TCS/TES bits 47-57); VIEW_INDEX moved to
  bit 58. The compute route stays as the fallback for draws the hardware refuses, so this lane's emulation fixes
  (tess, tespos, tessfix2-4) are kept; none conflicts. f18 build rc=0, TESTS fail=0. chain20 runs the 437 dEQP and
  261 KHR tess cases, the tess probes, yuvt and eglcs on kit-f18.

### 2026-12-19 morning: out-of-memory cleanup and the Khronos registry audit (M5; kits f21-f23)

- **P030 crash path, fixed by reading the code (oomclean.patch, f21 rc=0, TESTS fail=0).** `v3d_bo_alloc` already
  returned NULL after flushing its cache and retrying; several callers then used the NULL:
  - `v3d_cl_ensure_space` and `v3d_cl_ensure_space_with_branch` mapped it (`v3d_bo_map(NULL)` → SIGSEGV on the
    next packet). A CL that cannot grow now records into a CPU sink, so no caller writes through NULL, and marks
    the job `lost`. `v3d_job_submit` drops a lost job, logs it once and counts it in `cl_failures`, which the
    draw paths already test.
  - `alloc_tile_state`: the tile alloc and TSDA BOs were dereferenced at submit (`->offset`); now the job is
    dropped.
  - Spill and compute shared memory: a NULL BO went into a uniform relocation (address 0 → GPU fault or
    reset). The job is marked lost instead; a compute dispatch with a lost job is freed before SUBMIT_CSD.
  - Timestamp/time-elapsed query creation wrote `*map = 0` through NULL; it now returns no query, which Mesa
    reports as GL_OUT_OF_MEMORY.
  - Already safe: resource BOs (`v3d_resource_bo_alloc` false → resource_create NULL), occlusion queries, the
    command-GS record, and VA's `tfu_sand.cpp` (`ensure()` drops and returns false). vaegl DIEs with a message
    on every VA/EGL error.
  - The BO failure log now says which kind, how big and why (`Failed to allocate device memory for BO
    resource (32400 KiB): Cannot allocate memory`), which tells a CMA shortage from a size bug.
  Whatever the cause (CMA, a leak elsewhere, a size bug), the process gets an error and keeps running. Whose
  allocation failed and why waits on chain20's strace/gdb; chain21 then runs the same decode on kit-f23.
- **Fault injection to prove it (oomfault.patch):** `V3D_FAIL_BO=CL:3,tile_alloc:1` fails the n-th allocation of
  each named kind. Unset, it costs one cached check per allocation. chain21 runs esreg under 11 injected
  failures (CL, tile_alloc, TSDA, query, resource) and the P030 decode under 5. No run may die on a signal.
- **Registry audit.** Sources (R-0673, official Khronos GitHub, Apache-2.0):
  - OpenGL-Registry `xml/gl.xml` @ 6af574a1, sha256 b9ca2cfa5c676e90…
  - EGL-Registry `api/egl.xml` @ aa39a347, sha256 1cd33bcfd8fdfb53…
  - Both live in the M3 scratchpad only; `scripts/registry-audit.py` rebuilds the lists.
  The audit compared them with the kit's surfaceless list (runs/n1218 extlist, plus clock/eglcs/yuvtarget):
  - ES: 326 extensions name gles2, 158 present, 168 missing (`audit/es-registry-missing.txt`).
  - EGL: 168 in the registry, 56 present, 112 missing (`audit/egl-registry-missing.txt`).
- **Implemented now (esreg.patch + oomfault.patch):**
  - Built as f23 (rc=0, TESTS fail=0), with INTEL_blackhole_render and MESA_texture_const_bandwidth also in.
  - Then I found the GL lane already has both (claude/pi5-gl46 0007-small-extensions, 0011). I dropped them
    from esreg so the combined kit does not conflict. f24 is the stack as committed.
  - chain21 checks f23 on the GPU, so it also tests my version of the blackhole: draws, clears and compute
    dropped, internal blits kept. The GL lane's version has the same intent, with `noop_bypass` for internal
    work.
  - **EXT_shader_texture_lod:** GLSL ES 1.00 `texture2DLodEXT`, `texture2DProjLodEXT`, `textureCubeLodEXT`,
    `texture2DGradEXT`, `texture2DProjGradEXT`, `textureCubeGradEXT` (compiler, C++).
  - **EXT_shader_non_constant_global_initializers:** with the extension enabled, plain globals take any
    initializer. Const and uniform initializers stay constant. Without `#extension`, ES still rejects them.
  - **EXT_multiview_timer_query:** Mesa never refused timer queries with a multiview framebuffer, so only the
    string was missing. esreg times a 2-view draw.
  - **OES_fragment_precision_high:** highp in fragment shaders was always supported.
  - **OES_stencil1 / OES_stencil4:** allocated as 8-bit stencil. The GL may give more bits than asked for, and
    the renderbuffer reports the real size.
  - **EGL_IMG_context_priority** (oomfault.patch): the v3d uAPI has no priorities. Contexts report MEDIUM
    whatever is asked, which the extension allows. NV_context_priority_realtime stays off.
- **Gaps the GL lane's series already closes** (claude/pi5-gl46, 68 patches on the same base; it comes to the Pi
  through the combined kit, so this lane does not redo them):
  - OES_texture_float_linear (0053, cubes 0056) and EXT_texture_filter_minmax (0054).
  - EXT_window_rectangles (0017), NV_compute_shader_derivatives (0044), EXT_clip_cull_distance (0003).
  - KHR_texture_compression_astc_hdr and OES_texture_compression_astc (GPU decode, 0060-0067).
  - ARM_shader_framebuffer_fetch_depth_stencil (0066), NV_viewport_swizzle (0038), ATC (0046).
  - INTEL_blackhole_render (0007), MESA_texture_const_bandwidth (0011).
- **Missing EGL entries that were never measured:** the old extlist read only the surfaceless display. These
  are device or platform extensions Mesa enables elsewhere, and extlist2 (chain21) now dumps devices, GBM,
  Wayland and X11:
  - Device: EXT_device_drm, _drm_render_node, _query_name, _persistent_id, _type.
  - Wayland and X11: EXT_buffer_age, EXT/KHR_swap_buffers_with_damage, EXT_present_opaque,
    WL_bind_wayland_display, WL_create_wayland_buffer_from_image.
  - X11 only: KHR_image_pixmap, KHR_image, NOK_texture_from_pixmap.
- **Doable, next batches here** (GPU-side or core; none needs the CPU per R-0667):
  - **Small core ones:**
    - EXT_multisampled_compatibility (MULTISAMPLE / SAMPLE_ALPHA_TO_ONE enables in ES)
    - QCOM_alpha_test (the st's alpha-test lowering, with the ES2 one-variant rule relaxed)
    - QCOM_texture_lod_bias
    - QCOM_binning_control, QCOM_writeonly_rendering and QCOM_tiled_rendering (hints the spec lets the
      driver ignore)
    - NV_internalformat_sample_query, EXT_debug_marker (on KHR_debug groups)
    - EXT_framebuffer_blit_layers, EXT_texture_format_sRGB_override
    - String aliases of features already there: ARM_rgba8, IMG_read_format, NV_texture_border_clamp,
      NV_texture_npot_2D_mipmap, QCOM_shader_framebuffer_fetch_noncoherent.
  - **Larger:**
    - EXT_shader_pixel_local_storage(2): coherent framebuffer fetch on hidden render targets. The GL lane
      lists it as not doable; worth a second look given V3D's coherent fbfetch.
    - EXT_multiview_tessellation_geometry_shader and EXT_multiview_texture_multisample. mv.patch broadcasts
      views with its own GS, so a user GS or tessellation needs the layer written by the last stage.
    - EXT_separate_depth_stencil: the TLB stores depth and stencil separately.
    - The PVRTC and 3DC vendor formats by GPU decode, low priority.
    - Vendor aliases of ES 3 core (ANGLE_*, APPLE_*, NV_draw_instanced/instanced_arrays/framebuffer_blit/…)
      need dispatch entries only.
- **Not doable on this GPU** (the hardware lacks the unit and no faithful GPU emulation exists):
  - conservative raster, fragment shading rate, mesh shaders, sparse textures, protected content
    (EXT_protected_*)
  - programmable sample locations, raster_multisample / post_depth_coverage
  - NV_fragment_shader_barycentric, NV_path_rendering, the QCOM foveation, motion-estimation and
    frame-extrapolation units
  - EGLStreams/EGLOutput (KHR_stream*, NV_stream*, EXT_output_*, EXT_device_openwf)
  - other vendors' program/shader binary formats, Win32/Android/QNX/Tizen platform extensions
  - EGL_KHR_mutable_render_buffer: Android front-buffer only, as found earlier.
- **R-0663 this round:** the only plain C added outside the yuv hooks is hook-sized:
  - `v3d_cl.c` 27 lines (`v3d_cl_lost`, which must stay C: `v3d_cl.h` does implicit `void *` conversions and
    does not compile as C++, and f22 failed on exactly that)
  - `v3d_job.c` 10, `v3dx_draw.c` 5 (the compute drop)
  - `fbobject.c` 6 and the extension table rows
  The logic is C++: the compiler parts (`builtin_functions.cpp`, `ast_to_hir.cpp`) and `v3d_fault.cpp`.
  eglcs.patch's C edits are 2-11 line calls into `eglcolorspace.cpp` / `wl_color.cpp`.

### 2026-12-19 late morning: graph caps, IMG_context_priority handed back, esext3 (kits f24-f27)

- **Graph caps (R-0681/R-0683).**
  - caps/caps-f17.graph uses the approved format: one machine line, api=vulkan, and gles_ tokens
    (compute, float16, yuv_target_nv12, yuv_sample_nv12, yuv_sample_p030, hdr_metadata).
  - It has no fail lines: those are only for a pass that qualified and then broke.
  - Colour-space tokens go on the machine line only after a pass on a window surface on the real display.
    Surfaceless results stay in the JSON.
  - caps/video_out_jobs.graph is the graph owners' video_out job (two_pass, yuv_target).
  - From caps-f26 on, the key's device name is "V3D 7.1.10.2", as the driver reports it.
  - Sample lines need three or more runs per impl, so chain21 ends with three yuvt2 timing runs.
- **IMG_context_priority is now the perf lane's job.** The perf lane's Mesa 0006 has it, backed by real kernel priorities on r28.
  - It was removed from oomfault.patch (sha256 3f24d64f...); V3D_FAIL_BO stays.
  - kit-f26 = the committed stack: rc=0, TESTS fail=0.
- **esext3.patch (sha256 1cff4958..., kit-f27: rc=0, TESTS fail=0; GPU check queued).**
  - QCOM_alpha_test (ES2+): glAlphaFuncQCOM aliases AlphaFunc. The state tracker's NIR alpha-test lowering runs
    it on the GPU.
  - EXT_multisampled_compatibility (ES 3.0): MULTISAMPLE and SAMPLE_ALPHA_TO_ONE enables and gets. v3d
    lowers alpha-to-one in its compiler.
  - EXT_debug_marker (GL, ES1, ES2): a new C++ unit, main/debug_marker.cpp. Markers go to
    pipe->emit_string_marker when the driver has it. v3d has none, so on V3D only call-intercepting tools
    (apitrace and the like) see them.
  - Upstream C hooks: extensions_table.h, enable.c, get_hash_params.py, get.c (two extras), gl_API.xml,
    static_data.py, src/mesa/meson.build.
  - Probe: probes/esext3.cpp.
    - Per-pixel alpha test with 4 functions plus state readback, on ES3.2 and ES2.
    - 4x MSAA: partial coverage only with MULTISAMPLE on; alpha 0.25 resolves to 255 with alpha-to-one.
    - Marker calls raise no errors.
  - Run: scripts/esext3-queue.sh opens a konsole in the live KDE session (R-0684). It reads XDG_RUNTIME_DIR
    (/run/command-kde), WAYLAND_DISPLAY and the D-Bus address from plasmashell's environment. Output goes to
    runs/n1219/esext3.txt.

- **srgbov.patch: EXT_texture_format_sRGB_override (ES 3.0; kit-f28: rc=0, TESTS fail=0; GPU check queued).**
  - The TEXTURE_FORMAT_SRGB_OVERRIDE_EXT texture parameter (GL_SRGB or GL_NONE; anything else is INVALID_ENUM).
  - When it is GL_SRGB, the state tracker builds the sampler view with the format's sRGB twin
    (util_format_srgb), so the TMU does the decode. Formats with no sRGB twin are left as they are.
    SKIP_DECODE still wins.
  - Gated on EXT_texture_sRGB_decode.
  - Upstream C hooks: extensions_table.h, mtypes.h (one field), texparam.c, st_sampler_view.c.
  - Probe: probes/srgbov.cpp. RGBA8, RG8 and R8 at 128 must read 128 with the override off, 55 with it on,
    128 with skip-decode, and 128 again once it is off. It also checks the query and the bad-value error.
    It runs in the esext3 konsole job.

### 2026-12-19 midday: chain20 results (kit-f20 = f17 + hwtess + yuvplanes), yuvplanes dropped (kit-f29)

- The broad tessellation lists (dEQP-GLES31 437, KHR-GLES31 261) were held under R-0642.
- **Tess probes on kit-f20 (hw tessellation).** tesscount zero=0 rows=96. memobj fail=0. msinterp: all modes cond_fail=0.
- **yuvt2, box chroma (yuvplanes default): fail=1.**
  - "readback" fails: sampling the image in the same context right after rendering, with no flush.
  - 32768 chroma texels are off by about 5 codes (for example 9,32 where 14,38 is expected). Luma is right.
  - The image is right once glFinish has run (readback-image PASS). Every other check passes, depth included.
- **yuvt2, centre chroma (V3D_YUV_CHROMA=centre): fail=0.**
- **Timings, ms per frame.** f17 = the shadow model, yuvtarget.patch alone.

  | path | 1080p box | 1080p centre | 1080p f17 shadow | 4K box | 4K centre | 4K f17 shadow |
  |---|---|---|---|---|---|---|
  | yuv-target | 10.51 | 10.21 | 5.17 | 47.03 | 40.75 | 21.12 |
  | +flush | 10.66 | 10.11 | 11.40 | 51.37 | 42.07 | 48.02 |
  | +invalidate+flush | 9.08 | 6.43 | 6.15 | 37.12 | 24.11 | 27.10 |
  | two-pass R8+RG8 | 5.87 | 5.91 | 5.91 | 24.12 | 23.68 | 23.24 |
  | rgba8 (reference) | 4.73 | 4.73 | 4.71 | 19.03 | 19.07 | 18.80 |

  - Conditions match: rgba8 is the same as on f17.
  - The per-plane model costs about 2x without a flush. Only centre mode with invalidate+flush is close to the shadow model.
- **Decision: yuvplanes.patch leaves the series.** It is buggy in box mode and slower than the shadow model.
  - kit-f29 = the stack without it: build rc=0, TESTS fail=0.
  - chain21 and the esext3 job now run on kit-f29.
  - EXT_YUV_target stays on the shadow model (yuvt 13/13 on f17).
- **eglcs surfaceless kit-f20: 10/10.**
- **P030 allocation failure (kit-f17, before oomclean).**
  - strace: 1697 failed ioctls, all expected: 1158 ETIME (V3D_WAIT_BO polling), 531 EAGAIN, 5 EINVAL. That run passed (bad=0).
  - Under gdb, run 2 hit "Failed to allocate device memory for BO" with CmaFree at 11.6 MB.
  - So the failure is CMA exhaustion. On f17 it crashes; oomclean's job-drop path handles it. chain21 tests that
    with V3D_FAIL_BO and real P030.
- **chain22, queued after esext3: real P030 import and SAND scanout on the live kwin 6.6.2-1.2 (KWIN_USE_OVERLAYS=1).**
  - vaplane3 windows through command-kde-run, kit-va7.
  - Direct P030 SAND and NV12 SAND, plus the TFU routes for contrast.
  - Records fps, scanout tranches and V3D busy.

- **esext4.patch (kit-f30 = f29 + esext4: rc=0, TESTS fail=0; GPU check queued in the esext3 job).**
  - NV_explicit_attrib_location (ES2): layout(location) on GLSL ES 1.00 attributes. It reuses ARB_explicit_attrib_location's path.
  - NV_shadow_samplers_cube (ES2): samplerCubeShadow and shadowCubeNV() in ES 1.00. The TMU does the compare.
  - NV_texture_npot_2D_mipmap (ES2): gated on ARB_texture_non_power_of_two.
  - OES_compressed_ETC1_RGB8_sub_texture (ES1/ES2): Mesa already accepts ETC1 sub-image updates; the extension
    makes that official.
  - All upstream C/C++ hooks: extensions_table.h, glsl_parser_extras.cpp/.h, glsl_lexer.ll, builtin_functions.cpp.
  - Probe: probes/esext4.cpp, on an ES2 context with ES 1.00 shaders. It checks the attribute at location 3 draws, a
    shadow cube compare on 2 faces at 2 refs, a 6x6 mip chain sampling its 1x1 level, and an ETC1 block replaced by
    sub-image.

### 2026-12-19: R-0687 final bundle run; queued GPU work withdrawn

- FINAL_SERIES at 3f46b94 (25 Mesa + 2 libva patches, kit-f30) is in the Pi bundle. FINAL_TESTS lists the test commands;
  the 52 GPU-reset cases are listed apart.
- Withdrawn before they started, as the run owner asked:
  - chain21 (kit-f29: esreg, the fault sweep, P030 with faults, extlist, timing samples)
  - the esext3 job (esext3, srgbov and esext4 probes)
  - chain22 (P030 and SAND scanout on kwin 1.2)
  - the reset slot (closed with RESET-SLOT-DONE, nothing run)
- So oomclean, esreg, oomfault, esext3, srgbov and esext4 have shim-test results only from this lane. Their GPU
  checks are in the bundle run (FINAL_TESTS sections A-D).
- caps-f29/f30 wait for GPU results: make-caps.py takes the bundle run's outputs.

### 2026-12-19 afternoon: device-free batches during the R-0687 full run (M5 only, nothing on the Pi)

- **esext5.patch (kit-f31 = f30 + esext5: rc=0, TESTS fail=0).**
  - NV_copy_buffer, NV_framebuffer_blit, NV_framebuffer_multisample, NV_instanced_arrays: NV entry points aliased to
    the core functions (ES2 apps written for NVIDIA ES drivers call these names).
  - NV_non_square_matrices: mat2x3 ... mat4x3 in GLSL ES 1.00, plus glUniformMatrix{2x3,3x2,2x4,4x2,3x4,4x3}fvNV.
    matrixCompMult already covers the non-square types.
  - Hooks: extensions_table.h, gl_API.xml, glsl_parser_extras.cpp/.h, glsl_lexer.ll.
- **Probes**, syntax-checked on the M5 against Mesa's Khronos headers.
  - probes/esext5.cpp: a copy of 32 bytes at offsets, a 4x renderbuffer resolved by BlitFramebufferNV, 4 instances
    placed through the divisor, and non-square matrix maths with known results.
  - probes/esext4.cpp.
- **scripts/postrun.sh** queues the held GPU checks once the full run is over:
  - stages the kit and builds esext4/esext5 on the Pi
  - the esext3 job (esext3, srgbov, esext4, esext5 and the final-series checks)
  - chain21 on the new kit
  - chain22 after the esext3 job
  It is not run yet.

### C code in this lane's patches (R-0663: new driver code is C++ or Rust)
New logic I write from now on goes in C++ units. Upstream C files get only the minimal call into them.
Counts are the lines each patch adds (from the patch files, 2026-12-19).
- **Whole new C file:** `src/gallium/drivers/v3d/cl_samplers.c` (cl.patch 84 lines, clfix.patch 3). It has
  moved to the OpenCL lane (claude/pi5-opencl) with the CL handover; that lane ports it.
- **Larger C blocks to move into C++ units** before the final conformance run:
  - mv.patch: `v3d_program.c` 139 lines (OVR_multiview broadcast GS), `v3dx_draw.c` 46,
    `u_simple_shaders.c` 48.
  - sem.patch: `v3d_fence.c` 97 (semaphore import/export).
  - memobj.patch: `v3d_resource.c` 88 (EXT_memory_object).
  - cl.patch: `v3d_screen.c` 55, `v3dx_draw.c` 40.
  - tfusync.patch: `v3dx_tfu.c` 35.
  - es.patch: `v3d_resource.c` 27, `v3dx_rcl.c` 27.
  - va/sand128.patch (libva-v4l2-request): `image.c` 81, `codec_hevc.c` 34.
- **New C++ units:** va/tfu.patch `src/tfu_sand.cpp` (the TFU detile, CPU fallback, write fences); `image.c` gets a
  7-line call. clock.patch `shader_clock.cpp` (EXT/ARB_shader_clock). eglcs.patch `eglcolorspace.cpp` and
  `wl_color.cpp`. yuvtarget.patch `yuv_target.cpp`. yuvplanes.patch `v3d_yuv_chroma.cpp` (compiler). oomfault.patch
  `v3d_fault.cpp`. esreg.patch's compiler parts are C++ files of Mesa's GLSL compiler.
- **Small C edits that stay as minimal hooks** (each 1-18 lines): esext2, snorm, clfix, tess, tessfix4
  (`v3d_context.c` 4), and the `vir.c` / `v3d_nir_lower_*` touches.
- Debug-only patches that never ship: scripts/ycbcrprobe.patch, scripts/debug-trace.patch.
- Downloads (R-0673): the Khronos gl.xml and egl.xml registries (Apache-2.0, official KhronosGroup GitHub; commits
  and checksums in the registry-audit entry above). Nothing else since the rule. The test clips are generated on the
  Pi with the distribution's ffmpeg/x265.

### OpenCL feature list (rusticl on v3d, compared with rusticl on radeonsi/iris)

| Feature | v3d now | Reason if missing |
|---|---|---|
| OpenCL 3.0 FULL_PROFILE, OpenCL C 3.0, SPIR-V/IL | yes | |
| images (2D, 3D writes, depth, unorm_int_2_101010) | yes | combined units, `cl_samplers.c` |
| read-write images | no | rusticl needs every format KERNEL_READ_AND_WRITE |
| cl_khr_image2d_from_buffer | no | V3D raster textures take their row stride from the width; a CL row pitch needs a copy |
| fp16 | yes | |
| fp64 | env `RUSTICL_FEATURES=fp64` (soft-fp64) | rusticl rule for soft-fp64 |
| int64 | yes | |
| int64 atomics | no | rusticl has no cl_khr_int64_*_atomics on any driver |
| subgroups (ballot, vote, arithmetic, shuffle, relative, clustered, rotate, extended types) | yes | |
| SVM (coarse/fine) | no | V3D has a 32-bit GPU VA and no fixed-address VM |
| generic address space, program-scope global ctors | no | hard-coded false in rusticl for every driver |
| device enqueue, pipes | no | rusticl implements neither |
| cl_khr_gl_sharing, cl_khr_device_uuid | yes (UUID same as v3dv) | |
| printf | yes (rusticl generic) | |

## Waiting

- Pi GPU: first reserved for the parent's comparison, then the /home split, now timed speed tests.
  Nothing has run on the Pi GPU from this lane except the earlier VA-API runs. Kits are copied to
  `~/claude-standards/incoming/` on the Pi.

## b1220 rebase onto the R-0687 bundle stack (2026-12-19)

Nine patches refused on the bundle stack (mv, sem, tess, clfix, memobj, tespos, tfusync, tessfix2, tessfix3). The series
was rebased on the M5 (src/b1219: base1219 = b4a7425 = Pi5-next + bundle 001-076; std1219 = 7180f88):
- mv: V3D_DIRTY_VIEW_INDEX at bit 58, tess bits 47-57 kept.
- sem: v3d_fence server_sync keeps the syncobj export / sync-file accumulate and perf 0003's external epoch bump.
- the others merged three-way without loss; clfix moved to the OpenCL lane by agreement; perf0003-rebased and hwtess
  left out because the bundle / hw lane carry them.
Build f33 (base + 24 patches): VERDICT rc=0, TESTS fail=0. Files in b1220/, order in FINAL_SERIES. Nothing ran on the
Pi (R-0687 hold). esext6 (NV_draw_instanced) added with probes/esext6.cpp; postrun.sh now defaults to kit f33 and
builds/runs esext6 after the full run.

## Device-free batches on std1219 (2026-12-19, M5 branch std-next)

- **blitlayers.patch: EXT_framebuffer_blit_layers (ES 3.0+, GL).** BlitFramebufferLayersEXT / BlitFramebufferLayerEXT
  live in the new C++ unit main/blit_layers.cpp. They run the ordinary BlitFramebuffer path once per layer, so
  validation, clipping, formats and filters are unchanged.
  - Layer selection: gl_context.BlitLayerSrc/Dst offsets. blit.c adds them to pipe_blit_info box.z just before
    each pipe->blit (one helper replacing 4 call sites).
  - Errors: layer counts differ -> INVALID_OPERATION; a layer < 0, past MAX_ARRAY_TEXTURE_LAYERS-1 or past the
    attachment's layer count -> INVALID_VALUE. Layers count inside a layered attachment (MaxNumLayers); a
    non-layered one has layer 0 only.
  - f34 failed to link: framebuffer.h has no extern "C" guard. Wrapped; fixed.
  - Probe: probes/esext7.cpp.
- **nvarray.patch: NV_texture_array + NV_shadow_samplers_array (ES 2.0).**
  - API: 2D array targets accepted in ES2 with the extension (teximage, texobj, fbobject FramebufferTextureLayer,
    genmipmap), UNPACK_SKIP_IMAGES/IMAGE_HEIGHT in PixelStorei.
  - Gets: TEXTURE_BINDING_2D_ARRAY and MAX_ARRAY_TEXTURE_LAYERS moved to a GL/GL_CORE/GLES2 get block.
  - Entry points: TexImage3DNV etc. are aliases with the OES parameter lists (padding included; f36 failed on
    a missing padding parameter).
  - GLSL ES 1.00: sampler2DArrayNV / sampler2DArrayShadowNV keywords, texture2DArrayNV (+bias in fragment
    shaders), texture2DArrayLodNV, shadow2DArrayNV, both samplers lowp by default.
  - Probe: probes/esext8.cpp.
- **fdfix.patch: v3d fd ownership** (the coordinator's kmsro dup() suspect). Two bugs, found by reading
  renderonly/kmsro/u_screen/v3d.
  - v3d_drm_screen_create dups the fd, then u_pipe_screen_lookup_or_create. On a cache hit (same file
    description: a GBM device plus an EGL display on it, or several displays) the cached screen keeps its own
    fd and the dup leaked, one per round. Fix: close the dup when the returned screen does not own it.
  - kmsro passes ro->gpu_fd as the screen fd. v3d_screen_destroy called ro->destroy (closes it) and then
    close(screen->fd) on the same number, which in a threaded compositor can close another thread's fresh fd.
    Fix: skip the second close when ro owns the fd.
  - Not fixed: kmsro's loop leaks the ro struct when a driver's create fails (the fd was already closed by v3d).
    It is a small allocation, not an fd.
  - Upstream C hooks: v3d_drm_winsys.c 8 lines, v3d_screen.c 5 lines. Check: probes/fdleak.cpp in chain22
    (40 GBM+EGL rounds on the render node and the KMS card; fd counts and EBADF closes under strace, against
    kit-f33 for contrast).
  - The 1080p buffer growth (2->4->5) is a buffer count, not fds. These fixes do not explain it.
- **P030/SAND not scanned out (4K vaplane2 zero_copy=0).** Read device-free against kwin master
  (KDE/kwin 30b050e) and libva-v4l2-request cfe6c2a. Two kwin-side causes:
  - kwin's FormatInfo table (src/core/drm_formats.cpp) has NV12 and P010 but no P030. DrmPlane::updateProperties
    skips IN_FORMATS entries without a FormatInfo, so P030 is never in a plane's format map.
  - FormatModifierMap::containsFormat is an exact match. The VA driver exports SAND buffers with
    DRM_FORMAT_MOD_BROADCOM_SAND128_COL_HEIGHT(column height), which the kernel needs. vc4 lists the base
    SAND128 in IN_FORMATS and checks the parameter itself. So NV12 SAND fails kwin's check as well.
  - Fix: kwin/0007-p030-sand-modifier.patch adds P030 to FormatInfo and matches parameterised Broadcom
    modifiers to their base. It is for the kwin build owner; not compiled here.
  - Superseded for the Pi: the upscaling session reports kwin 6.6.2-1.2 already has both (its 0002 adds P030 in
    drm_format_helper.cpp, its 0004 adds modifierListAccepts() for SAND*_COL_HEIGHT). 0007 is kept only for a
    later kwin. zero_copy=0 has another cause (probably overlay/composite switching); their kwin_drm.debug run.
  - Check: probes/planefmt.cpp (read-only IN_FORMATS dump) plus the existing direct-p030/nv12 runs in chain22.
- **qtiler.patch: QCOM_binning_control, QCOM_writeonly_rendering, QCOM_tiled_rendering** (C++
  main/qcom_tiler.cpp).
  - binning: the hint is stored and gettable; V3D always bins, which the spec allows.
  - writeonly: forces depth/stencil, blend, logic op and multisample off (hooks in st_atom_depth.c,
    st_atom_blend.c, framebuffer.c), and Clear keeps only colour (st_cb_clear.c).
  - tiled: the spec's errors. Buffers missing from preserveMask are invalidated over the tile at Start/End, so
    V3D skips the TLB load/store.
  - Probe: probes/esext9.cpp.
  - f38 failed: _mesa_qcom_hint was not declared in hint.h (implicit declaration is an error). Fixed.
- **esext10.patch** (C++ main/es_queries.cpp for the new entry points):
  - QCOM_texture_lod_bias: TEXTURE_LOD_BIAS_QCOM (0x8C96) in Tex/GetTexParameter* and the sampler-object
    calls. The desktop LOD_BIAS enum stays invalid in ES.
  - QCOM_shader_framebuffer_fetch_noncoherent: enable/IsEnabled/Get of 0x96A2, FramebufferFetchBarrierQCOM.
    V3D's fetch is coherent, so the barrier does nothing (coherent results are valid for non-coherent use).
    Exposed only with EXT_shader_framebuffer_fetch.
  - NV_internalformat_sample_query (ES 3.0): GetInternalformatSampleivNV answers from the driver's sample-count
    list (the one GetInternalformativ uses). Scale factors 1 (no supersampling), every listed count conformant;
    an unlisted count -> INVALID_OPERATION.
  - String aliases of what Mesa does already: ARM_rgba8, IMG_read_format (BGRA readback), NV_texture_border_clamp.
  - f39 failed: extra_EXT_shader_framebuffer_fetch already existed in get.c. Fixed.
  - Probe: probes/esext10.cpp.
- **bocache.patch: v3d BO cache trim (1080p buffer growth, Mesa side).** v3d freed stale cached BOs (idle > 2 s)
  only when a release would overflow the 64 MB cache. A compositor that once needed 4-5 1080p targets (8 MB each)
  kept them in its cache for its whole life, under the cap. vc4 frees stale BOs on every release; v3d now does
  too (the walk stops at the first fresh BO, so it is cheap). 3-line hook in v3d_bufmgr.c.
  - Check: probes/bocache.cpp in chain22 (six 1080p renderbuffers deleted, a release after 3 s, DRM fdinfo
    drm-total-memory must drop by >= 40 MiB; kit-f33 for contrast).
- **kwin side of the growth:** kwin's Swapchain (src/swapchain.cpp, master dc6f3aa) allocates a slot whenever
  every slot is busy and never frees one. kwin/0008-swapchain-trim-idle-slots.patch frees one idle slot per
  acquire after 120 presents unused, down to 2. Written for the upscaling session's kwin build; not compiled.
- f40 (b1220 1-24 + blitlayers, nvarray, fdfix, qtiler, esext10, bocache): VERDICT rc=0, TESTS fail=0.
  postrun.sh now stages kit-f40 by default and builds esext9, esext10 and bocache.
- **esext11.patch: vendor aliases of ES3 core.** ANGLE_framebuffer_blit, ANGLE_framebuffer_multisample,
  ANGLE_instanced_arrays (entry-point aliases of the core/NV functions), ANGLE_texture_usage (TEXTURE_USAGE_ANGLE
  stored per texture; a hint, every V3D texture can be a render target), APPLE_framebuffer_multisample
  (RenderbufferStorageMultisampleAPPLE alias; ResolveMultisampleFramebufferAPPLE in es_queries.cpp: the read
  buffer must be multisampled, draw single-sampled, same size; resolves through the blit path, limited to the
  scissor box when scissoring). ANGLE_depth_texture left out: its no-pixel-data rule is not implemented.
  f41 (f40 + esext11): VERDICT rc=0, TESTS fail=0. Probe: probes/esext11.cpp. postrun default is now kit-f41.
- **mvms.patch: EXT_multiview_texture_multisample (ES 3.1+).** FramebufferTextureMultiviewOVR accepts
  TEXTURE_2D_MULTISAMPLE_ARRAY (level 0, else INVALID_VALUE); mv.patch's views-as-layers path renders it unchanged.
  6-line hook in fbobject.c. f42 (f41 + mvms): VERDICT rc=0, TESTS fail=0. Probe: probes/esext12.cpp. postrun
  default kit-f42.
- **Left, larger:** EXT_multiview_tessellation_geometry_shader (a user-GS variant writing gl_Layer from the view,
  and the broadcast GS built from the TES outputs; this tree's tessellation path needs GPU iteration),
  EXT_separate_depth_stencil (Gallium has one zsbuf: needs a driver shadow), PLS (drafted, see next), PLS2,
  PVRTC/3DC. The EGL device/platform entries need measuring (extlist2 in chain21) before any work.
- **pls.patch: EXT_shader_pixel_local_storage on v3d (C++ v3d_pls.cpp; f43 = f42 + pls: VERDICT rc=0, TESTS fail=0).**
  - Storage: a hidden RGBA32UI render target in colour slot 1 (the spec allows PLS only single-sampled with
    colour attachment 0 alone, so slot 1 is free). Inside a job it lives in the TLB; between jobs it is stored and
    loaded like any colour buffer, so PLS survives job splits (the probe flushes between passes on purpose).
  - Shader: as panfrost, PLS variables become one load at the start and one store at the end
    (nir_lower_io_vars_to_temporaries). The load is one coherent TLB read of all four words
    (load_tlb_color_brcm); each variable is unpacked/packed with nir_format_unpack/pack_rgba for its layout
    format; the end writes all four words (unchanged words are written back as read).
  - Driver: before a PLS draw the target is bound by re-setting the framebuffer with slot 1 added (it stays
    until the state tracker sets a new framebuffer). Blending and colour masks never apply to it (hooks in
    v3dx_emit.c). Early-Z with discard is off for PLS shaders, as for framebuffer fetch.
  - Caps: shader_pixel_local_storage_size and _fast_size = 16 on V3D 7.1.
  - Limits: a colour write while PLS is on clobbers it (the spec makes PLS undefined then); a logic op would
    apply to the PLS target too; after glDisable the target stays bound (stored per job) until the framebuffer
    changes. PLS2 is not started.
  - Upstream C hooks: v3d_context.h (field, include), v3d_program.c (2 lines), v3dx_draw.c (7), v3dx_emit.c (4),
    v3d_context.c (1), v3d_screen.c (5), meson (1). Probe: probes/esext13.cpp.
- **sds.patch: EXT_separate_depth_stencil (written, not built yet: f44 waits for b1220).** Spec (Broadcom's)
  lets an implementation refuse a packed depth-stencil image on either side, so only depth-only + stencil-only
  pairs are taken (FRAMEBUFFER_UNSUPPORTED otherwise).
  - Gallium: pipe_framebuffer_state.sbuf (copied/compared/unreferenced in u_framebuffer.c), pipe cap
    separate_depth_stencil. The state tracker fills sbuf when the stencil attachment is another image.
  - Mesa core: fbobject.c completeness and do_validate_framebuffer accept the pair with the extension (also in
    desktop GL).
  - v3d: the job keys on sbuf, tracks it as written, loads/stores STENCIL from/to it (v3dx_rcl.c) and depth
    alone from zsbuf; first-use clears and invalidation per image. STENCIL_INDEX8 is backed by Z24S8 on v3d, so
    the stencil load/store is the D24S8-stencil-only path v3dv uses.
  - Probe probes/esext14.cpp: renderbuffers D24 + S8 and textures D32F + S8, with flushes between passes; packed
    D24S8 + S8 must be UNSUPPORTED.
- **semwait.patch (for the OpenCL lane's opaque-fd semaphores):** v3d_fence_server_sync first waits
  (DRM_SYNCOBJ_WAIT_FLAGS_WAIT_AVAILABLE) until a fence is attached to an imported syncobj, so a wait enqueued
  before the signal is submitted is no longer dropped. Probe: probes/semopq.c on claude/pi5-opencl (1280e38).
- **f44 (f43 + sds + semwait): VERDICT rc=0, TESTS fail=0** on the M5 (compile and host tests only).
- **mvts.patch: EXT_multiview_tessellation_geometry_shader (written; build f46).**
  - Multiview draws were already replayed per view with QUNIFORM_VIEW_INDEX (mv.patch). Now the last stage
    before rasterisation picks the layer:
    - an application GS gets a derived copy (v3d_multiview_stages.cpp) that stores gl_Layer = gl_ViewID_OVR before
      every stream-0 EmitVertex(). It is built from an unlowered clone kept for geometry shaders that do not write
      gl_Layer, cached in multiview_gs[0] and deleted with the GS;
    - tessellation without a GS gets the broadcast GS built from the TES outputs, with the TES primitive (points,
      isolines or triangles);
    - a GS that writes gl_Layer itself (driver layered clears) keeps its own path.
  - TCS, TES and GS read gl_ViewID_OVR as the same uniform the VS does.
  - Mesa: draw_validate stops refusing TCS/TES/GS with multiview when the extension is on; transform feedback is
    still refused. The GLSL directive implies OVR_multiview. The pipe cap is multiview_tess_gs (V3D 7.1).
  - Probe probes/esext15.cpp: 2 views into a 2D array with VS+GS, VS+TCS+TES and VS+TCS+TES+GS (view id read in
    GS, TES and TCS); each layer is read back; XFB + multiview must stay INVALID_OPERATION.
  - Open: the compute-emulated tessellation route (patches/) is assumed to honour a bound GS as it does today; the
    GPU run checks both tessellation routes.
- **vendortc.patch: IMG_texture_compression_pvrtc and AMD_compressed_3DC_texture by GPU decode (written; f46).**
  - Open source first. No GPU decoder for PVRTC exists in Mesa or Granite (its author skips PVRTC). The
    reference decoder is PVRTDecompress.cpp from the PowerVR SDK (Imagination, MIT,
    github.com/powervr-graphics/Native_SDK framework/PVRCore/texture/PVRTDecompress.cpp, sha256 74559c5a4b81...,
    LICENSE.md sha256 b1aea79afab5...). For 3DC the reference is AMD Compressonator (MIT): codec_ati2n.cpp
    (sha256 51ec45c67384...) gives the ATI2N channel order (Y block first, X second), and codec_dxtc_alpha.cpp
    (sha256 49596044f585...) gives the BC4 ramp rounding.
  - st_vendor_tc.cpp (C++): glCompressedTexImage2D with these tokens allocates an RGBA8 level and a compute shader
    (one per kind) decodes the words into a temporary RGBA8 image, which is GPU-copied into the level. The words
    come from client memory, or are GPU-copied out of a bound unpack buffer. The CPU never decodes.
  - The per-texel PVRTC shader logic is checked bit-exact against the SDK decoder by scripts/shim/pvrtc_shim.cpp:
    120/120 random cases at 2 and 4 bpp, sizes 2x8 to 128x32. All four shader variants pass glslangValidator.
  - The spec rules: PVRTC power-of-two dimensions; whole-image CompressedTexSubImage2D reload of the same format
    only; 3DC refuses sub-images. The formats are listed in COMPRESSED_TEXTURE_FORMATS. Contexts must be ES 3.1+,
    since the decode is a compute shader; Mesa gives ES 2.0 requests a 3.2 context.
  - Hooks in C: teximage.c (2 entry points and the sub-image path), texcompress.c (formats list), mtypes.h
    (gl_texture_image.VendorFormat), st_texcompress_compute.c (program ids, getter, 2D launch), st_extensions.c,
    extensions_table.h, consts_exts.h, meson.
  - Known differences: the level reports RGBA8 (TEXTURE_COMPRESSED false, INTERNAL_FORMAT RGBA), and TexSubImage2D
    on it is accepted. The 3DC channel order follows Compressonator's ATI2N and is unverified against real AMD ES
    assets.
  - Probe probes/esext16.cpp: every format at 32x16, 64x64, 8x8 and 4x4 through client memory, an unpack buffer
    and a cube face, compared texel for texel with the CPU reference; plus the formats list and the error cases.
  - f46 run 1 failed to link libgallium (DRI target): main/bufferobj.h has no extern "C" guard, so
    _mesa_delete_buffer_object was mangled. Fixed in the patch (0d59c8c58658, M5 commit 675d666); the OpenCL lane
    found the same failure on its re-export. f47 (f45 + vendortc + pvrtc2): VERDICT rc=0, TESTS fail=0.
- **pvrtc2.patch: IMG_texture_compression_pvrtc2 by GPU decode (f47 rc=0, TESTS fail=0).**
  - No open GPU or CPU decoder of PVRTC2 exists in Mesa, Granite, ARM's tools or the PowerVR SDK (its decompressor
    is PVRTC1 only). Written clean-room from the PVRTC chapter of the Khronos Data Format Specification
    (KhronosGroup/DataFormat pvrtc.txt, Khronos copyright, sha256
    83b6b6ff54d1de3d31de8985568af614d23dec678ecb639a273d248509dc0256), which is derived from Imagination's PVRTC
    user guide; tokens and sub-image rules from the registry's IMG_texture_compression_pvrtc2.txt.
  - Format as implemented: linear word order; edge samples clamp to the border word (not tiled); one opacity flag
    (bit 63); colour B's 3-bit alpha is padded with 1; the hard-transition flag of the top-left word of the
    2x2 window (bit 47) selects non-interpolated colours (those of the word holding the texel) or, in 4 bpp with
    M set, the local palette table (64 entries, parsed from the spec's table); 2 bpp with H uses non-interpolated
    colours and the unchanged PVRTC1 2 bpp modulation; punch-through gives transparent black.
  - Shim scripts/shim/pvrtc2_shim.cpp (logic in pvrtc2_ref.inc, mirroring the shader):
    A) 4 bpp vs RCompress (github.com/RubidiumLemur/RCompress, MIT, an independent spec implementation;
       pvrtc_decode.c sha256 b8a5e9cfac35..., pvrtc_internal.h d3f7fb1a88a2..., LICENSE eeba694af316...) with its
       hard-transition modes on: 80/80 bit-exact, with switches for RCompress's two deviations from the spec text
       (punch-through keeps the RGB blend; the local palette mixes in every column of row 0, the spec table only
       in column 0).
    B) 2 bpp, all words in 1 bpp modulation, vs RCompress: 70/70 bit-exact (switch: RCompress reads H from a
       4-texel-spaced word in 2 bpp).
    C) 2 bpp interpolated modulation vs the PowerVR SDK PVRTC1 decoder, all words sharing one colour word,
       border texels skipped (PVRTC1 wraps): 60/60 RGB bit-exact. RCompress's own interpolated 2 bpp is not
       PowerVR-exact (its README says so; its stored-value index differs), so it is not used there.
    All six decoder kinds pass glslangValidator; st_vendor_tc.cpp passes the -Wall syntax check.
  - Sub-images: the level's words are kept on the GPU (gl_texture_image.VendorWords, freed in
    st_FreeTextureImageBuffer). CompressedTexSubImage2D checks the spec's block alignment (x multiple of 4, 2 bpp 8;
    y of 4; size a block multiple unless it reaches the right/bottom edge), format and imageSize, GPU-copies the
    new block rows into the kept words (from client memory or an unpack buffer) and decodes the whole level
    again, since texels up to two blocks away depend on the new words.
  - Border != 0 gives INVALID_VALUE (ES 3.2 core rule); the ES2-era extension text says INVALID_OPERATION. The probe
    accepts either.
  - Probe probes/esext17.cpp: both formats at 32x16, 64x64, 13x9, 4x4, 8x4, 1x1, 100x52 and 16x16 through client
    memory, an unpack buffer and a cube face; seven sub-image rectangles (client and PBO, NPOT edge-reaching);
    six refused sub-image cases; imageSize and border errors.
  - New hooks in C: mtypes.h (VendorWords), st_cb_texture.c (free), st_texcompress_compute.c (2 program ids),
    st_extensions.c, extensions_table.h (ES 3.1 column), consts_exts.h.
- **pvrtcsrgb.patch: EXT_pvrtc_sRGB and TexStorage2D of PVRTC formats (f48 = f47 + pvrtcsrgb: VERDICT rc=0, TESTS fail=0).**
  - Spec: registry EXT_pvrtc_sRGB.txt (sha256 0c4dc007d227...). Tokens 0x8A54-0x8A57 (PVRTC1) and, with PVRTC2,
    0x93F0/0x93F1. The decoded bytes are the same; the level is allocated SRGB8_ALPHA8, so sampling linearises
    and filtering happens in linear space. When the level is not RGBA8 UNORM the copy is a blit with the
    destination viewed linear (raw bytes, no re-encoding).
  - The spec accepts the sRGB tokens in TexStorage2DEXT; ES 3 TexStorage2D takes sized compressed formats, so all
    PVRTC tokens are accepted there: immutable RGBA8/SRGB8_ALPHA8 levels marked with the token, filled by
    CompressedTexSubImage2D (PVRTC1 whole levels, PVRTC2 rectangles; a PVRTC2 level starts from zero words).
    3DC storage gives INVALID_ENUM, since 3DC has no sub-image path to fill it.
  - Hooks in C: texstorage.c (the two TexStorage2D entry points), extension row (ES 3.1 column), consts_exts.h,
    st_extensions.c.
  - Probes: esext16 (four sRGB PVRTC1 tokens decode, COLOR_ENCODING is SRGB, TexStorage + whole-level fill, NPOT
    storage refused, 3DC storage refused) and esext17 (two sRGB PVRTC2 tokens, the 2 bpp alignment rule on the sRGB
    token, TexStorage + rectangles over zero words).
- **EGL device/platform entries (measurement waits for the Pi after R-0687):** the source review of this Mesa
  finds every unmeasured entry present: EXT_device_drm, _drm_render_node, _query_name, _persistent_id, _type
  (egldevice.c); EXT_buffer_age (drm, x11, wayland); EXT/KHR_swap_buffers_with_damage (x11, wayland; the KHR
  name is appended with the EXT one); EXT_present_opaque and WL_create_wayland_buffer_from_image (wayland);
  WL_bind_wayland_display; KHR_image_pixmap (drm, x11); NOK_texture_from_pixmap (x11). Whether V3D gets each
  depends on run-time conditions (a DRM primary node for the device, dma-buf import for WL_bind), so extlist2 in
  chain21 decides; no earlier extlist2 output exists on the Pi.
- **PLS2** waits for the PLS GPU result (esext13): it reuses the hidden render target and its TLB path, so a
  flaw there would change the PLS2 design.
- **Designs for the remaining larger items (not started; each needs GPU iteration, so after the PLS result):**
  - EXT_shader_pixel_local_storage2 (spec read from the Khronos registry): PLS and colour outputs no longer
    alias and may be written together; any colour attachments; per-FBO size (FramebufferPixelLocalStorageSizeEXT,
    completeness INSUFFICIENT_SHADER_COMBINED_LOCAL_STORAGE); ClearPixelLocalStorageuiEXT. With the hidden RT
    the no-alias rule already holds. Needed: the PLS slot must move to a fixed last slot (7) or into the FS key
    (a gl_FragColor broadcast must not reach it), a combined limit of 128 bytes with 8 attachments reported as
    insufficient, and the clear as a state-tracker quad whose generated FS stores r32ui PLS words (the driver
    lowering keeps the other words). Mesa core: a C++ unit for the 3 entry points, the fbobject completeness hook,
    the GLSL check that forbids PLS plus colour writes gated off.
  - EXT_multiview_tessellation_geometry_shader: user GS -> a derived GS (clone of the bound GS's NIR, gl_Layer =
    gl_ViewID_OVR stored before every EmitVertex, own blake3) bound for the per-view replay; tessellation on the
    hardware path -> the broadcast GS built from the TES outputs (class from the TES primitive mode); the
    compute-emulated tessellation route (patches/) also needs the layer from its geometry stage. Draw validation
    (draw_validate.c) must stop refusing GS/TCS/TES with multiview when the extension is on.
  - EXT_separate_depth_stencil: Gallium has one zsbuf. V3D's TLB already loads/stores stencil separately for
    Z32F_S8X24 (separate_stencil), so a driver-made zs view that takes depth from one image and stencil from the
    other is the route; the state tracker must pass both attachments.
  - PVRTC (IMG_texture_compression_pvrtc/pvrtc2) and 3DC: GPU decode to RGBA8 at upload, like the ASTC/ATC
    decoders in the bundle; low priority.
