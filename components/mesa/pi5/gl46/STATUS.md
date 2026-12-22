# Pi 5 GL lane (GL 4.6 and every extension): status

December 19 follow-up on vertex-only transform feedback with gaps.
The [b1220 offline probe](tests/vs-gap/README.md) observed all four
sparse draws using the existing packer. The earlier concern about
overwriting skipped words still needs a hardware readback. The shim
reports zero primitives, so it cannot verify the scatter writes.

Branch `claude/pi5-gl46` (Command-OS), from 11e79e6. The patches stack on
`../combined/next/Pi5-next.patch` (sha256 d9fc6f7a…, the parent's 5bfdeb5, cherry-picked
here as 53f3d5c; it differs from f6dc0401 only in nir_unlower_io_to_vars.c), applied to a
clean Mesa `5040b58efe` in the order given in `series`. g14 onwards use this base.

**Since g18 this build reports OpenGL 4.6 core and 4.6 compatibility, GLSL 4.60, and
OpenGL ES 3.2** (glcaps under the M5 shim; Mesa's own `compute_version` terms all pass,
explain.txt). The GL 4.1 limits come from 0020 (16384 textures and render targets).

**Pi GPU runs started on 18 Dec (evening), Command OS r26, each under
`flock ~/claude-gpu.lock` with private libraries.** `scripts/pi-kit-check.sh KIT OUT LISTS…`
runs this lane's own GPU checks for one kit in one lock hold (stageprobe, shaderops,
probe16k, then CTS case lists through `pi-cts.sh`) and writes `OUT/summary.txt`. M5 results
come from the build guest under the no-device DRM shim, which compiles, links and draws
but does not check pixels.

## How to build and check

- Run `scripts/run-m5.sh RUN [KIT=1] [PROFILE=case] [NOG2=1]` on the M5 from
  `~/Developer/command-build/command-os/work/claude-gl46/`. First copy `scripts/*`,
  `tests/probe.c` and `../combined/scripts/tests.sh` there, and the patches and `series`
  to `in/`. Use a new RUN name each time, because an existing directory makes the run exit.
  - It takes build-lock lane `gl27-claude-gl46`, waits until the guest's available memory
    is at least 5 GB (the coordinator's rule) and keeps tmpfs at 3.4 GB.
  - It runs `scripts/build.sh` in the Lima guest. That resets Codex's parent tree to clean
    `5040b58efe`, applies Pi5-next and the series strictly (`--whitespace=error-all`) and
    builds GL, Vulkan, EGL and GBM.
- What a run produces:
  - `glcaps.txt`: versions, GLSL, limits and extensions for core 4.6..4.0, compat
    3.0..4.6 and ES 3.2 (`scripts/glcaps.c`).
  - T1–T5: the offline checks of `../combined/scripts/tests.sh`. T3a is adapted to expect
    the version this lane reports.
  - G1 (`scripts/checks.sh`): `tests/probe.c` compiled, linked and drawn twice under the
    shim. The two runs must match, with `failed=0`.
  - G2: the compile time of each fp64 builtin case, run one at a time with a limit of
    `G2_LIMIT` (240 s).
  - G3 (only with `PROFILE=case`): a sampling profile of one fp64 compile, using
    `scripts/sigprof.c` as LD_PRELOAD and then `scripts/sigprof-report.py`. The samples
    are kept when `timeout` ends the run.
  - `explain.txt`: **the GL version checklist**. `scripts/explain-gen.py` turns each
    `ver_4_0`..`ver_4_6` term of Mesa's own `compute_version()` into a stderr line under
    `MESA_GL46_EXPLAIN=1`.
  - `extgap.txt`: **the extension gap**. `scripts/ext-gap.py` lists every extension that
    the reference drivers (radeonsi, iris, llvmpipe and zink) can be given by the Mesa state
    tracker but this build does not expose, for each API (core, compat and ES). Its
    `GAPCOUNT` lines are the totals to drive to zero. The reasons for items that stay open
    are in `ext-reasons.tsv`.
  - CTS under the shim (`scripts/cts-shim.sh RUN LIST [LIMIT]`, in the guest): the
    surfaceless glcts from `scripts/cts-build.sh` (VK-GL-CTS 6343a79c, 2026-12-18, two
    one-line fixes to its surfaceless target for glvnd and desktop GL configs) runs a case
    list from `cts-lists/` against `RUN/kit`, inside `scripts/in-sdk.sh` (Codex's SDK over
    /usr, as the build uses). Only compile, link, API and crash outcomes mean anything
    there; every draw-result check fails under the shim.
  - fp64 compile profile (`scripts/fp64-prof.sh RUN CASE [LIMIT] [MEM_MB]`): `sigprof.c`
    now records the resident size with each sample and flushes every second, so a run
    stopped by its memory cap still reports where time and memory went.
  - `KIT=1`: a private Pi kit in `RUN/kit`. On the Pi, `pi/gpu.sh KIT LIMIT cmd…` refuses
    to run unless the kernel is r26, no deqp or glcts is running and LIMIT ≤ 900 s. It sets
    the fan to full, uses a throwaway HOME and restores the thermal policy afterwards.

## Owner rules R-0663 (language) and R-0673 (downloads)

- **R-0663: new driver code is C++ or Rust.** Since 0061/0065 (19 Dec) the HDR ASTC code
  is C++ (`src/mesa/state_tracker/st_astc_hdr.cpp`); the C files keep one-line calls.
  The astcenc decoder (0060) is C++. Whole new **C files** already in the series, to port
  to C++ when next touched or in the cleanup pass before the final conformance run:
  - `src/broadcom/compiler/v3d_nir_lower_cull.c` (0003)
  - `src/broadcom/compiler/v3d_nir_lower_gs_stream.c` (0005)
  - `src/broadcom/compiler/v3d_nir_lower_atomic_wrap.c` (0015)
  - `src/gallium/drivers/v3d/v3d_vs_layer.c` (0016)
  - `src/gallium/drivers/v3d/v3d_fb_window.c` (0020)
  - `src/broadcom/common/v3d_uuid.h` (0009, header only)
  Also new C logic inside upstream C files, to move into C++ units in the same pass:
  the emulations of 0051 (wrap), 0053 (float filter), 0054
  (min/max filter), 0055 (SNORM render), 0056 (cube filter) and the RA changes of 0021,
  0023, 0028, 0058 and 0063. Upstream fixes that stay minimal C: 0057, 0059, 0064, 0066 and
  0065's v3d_set_sampler_views NULL check, and 0068 (the stencil TLB write inside
  emit_frag_end). 0067's decode-mode code is C++ (st_astc_hdr.cpp); 0052's CPU decode in v3d is retired. Test tools in `tests/` are C; they are not
  driver code.
- **R-0673: downloads.** Nothing has been downloaded for this lane; any download is to be
  recorded here with its URL, size, licence and checksum.

## Patches

| Patch | What |
|---|---|
| 0001-glsl460 | GLSL feature level 460 on the shader5 path. Mesa clamps GLSL to the computed GL version, so each GL level is still gated by its own features. |
| 0002-overflow-gate | Advertises ARB_transform_feedback_overflow_query only with 4 vertex streams. The parent's Pi run failed 9 of 13 KHR-GL40 cases with MAX_VERTEX_STREAMS 1. 0005 brings the extension back on 4 real streams. |
| 0003-cull-distance | ARB_cull_distance, ported from Asahi's `agx_nir_lower_cull_distance.c` (Mesa, MIT). The last pre-raster stage writes `d >= 0` for each cull distance to the free CULL_DIST slots. The FS demotes when that value and both its derivatives are 0. |
| 0004-layouts-derivatives | `shader_array_components` (ARB_enhanced_layouts) and `fs_fine_derivative` (ARB_derivative_control). |
| 0005-vertex-streams | MAX_VERTEX_STREAMS 4. Each GS stream 1–3 that something observes gets its own binning-only pass (`v3d_nir_lower_gs_stream.c`). This gives per-stream XFB, PRIMITIVES_GENERATED/EMITTED and overflow, plus SO_OVERFLOW_ANY. |
| 0006-compat-profile | `glsl_feature_level_compatibility = 460`. The compatibility profile reaches GL 4.0 (it was 3.x before). |
| 0007-small-extensions | EXT_texture_sRGB_R8/RG8; INTEL_blackhole_render (API draws, compute, clears and blits are dropped, internal blits still run); GREMEDY-style string marker; NVX/ATI meminfo; EXT_shader_samples_identical (lowered to false, which is always correct). |
| 0008-int64-ballot | ARB_gpu_shader_int64 (every 64-bit integer op lowered in NIR) and ARB_shader_ballot. |
| 0009-memory-object-semaphore | EXT_memory_object(_fd) and EXT_semaphore(_fd) for interop with v3dv. GL's device and driver UUIDs now equal v3dv's (new `broadcom/common/v3d_uuid.h`, shared). Dmabuf import uses v3dv's slice layout. Semaphores are DRM syncobjs. |
| 0010-bptc-all-profiles | Codex's BPTC compute decoder, which was core-only, now also serves compat and ES 3.1+ (EXT_texture_compression_bptc). |
| 0011-depth-bounds-formats | EXT_depth_bounds_test on V3D 7.1 (CFG_BITS bit and DEPTH_BOUNDS_TEST_LIMITS, as in v3dv); the L8/A8/I8/L8A8 SNORM formats that LATC needs; MESA_texture_const_bandwidth. |
| 0012-compute-variable-group-size | ARB_compute_variable_group_size up to 1024 invocations. A launch with more than 256 invocations per group compiles a fixed-size variant (8 are cached), which Codex's workgroup folding runs on the 256-wide hardware. |
| 0013-timeline-seamless | NV_timeline_semaphore, using DRM syncobj timeline points when the kernel reports DRM_CAP_SYNCOBJ_TIMELINE. ARB/AMD_seamless_cubemap_per_texture: the non-seamless cube path was already chosen per sampler state. |
| 0014-pipeline-statistics | ARB_pipeline_statistics_query (see below). |
| 0015-image-atomic-wrap | EXT_shader_image_load_store: `image_atomic_inc_wrap`. Image inc_wrap/dec_wrap atomics become an atomic read and a compare-exchange loop (`v3d_nir_lower_atomic_wrap.c`). |
| 0016-vs-layer-viewport | AMD_vertex_shader_layer and AMD_vertex_shader_viewport_index (`vs_layer_viewport`). A draw whose VS writes gl_Layer or gl_ViewportIndex, with no GS or tessellation, runs through a passthrough GS made by Mesa's `nir_create_passthrough_gs`, extended to forward the layer (`v3d_vs_layer.c`). The VS's own layer write becomes an ordinary output. |
| 0017-window-rectangles | EXT_window_rectangles, 8 rectangles. The FS variant key carries the rectangles. The VIR program starts with a branch-free test on the integer pixel position: `(x-minx)\|(maxx-1-x)\|(y-miny)\|(maxy-1-y)` is non-negative exactly inside, and the AND over rectangles is non-negative inside any. Then a conditional SETMSF. Blits with rectangles go through the drawn blit path. Surface clears (`clear_render_target`/`clear_depth_stencil`) ignore them, as the spec says. |
| 0018-vir-linear-passes | Compile time. The g12 profile of an fp64 determinant showed 39% in `vir_opt_copy_propagate` (each write scanned every temp), 18% in `vir_compute_start_end` (every temp of every block) and the per-block memset of `vir_setup_def_use`. All three now touch only what changed. fp64 compiles are 3.4× faster, and the generated code is the same (G4: determinant dmat4 is 19914 instructions and 125:297 spills:fills in both builds). |
| 0019-image-load-formatted | EXT_shader_image_load_formatted. A load without a format asks the TMU for 32-bit channels; that is the path v3dv already uses for shaderStorageImageReadWithoutFormat on the same GPU. Formatless stores were already handled by Codex's image-view variants. |
| 0020-16k-windows | **16384 textures and render targets, and with them GL 4.1–4.6.** Sampling: the TSS width/height fields are 14 bits, and 16384 is written as 0 (the 1D height field takes `width >> 14`), following upstream v3dv's statement that the V3D 7.1 TMU takes 16384×16384 at one sample. Rendering above the 7680 limit: `v3d_fb_window.c` splits a framebuffer into a grid of windows (7168 steps, at most 9). Each window is its own job, with the colour, depth and stencil load/store addresses moved to the window's origin; the offset arithmetic follows Codex's UIF window code (column = 4 macroblocks wide, an odd column flips macroblock-row bit 4, so x steps by 2 columns and y by 32 macroblock rows; raster, linear-tile and UBLINEAR too). Draws and clears replay per window with shifted viewports, scissors and window rectangles; `gl_FragCoord` gets the window origin through the FS key; repeat windows drop transform feedback and primitive counting so each primitive is counted once. TFU and TLB blits and TFU mipmaps above 7680 fall back to the drawn path, which then windows too. A V3D 7.1 job larger than 7680 is dropped with an error instead of being sent (it hangs the GPU). MSAA images stay limited to 7680, and the driconf for non-MSAA limits keeps 7680. Codex's RGBA8-only POINT layouts stay available behind `V3D_16K_POINT=1`. `tests/probe16k.c` checks sampling at 8200/16383/16384 and rendering (position-coded draws, scissored clears across the seams, depth, a blit across two seams, a mipmap level) at 16384×256, 256×16384 and 9000×9000. |
| 0021-ra-sweep | fp64 compile time again. The g19 profile of inverse dmat4 had 58% in `vir_calculate_live_intervals` and 28% in `v3d_register_allocate` itself. The defin/defout pass is a forward problem that walked the blocks backwards, needing one pass per block of depth (blocks² × temps); it now walks forwards. The interference edges were an all-pairs test over every temp (temps², 10¹⁰ checks at 125k temps); they now come from a sweep over temps sorted by start (counting sort), so the work is the edge count. Same edges, same code (G4 sha unchanged); every timed fp64 case compiles about 2× faster than g19. |
| 0023-ra-fail-fast-4t | fp64 compile time. A 4-thread strategy with `max_tmu_spills == 0` cannot succeed when more TMU-class temps (not uniforms, not rematerialisable) are live at one point than the thread's registers plus accumulators. A difference array over the live intervals finds that maximum, and the allocator returns at once instead of building the interference graph and failing. Same result, less time. |
| 0024-hw-viewport-xform | **Draws into 16K render targets.** The Pi showed (probe16k `diag`, g21) that V3D 7.1 drops or misplaces primitives whose screen coordinates lie far from the viewport centre: a 16384-wide viewport (half-width 8192) drew nothing full-screen and put a half-size box in the wrong place, while half-width 4096 drew correctly. Clears, loads and stores in the windows were already right. Now every draw inside a render window, and any viewport wider than 8192, uses a hardware viewport the size of the render area. The last pre-raster stage maps clip XY into it (`x' = x·s/hs + w·(t−ht)/hs`, new `load_fb_window_xform_v3d` intrinsic and `QUNIFORM_FB_WINDOW_XFORM`). This is an affine map in clip space, so clipping, perspective, pixel sizes, line widths and point sizes are unchanged; captured gl_Position keeps the API value. Viewport arrays compose with it (Codex's view transform first, then the window). The key bit is `fb_window_xform`; scissoring to the viewport still uses the API viewport. |
| 0025-tess-wide-ubo-loads | **UBOs in tessellated draws.** Codex's tessellation emulation (compute TCS/TES, a generated VS) accepted only 32-bit UBO loads inside one 16-byte TMU word, and dropped any draw whose VS, TCS or TES read a double, a dvec/dmat column or a vector crossing a word (stageprobe `vttf.ubo`, `uboi`; KHR-GL40 fp64 named_uniform_blocks and max_uniform_components). `patches/wide_loads.hpp` splits such loads into 32-bit scalar loads (repacking 64-bit values) where the stages enter the emulation (`normalize`, the VS fetch clone). |
| 0026-tess-multi-draw | glMultiDrawElements(BaseVertex) of patches: the router took only one range per call and dropped multi-draws (stageprobe `bvm`, KHR-GL40 draw_elements_base_vertex AEP_shader_stages). Each range now runs as its own emulated draw, as `util_draw_multi` does. A dropped tessellated draw also logs its reason once (`v3d: a tessellated draw was dropped (...)`). |
| 0027-tess-distances | gl_ClipDistance and gl_CullDistance written by a final TES (no GS): the TES-as-VS program refused every output that was not a position or generic varying, so VS+TCS+TES+FS draws with clip or cull distances drew nothing (stageprobe `vttf.clip`, `cull`; KHR-GL46 cull_distance item 6). They are now kept as compact outputs, and the TCS's private layout also carries cull distances. |
| 0028-ra-proportional-batch | fp64 compile time. The g26 profile of inverse dmat4 (5.2 GB, killed at 300 s) had 50% in `ra_allocate` and 22% in `ra_reset_node_interference`: thousands of temps over the register budget were spilled 16 per re-colouring of a 10⁵-node graph. Past 512 temps of excess, a round now spills 1/32 of the excess; ordinary shaders keep the cap of 16. |
| 0029-integer-functions2 | INTEL_shader_integer_functions2. Every op is lowered by `nir_opt_algebraic` under the screen options V3D already sets (`lower_hadd`, `lower_*add_sat`, no `has_imul_32x16`) or maps to `uclz`. `tests/shaderops.c intfn2` runs all 16 functions on 16 edge-case pairs and compares with C. |
| 0030-float-atomics | NV_shader_atomic_float and INTEL_shader_atomic_float_minmax. The TMU has integer atomics, exchange and compare-exchange only, so float add, min, max and compare-exchange on SSBOs, shared memory and images become compare-and-swap loops (`v3d_nir_lower_atomic_wrap.c`, which 0015 started for wrapping image increments). The loop follows Mesa's `nir_lower_atomics.c` (Igalia), which has no index-based images and no float compare-exchange; float compare-exchange compares as floats (-0 equals +0) and swaps bits. Float exchange stays a native 32-bit exchange. `tests/shaderops.c fatomic` checks 13 results from 64 invocations. |
| 0031-multiview | OVR_multiview, OVR_multiview2 (and OVR_multiview_multisampled_render_to_texture where its base is present). As v3dv does for Vulkan multiview: each view in the framebuffer's view mask is drawn in turn with `gl_ViewID_OVR` as a uniform (`QUNIFORM_VIEW_INDEX`), through 0016's passthrough GS, which writes `gl_Layer = gl_ViewID_OVR`. The extension forbids GS, tessellation and active transform feedback with a multiview framebuffer, so the VS is always the last pre-raster stage. `tests/shaderops.c mview` draws 3 views into layers 1–3 of a 4-layer array (with a depth array) and checks every layer. |
| 0032-tess-empty-vs-undef | Tessellated draws whose VS has no outputs left: the linker moves a constant gl_Position into the TCS (KHR-GL40 fp64 max_uniform_components, cull_distance coverage, shader_subroutine all_stages, stageprobe `isopt`). The emulation's fetch layout needs a position row, so `dispatch.cpp` writes vec4(0,0,0,1) that nothing reads. Undefined lanes in a TCS (a dvec3's padding) become 0 before the stage is checked (fp64 varyings was dropped as "unsupported instr type"). Found with the trace patch 9002 (`V3D_PATCH_DEBUG=1`), which names the file and line of each rejection. |
| 0033-msrtt | EXT_multisampled_render_to_texture (+2, and with 0031 OVR_multiview_multisampled_render_to_texture). `surface_sample_count`: a surface may ask for 4 samples on a 1-sample texture. The job then renders 4x (`job->msaa` also from `surf->nr_samples`, as panfrost does) and the store resolves with the TLB's 4X decimate, the same store a resolve blit uses. Loads of such a surface come from the single-sample texture and fill all samples, which the spec allows ("as if all samples have the value most recently written"). `tests/shaderops.c msrtt` (ES 3.2 context) checks resolved edges and a second pass after glFinish. |
| 0034-tess-tes-position | 0032's position row also for a TES without gl_Position, and undefined TES lanes to 0 (KHR-GL40 fp64 varyings, which writes dvec3 TES outputs). |
| 0035-vertex-ssbo | SSBOs in vertex and geometry shaders, as v3dv exposes `vertexPipelineStoresAndAtomics` on the same GPU: the TMU serves every stage, and the GL spec lets a VS run more than once per vertex (the binning variant runs the accesses again). The binner waits for earlier rendering when those stages use SSBOs, images or GS textures, as it already did for vertex textures. KHR-GL46 shader_ballot FunctionRead reads an SSBO in every stage and could not link. |
| 0036-msaa-windows | 4x MSAA images up to 8192 again (stored at 16384, which the TMU still addresses), drawn in 0020's render windows: a window's offset in a multisampled image is that of pixel (2x, 2y). 0020 had limited MSAA to 7680, which made KHR-GL46 direct_state_access renderbuffers_storage_multisample fail at 8192 (every depth format; GL picks 4 samples for 1–4). `tests/probe16k.c msaa` draws depth-tested rectangles and an edge into 8192×256 and 256×8192 4x renderbuffers and resolves them. Above 8192 a multisampled image fails to allocate (GL_OUT_OF_MEMORY, allowed). |
| 0037-tf-trailing-skip | Transform feedback with gl_SkipComponents at the end of a vertex: V3D writes each buffer's values back to back and has no stride, so a trailing skip left the next vertex at the wrong place while the driver counted by stride. It is padded like a leading skip. Padding overwrites the skipped words; KHR-GL46 transform_feedback3 multiple_streams binds the same buffer twice and relies on skipped words staying untouched, which needs shader-written feedback (see Left). |
| 0038-viewport-swizzle | NV_viewport_swizzle. The swizzle of each of the 16 viewports is in the key of the last pre-raster stage (12 bits each, 0 = none) and applied to the clip coordinates where V3D's VS/GS lowering writes the fixed-function outputs, before the clip, viewport and render-window transforms; with viewport arrays it selects on the stage's gl_ViewportIndex. Captured gl_Position keeps the shader's value. `tests/shaderops.c vpswz`: negated x, exchanged x/y, and a per-viewport swizzle through a GS. |
| 0039-tes-layer-viewport | ARB_shader_viewport_layer_array (`tes_layer_viewport`): a TES's gl_Layer and gl_ViewportIndex stay outputs of the emulation's vertex-stage program (as 0027 did for distances), which then draws through 0016's layer passthrough GS like an application VS. `tests/shaderops.c teslayer`. |
| 0040-tess-subgroups | Subgroup operations (ARB_shader_ballot, KHR_shader_subgroup) in VS, TCS and TES of tessellated draws: the emulation refused every intrinsic it did not know (trace: `control.hpp ... ballot`, `load_subgroup_size`). They run unchanged in the compute or vertex program that carries the stage; any grouping of a stage's invocations is a valid subgroup. `tests/shaderops.c ballot` covers all six stages. |
| 0041-tcs-input-components | MAX_TESS_CONTROL_INPUT_COMPONENTS 128 (GL 4.0 minimum; KHR-GL46 limits). Control inputs are read from memory; the vertex stage still limits what arrives. |
| 0042-tes-position-fix | 0034's position row was added before `nir_shader_gather_info`, so a TES whose gl_Position the linker removed (a GS that never reads it) was still dropped (trace: `evaluation ... pos 0`, the 27 rejections of fp64 max_uniform_components, varyings, AEP_shader_stages, subroutine all_stages and cull_distance coverage). |
| 0043-coord-side-effects | The binning (coordinate) variant of a vertex or geometry shader runs every vertex a second time. It now drops SSBO, global and image stores, and atomics whose results nothing left in it uses, so storage writes and atomic counters happen once per vertex (KHR-GL46.shader_atomic_counter_ops in the VS and GS, now run since 0035 gives those stages buffers). Same idea as v3dv, which removes them from its binning shaders. |
| 0044-compute-derivatives | NV_compute_shader_derivatives: `shuffle_local_ids_for_quad_derivatives` makes each 2x2 quad of local IDs four consecutive lanes, and implicit-LOD lookups in a compute shader with a derivative group become txd with FDX/FDY gradients (the same lane-quad derivatives the fragment shader uses). Probe: shaderops csderiv. |
| 0045-half-float | AMD_gpu_shader_half_float: V3D 7.1 has 16-bit float add/sub/mul/min/max/neg/abs; the compiler already widens every other 16-bit ALU op (shared with v3dv shaderFloat16). New: 16-bit shader inputs and outputs (vertex attributes, varyings, fragment outputs) are read and written as 32-bit words with conversions, since V3D varyings are 32-bit (v3dv has storageInputOutput16 = false). The per-stage fp16 caps stay false, so mediump is not lowered and ES precision is unchanged. Probe: shaderops half. |
| 0046-fxt1-atc-fallback | 3DFX_texture_compression_FXT1 and AMD_compressed_ATC_texture through the state tracker's CPU decode fallbacks (like its S3TC/RGTC/BPTC/ETC/ASTC fallbacks): stored RGBA8, decoded on upload. FXT1 uses Mesa's util_format FXT1 unpacker; ATC is a new decoder written from AMD's Compressonator source (MIT; the extension spec does not describe the format): two colours (1555 with a mode bit, 565), 2-bit indices, DXT3/DXT5-style alpha. Probe: shaderops cfmt (hand-made ATC blocks in both modes). |
| 0047-tess-ssbo | Storage buffers and atomic counters in the emulated tessellation pipeline. The vertex and control stages run as compute shaders: their buffer indices move up by PATCH_USER_SSBO_BASE (19), past the private ones, and the application's buffers are bound there (13 slots). The evaluation stage runs as the hardware vertex shader: its buffers are bound to the vertex stage for the final draw and the vertex stage's own buffers are restored after. Also: a separable vertex program's own transform feedback no longer blocks the emulation (only the last stage captures). Fixes the 4 KHR-GL46.shader_atomic_counter_ops cases (VS in a tessellated draw) and separable_programs_tf.tessellation_active (dropped draws in the M5 trace before, none after). Probe: shaderops tesssbo. |
| 0048-tbo-swizzle | buffer_sampler_view_rgba_only off: buffer views already take the view swizzle (TMU state for 16-bit returns, shader key for 32-bit). Gives ARB_texture_buffer_object in compat and EXT_texture_buffer_object (GL_ALPHA/LUMINANCE/INTENSITY buffer formats). Probe: shaderops tbo (11 formats). Also changes the state tracker's PBO paths; GPU checks pending. |
| 0049-tess-ssbo-caps | MAX_TESS_CONTROL/EVALUATION storage blocks and atomic counter buffers: 13 (the slots 0047 provides; was 0). |
| 0050-tes-gs-capture | A separable evaluation program's own transform feedback no longer blocks a following geometry stage (separable_programs_tf.geometry_active). |
| 0051-wrap-emulation | GL_CLAMP, GL_MIRROR_CLAMP_EXT and GL_MIRROR_CLAMP_TO_BORDER_EXT in the shader (EXT_texture_mirror_clamp, ATI_texture_mirror_once). The TMU wraps those axes with CLAMP_TO_BORDER and a compiler pass changes the coordinate first, as the EXT spec and softpipe/llvmpipe define it (clamp(s,0,1), min(abs(s),1), abs(s)); implicit-LOD lookups become gradient lookups with the original derivatives, texel offsets are folded in per level (two lookups for a linear mipmap filter). `gl_clamp` is now on, so the state tracker no longer lowers GL_CLAMP itself (its lowering saturated GL_MIRROR_CLAMP_EXT coordinates before mirroring, which loses the mirror). Nearest filtering keeps the hardware modes (CLAMP_TO_EDGE, MIRROR_ONCE), as the state tracker did. Not covered: textureGather and dynamically indexed sampler arrays with these modes; cube maps ignore wrap modes anyway. Probe: shaderops wrapemu (4 modes x 3 offsets x 3 LODs + an implicit-LOD FS, against softpipe's formulas). |
| ~~0052-astc-decode-mode~~ | **Retired 19 Dec** (moved to `held/0052-astc-decode-mode-cpu.patch`): decoded unorm8 views on the CPU inside v3d. Replaced by 0067 (GPU decode in st). |
| 0053-float-filter | Linear filtering of 32-bit float textures (OES_texture_float_linear; desktop GL requires it too). The TMU returns those texels unfiltered, so each footprint texel is read with a centred lookup (hardware wrap and border still apply) and blended in the shader per mip level, with GL's magnification/minification and mipmap rules. 1D, 2D, 3D, arrays and rectangle textures; cube maps keep the hardware result (their seams would need the face selection in the shader). Probe: shaderops ffilter (RGBA32F with mipmaps at LOD 0, 1, 0.5 and offsets, R32F 1D and rectangle). |
| 0054-filter-minmax | ARB/EXT_texture_filter_minmax with the same footprint lookups, reduced with min or max over the texels of non-zero weight (and over both levels of a linear mipmap filter), for any filterable format. Not with depth comparison, not for cube maps. Probe: shaderops minmax. |
| 0055-render-snorm | EXT_render_snorm: R8, RG8 and RGBA8 SNORM become colour targets. The tile buffer has no snorm type, so they use the 8I types (same bytes in memory), the fragment shader converts to and from snorm8 in software (beside the existing 16-bit snorm path from Raspberry Pi's EXT_texture_norm16 work, which this reuses), blending goes through the driver's existing software blend (nir_lower_blend with the snorm format, which clamps as the extension says), and clears pack to snorm8. Probe: shaderops snormrt (clear and ONE/ONE blend on all three formats, read back as GL_BYTE). |
| 0056-filter-cube | Shader float filtering (0053) and minmax reduction (0054) also for cube maps and cube arrays: the shader picks the face (GL's major-axis table), takes the four texel centres on it, and turns each back into a direction; a corner outside the face selects the neighbouring face (seamless; at the cube corner one of the three faces is read). Probe: shaderops ffilter adds an RGBA32F cube with two directions on +X. g48 on the M5: T1-T5 pass, shaderops 18/18 and gl46 probe 53/53 built (no GPU values yet). |
| 0057-ra-adjacency-index-64 | **Upstream Mesa bug** (held for sending upstream, not sent): `ra_set_adjacency_bit`/`ra_clear_adjacency_bit` kept the triangular bit index in a 32-bit `unsigned` while `ra_test_adjacency_bit` used 64 bits. Past 92,682 nodes, set/clear and test touch different bits, so `ra_add_node_interference` can skip a real edge and two live temps can share a register. inverse(dmat4) passes that size, so code built before this patch (g48 and earlier) may be wrong. `tests/ra_big.c` fails on the 32-bit index and passes with it. |
| 0058-ra-lazy-reset | `ra_reset_node_interference` took 39% of the inverse(dmat4) compile (a linear search of each neighbour's list per spill). Removal is now O(1): it clears the bit and q_total and marks the list dirty. Dirty lists are compacted before an edge is added to them and once per `ra_allocate`. Needs 0057. Tests: `scripts/ra-tests.sh` (`tests/ra_stress.c` under ASan/UBSan and `tests/ra_big.c`). g52: see results. |
| 0059-v3d-failed-compile | When every strategy fails register allocation, `v3d_compile()` returns NULL and leaves prog_data unset; v3d then crashed storing it in the disk cache (`v3d_disk_cache_store`), and the FS/GS update paths read it too. The failed variant now gets zeroed prog_data for its stage, no code and no disk-cache entry; `v3d_check_compiled_shaders()` and the compute path skip its draws/dispatches with one error per stage, and it stays in the in-memory cache so it is not recompiled every draw. Upstream Mesa has the same crash (held, not sent). Test: test-only `9003-test-fail-compile.patch` (`series-failtest`, never shipped) and `scripts/failtest.sh`: g58 forced vertex/fragment/compute/all failures and the fp64 case, no crash, failures not cached (`results/g57-g58-summary.txt`). |
| 0060-astc-full-decoder | Vendors the decompressor of ARM astc-encoder 5.3.0 (Apache-2.0; the files Godot ships in thirdparty/astcenc) as a decompress-only static library in src/util (NEON on aarch64, SSE2 on x86_64 for the Intel MacBook), plus `util/texcompress_astc_full`: `util_astc_has_hdr()` (endpoint-mode bits, every positive confirmed by a full parse) and `util_astc_decode()` (2D and 3D blocks to RGBA16F or RGBA8). `scripts/astc-check.sh`: 44 cases, 63,742 blocks, HDR flags equal and decodes bit-exact against full astcenc. |
| 0061-st-astc-hdr-shadow | KHR_texture_compression_astc_hdr on V3D (LDR-only ASTC sampler). Every 2D ASTC texture keeps its blocks in the native LDR resource (also fixes linear ASTC, which sampled raw bytes once the HDR extension mapped the enums to *_FLOAT formats). Uploads (user memory or PBO), CopyImageSubData and uploads through views are scanned; data with an HDR block is sampled (linear) from a shared RGBA16F shadow, built on first use and kept in step region by region; a texture and its views share one shadow, so views made before or after the data changed see it. sRGB stays native. C++ unit `src/mesa/state_tracker/st_astc_hdr.cpp`. Probe `astchdr` (16 checks). |
| 0062-st-astc-3d | Advertises OES_texture_compression_astc (GLES): 3D-block ASTC decoded on upload by 0060, RGBA16F for linear, RGBA8 sRGB for sRGB. Fixes Mesa core for 3D blocks: compressed texstore and GetCompressedTexImage stepped one texel slice per slab of blocks (now zoffset + slice*bd). Probe `astc3d` (ES 3.x context). |
| 0063-v3d-spill-walk | Spill batches walk each victim's live range only (v2: exact ranges across batches; new instructions get the ip of the instruction they spill around, `v3d_renumber_ips()` once per batch). Code identical to the series without it (codehash.sh, 8 fp64 shaders + probe); inverse(dmat4) first draw 30.8 s → 18.1 s on the M5 shim. |
| 0064-glsl-cull-input-layout | **Fixes `cull.gs.tri.d1_all_negative`**: a stage that reads gl_CullDistance but not gl_ClipDistance had its merged input array laid out without the previous stage's clip distances (nir_merge_clip_cull_distance_vars ran after the unread clip input was removed). The linker now passes the previous stage's clip array size. |
| 0065-st-astc-hdr-gpu | The 0061 shadow is decoded on the GPU: Mesa's ASTC compute decoder (astc_decoder.glsl) gets an FP16 output mode (rgba16ui image view of RGBA16F; HDR endpoint modes and void extents were already in it). CPU decode (0060) only without compute. v3d_set_sampler_views accepts a NULL array (compute unbind crashed). |
| 0066-v3d-fbfetch-zs | ARM_shader_framebuffer_fetch_depth_stencil: the TLB returns Z and stencil to the QPU (the existing vir_emit_tlb_ds_read, used by v3dv input attachments). Probe `fbfetchzs`. |
| 0067-st-astc-unorm8-gpu | EXT_texture_compression_astc_decode_mode decoded on the GPU (replaces 0052): an RGBA8 decode in the shared st shadow, written by the compute decoder's 8-bit mode (decode_unorm8 endpoint expansion), rebuilt at the next sample after a write. CPU decode only without compute. The decoder gets a `COMMAND_ASTC_UNORM8` variant: linear LDR endpoints are replicated (C × 257) as astcenc's decode_unorm8 does; the RGBA8 transcode's sRGB-style `(C << 8) | 0x80` stays for its own use. Pi g79: `astcve` u8 160/0 (tolerance 0.45/255, the TMU returns the unorm8 value as FP16; g77 without the variant: 160/160 off by one step). |
| 0068-v3d-stencil-export | ARB_shader_stencil_export: the FS writes the stencil reference to the TLB (TLB_TYPE_STENCIL_ALPHA) after Z, clamped to [0, 255]; such shaders are not promoted to early fragment tests. Found by the 9006 hardware test. Probe `stencilexport` (test + REPLACE + clamp). **Known gap**: the stencil *test* still compares against the API reference (Pi g77/g79 `stencilexport.test` FAIL; `stencilx2` on the 9006 kit: 0/1024 pass for every TLB word layout and specifier, REPLACE stores the exported low byte). Correct for func ALWAYS/NEVER (Mesa's own stencil blits); other funcs need a shader-side test (TLB stencil read, 0066) or not exposing it. |
| 0069-v3d-depth-clamp-separate | AMD_depth_clamp_separate (`depth_clip_disable_separate`, V3D 7.1): with one plane clamped, Z clipping is off and Z clamped, and the other plane is clipped as a user clip distance written by the last pre-raster stage after its own clip/cull distances (C++ `broadcom/compiler/v3d_depth_clip.cpp`); V3D clips user distances in the FS, so the FS key enables it. Shaders using all 8 distances leave no room (neither plane clips then). Pi g79: probe `depthclampsep.near` and `.far` pass. |
| 0070-v3d-stencil-ref-test | Completes ARB_shader_stencil_export. Pi finding (`tests/stencilx3.c`): when depth passes, the TLB stores the raw value the shader wrote and ignores the stencil op and write mask; when depth fails it drops the write and applies zfail with the API reference; the hardware test uses only the API reference. So for each face whose func is not NEVER, the FS reads the TLB stencil (`load_tlb_depth_stencil_brcm`), runs `(ref&vm) FUNC (S&vm)` itself with the exported ref clamped to [0,255], discards on failure, and writes `(S&~wm)|(zpass_op(S,ref)&wm)`. With MSAA it works per sample (TLB per-sample mode, four writes, mask ANDed into the sample mask). The hardware func is ALWAYS for those faces. Known gaps: zfail REPLACE (and NEVER's sfail REPLACE) store the API reference, and sfail ops other than KEEP are not applied to discarded fragments. Generated by an anchored script over 0069. |
| 0071-v3d-bo-name-gs-vertices | The GS vertex buffer object (from Pi5-next) was named "GS vertices", and `v3d_bo_alloc` asserts that names contain no space, so any asserts-on build aborted on a geometry-shader draw (found by the OpenCL lane). Renamed to "gs_vertices". |
| 0072-v3d-gs-position-variable | Found by the asserts-on build (NIR validation): a GS kept the position as SSA values from the block of its store_output and used them at a later emit_vertex in another block (a GS that writes gl_Position in one loop and emits in the next), which broke dominance. The release build compiled it anyway, so the result was undefined. The position now goes through a local variable, stored at store_output and loaded at each emit. That also stops NV_viewport_swizzle from swizzling an already-swizzled position again at the second emit. |
| 0073-v3d-hw-tess-indirect-inputs-subgroup-stages | Asserts-on build: (1) the compute tessellation route keeps indirect input indexing for TCS/TES, but hardware LDVPMG needs a constant row, so with hardware tessellation (9106) an indirect per-vertex input read the wrong row in release builds (T3b/T3c aborted with asserts). `nir_lower_io_indirect_loads` now turns them into direct loads for hardware TCS/TES. (2) `setup_subgroup_control_flow_condition` asserted FS or CS, but the series exposes subgroup operations to the other stages; the code is the same for every stage, so the assert is gone. |
| 0074-layer-gs-input-glsl-16bit-constructor | Asserts-on build: (1) the vs-layer GS (0016) made its sized per-vertex layer input with `nir_create_variable_with_location`, which takes only scalars, vectors and unsized arrays; it is now created directly (one input slot, as before). (2) GLSL inline vector constructors had no case for float16/int16/uint16 constants (AMD_gpu_shader_half_float), so in release builds a constant component such as `f16vec2(x, 1.0hf)` came out as 0. Cases added. |
| 0075-v3d-float-alpha-luminance-intensity | Asserts-on build: a float alpha/luminance/intensity buffer texture (GL_ALPHA16F, LUMINANCE_ALPHA16F, LUMINANCE32F, INTENSITY32F; shaderops tbo) had no v3d format, so its return size was 0 and the key treated it as a 16-bit return. Added A/L/I/LA in 16 and 32-bit float, mapped to R16F/RG16F/R32F/RG32F with a swizzle, like the existing unorm/snorm rows. |
| 0076-v3d-slot-narrowing | `v3d_slot_from_slot_and_component` narrowed `(slot << 2) + component` into a uint8_t initializer, which C++ flags with -Wnarrowing when it includes v3d_compiler.h (fixed_compute.cpp). Now an explicit (uint8_t) cast (the assert above it keeps the range). |
| 9107-perf-priority | perf 0006 (claude/pi5-perf 9fb4c7f), stacked as given: each GL context ORs its own priority bits into its submits (DRM_V3D_SUBMIT_PRIORITY_LOW/HIGH), and a v3dv queue does the same into its own. EGL_IMG_context_priority is offered only when the kernel has kernel 0010 (r28); on r26 nothing changes. |
| 9100-perf-supergroup | The perf lane's supergroup patch, stacked as given. |
| 9102-standards-shader-clock-gl46 | The standards lane's clock.patch, rebased: ARB_shader_clock and EXT_shader_clock as an invocation-local counter. Pi g82: monotonic 1024/1024 in GL and ES. EXT_shader_realtime_clock stays off because there is no real time source. |
| 9105-perf-has-control-barrier-gl46 | perf 0005 (claude/pi5-perf d746d67), rebased: `has_control_barrier` comes from the final NIR (`v3d_barrier_scan.cpp`). |
| 9106-hw-tess-gl46 | The hardware lane's tessellation delta (claude/pi5-hw d2b8243), three-way merged: patch draws go to hardware tessellation by default, and `V3D_HW_TESS=false` or `hw_tess_ready()` failing falls back to the compute route. Merge choices: the VIEW_INDEX dirty bit stays at 47 and the tess bits move to 48..58; the VS gates fb_window_xform, depth_clip_plane and viewport_swizzle on being last (`!gs && !tess`); a last TES (no GS) sets them, and a vp_xform change dirties the TES; SSBOs stay on in every stage (the delta turned them off for VS/TCS/TES/GS). |
| 0022-probe-liveness-memory | fp64 compile memory. A heavy shader probes every 2-thread strategy and keeps each probe until the ranking is done, and each kept its liveness bitsets (blocks × temps × 6). Probes now drop that data after measuring pressure (register allocation rebuilds it), and `def`/`use` are freed once the dataflow has run. |

### Pipeline statistics (0014)

GL 4.6 core includes these queries, and KHR-GL46 runs their tests on any 4.6 context even
though Mesa's `compute_version` does not check for them. The counters come from four
sources:

- **CPU, for each API draw or dispatch.** IA vertices and primitives, VS invocations, TCS
  patches, GS invocations and CS invocations. Primitive restart and line-loop counts match
  what CTS accepts. Indirect parameters and restart indices are read back. A wrapper
  installed outside the tessellation router does the counting, so u_blitter work
  (queries paused) and the driver's internal draws and dispatches are not counted.
- **The fragment shader.** FS invocations: while a statistics query is active, the FS
  variant adds `bitCount(ballot(!helper))` once per thread to a driver BO through a reserved
  SSBO index, `V3D_STATS_SSBO`.
- **The hardware prim-count readback of GS jobs.** GS primitives emitted, summed over every
  stream. Jobs are split so each one is entirely GS or entirely non-GS.
- **An internal PRIMITIVES_GENERATED query.** Clipping input and output primitives (V3D does
  not report what the clipper drops, so output equals input).

TES invocations are one per vertex of each generated primitive when every draw in the query
tessellated without a GS. Otherwise the count is the patch count, a lower bound. Begin and
end each flush and wait, which is acceptable for a query this rare.

## Rebase onto the b1220 bundle (2026-12-19)

FINAL_SERIES now applies on M5 work/claude-perf/rebase commit 793607694ea (Pi5-next + vk14 17b2afa + perf 0003/0004 + standards 210e7e1); patches in `793607694ea/`. 68 of this lane's patches carried over; 0009, 0021, 0031, 0033, 0055, 0076, 9106 and 9100/9102/9105/9107 dropped as already in the stack; 0041 became empty; 18 patches needed hand merges (listed per patch in FINAL_SERIES). 0000 declares `_mesa_qcom_hint`, which the base calls undeclared. M5 run rb2: G1 18/18 + probe 88/88, T1-T5 PASS, GL 4.6 core, nothing lost against g94. Not run on the Pi on this base yet.

## Transform feedback gaps (0078, shim-tested, pending GPU)

`transform_feedback3.multiple_streams` fails because v3d fills skipped components (gl_SkipComponents, gaps between xfb_offsets, a stride larger than the outputs) by writing a placeholder value, since the hardware writes captured values back to back. The test points both buffer bindings at the same memory, so each stream pass's filler overwrites the other stream's words. 0078 (`793607694ea/`, after 0077) gives a geometry shader stream with gaps a packed hardware layout. Each pass captures into a private packed buffer, and after the pass's job retires (v3d already waits for the primitive counts there), `patches/scatter.hpp`'s kernel stores only the named fields at the application's cursor; then the cursor advances. If staging can't be set up, the pass is skipped and the capture reports an error, so the packed layout never reaches the application's buffer. The C++ part is `v3d_tf_gaps.cpp`; the C glue is in v3d_context.c and v3dx_draw.c. New shaderops case `tfgap`: the CTS's two-stream aliasing layout, plus one stream with leading, middle and trailing skips over a sentinel-filled buffer. M5 runs rbt1 (bundle + 0000-0078) and rbv1 (+ 0079): build clean (same single base warning), G1 with tfgap built and drawn, probe 88/88, T1-T5 PASS, VERDICT rc=0. The shim has no GPU, so the captured values (written=0 there) are checked on the Pi after the R-0687 run. Vertex-shader-only capture with gaps still overwrites skipped words (not changed here).

## Native graphics votes (0079, hw lane hand-off)

The hw lane showed (claude/pi5-hw 17ee534, LOG E17) that the QPU leaves lanes without an invocation out of the vote flags in every stage, so VS, TCS, TES and GS votes are native. 0079 takes the `patches/dispatch.cpp` half of its hw24-delta: `lower_graphics_votes` is gone, so patch-route shaders keep the native votes instead of the subgroup-size-1 lowering. The other half (dropping the FS/CS assert in `setup_subgroup_control_flow_condition`) was already done by 0073. Shim run rbv1 passes; GPU check pending (ballot/vote cases in the geometry stages). The level-alias GPU copy (hw24-delta's other part) waits for hw24 on the Pi as the coordinator asked.

## Results (M5 shim, no GPU)

| Run | Series | T1–T5 | G1 checks/failed | Versions | GAPCOUNT core / compat / ES |
|---|---|---|---|---|---|
| g1 | none | pass | – | core 4.0 | – |
| g2 | 0001–0003 | pass | – | core 4.0 | – |
| g3, g4 | 0001–0004 | T3a failed (expected-version text) | 20/0 | core 4.0 | – |
| g5 | 0001–0005 | pass (T3a adapted) | 33/0 | core 4.0 | – |
| g6 | 0001–0006 | pass | – | core 4.0, compat 4.0 | 79 / 156 / 48 |
| g7 | 0001–0007 | build failed (`perf_debug` needs `v3d`); fixed | | | |
| g8 | 0001–0008 | pass | pass | core 4.0, compat 4.0, ES 3.2 | 70 / 73 / 44 |
| g9 | 0001–0009 | pass | 37/0 | same | 66 / 69 / 40 |
| g11 | 0001–0012 | pass | 45/0 | same | 63 / 64 / 38 |
| g12 | 0001–0014 | pass | 47/0 | same | – / 60 / 37 |
| g13 | 0001–0017, new base | build failed (`access` clashed with a libc name); fixed | | | |
| g14 | 0001–0017 | pass | probe aborted at winrect (`load_frag_coord` is not a v3d intrinsic); moved to VIR | same | 55 / 56 / 36 |
| g15 | 0001–0018 | build failed (`util_dynarray_append` takes 2 arguments here); fixed | | | |
| g16 | 0001–0019 | pass | 53/0 | same | 54 / 55 / 36 |
| g17 | 0001–0019 + probe 9001 | pass | 53/0 | same | 54 / 55 / 36; the inverse dmat4 profile was killed for memory (rc 137) |
| g18 | 0001–0020 | T3a/T3b/T3c refused: Codex's fixtures accept only GL "4.0" and GLSL "4.00" | 53/0 | **core 4.6, compat 4.6, GLSL 4.60, ES 3.2** | 55 / 56 / 36 (exposed 224 / 302 / 162) |
| g19 | 0001–0020 (+ LT/UBLINEAR windows) | same T3 refusals (the fixtures also refuse version overrides) | 53/0 | same | same |
| g20 | 0001–0021 | same T3 refusals; the fixture copies now also accept 4.6/4.60 (tests.sh) | 53/0 | same | same |
| g21 | 0001–0022 | T3a, T3c pass; T3b differed only in its CONTEXT line (now ignored) | 53/0 | same | same |
| g22 | 0001–0023 | **pass (TESTS fail=0)** | 53/0 | same | 55 / 56 / 36; the new reason=TODO is EXT_mesh_shader (new in this Mesa) |
| g23 | 0001–0024 | running | | | |
| g52 | 0001–0058, KIT=1 | pass (TESTS fail=0) | 53/0 | same | same as g48; g49 (lazy reset without kit), g50/g51 (lazy reset before the 0057 fix) failed register allocation for inverse dmat4 and crashed in `v3d_disk_cache_store` |
| g57 | 0001–0059, KIT=1 | pass (TESTS fail=0) | 53/0 | same | same; the probe's fp64time now sets known inputs and checks values against a CPU reference on the GPU (not checked under the shim). g53/g56 built before the probe fix: G1 could not build the probe (misleading-indentation error), so they are not results |
| g58 | series-failtest (0001–0059 + 9003), KIT=1 | – | 53/0 | same | failtest PASS |
| g59 | 0001–0060 | pass (TESTS fail=0) | 53/0 | same | decoder library builds in Mesa |
| g60 | 0001–0061 | pass | probe bugs (see results) | same | after the probe fix: astchdr CPU checks pass under the shim |
| g61 | 0001–0062, KIT=1 | pass (TESTS fail=0) | 74/0 | same | astchdr + astc3d CPU checks pass; pixel values queued for the Pi GPU (`results/g59-g61-astc-summary.txt`) |
| Pi g57 / g48 | fp64time on the Pi GPU (Command OS, command-fan-max, fan 4/4) | – | – | – | all 8 fp64 value checks pass on both kits; inverse(dmat4) identical values on g48 (old 32-bit RA index) and g57, rel_err 2.48e-16: the old bug did not miscompile it. First draw 149,375 ms (g48) vs 92,163 ms (g57), one run each (`results/pi-fp64-values-g57-g48.txt`) |
| Pi g61 | full probe on the Pi GPU | – | 72/74 | – | astchdr: HDR void extent, HDR endpoint block (16 texels exact), sub-image over native data, copy into a native texture all pass; **astchdr.ldr_values FAIL**: native TMU samples an LDR void-extent block (0x8000,0x4000,0xffff,0xffff) as (1,0,0,1) while astcenc decodes the same blocks correctly; open. astc3d (slabs, sub-slab, partial slab, sRGB) all pass. **cull.gs.tri.d1_all_negative FAIL**: no earlier GPU result found, so not known to be new; open (`results/pi-probe-g61.txt`) |
| g62 / g63 | + 0063 range-limited spill walk (v1) | – | – | – | **held then; v2 in the series since g75**: code not identical (codehash.sh) and fp64 shaders fail to allocate. 9004 (test only) shows victims with uses outside their recorded live range: ips are renumbered after every victim while intervals are kept for the batch. Needs exact interval maintenance first (`held/`, `results/g61-g63-spillwalk.txt`) |
| g75 | series-final (with 0052), C++ port of 0061 | pass (TESTS fail=0) | 79/0 | – | Pi: probe 79/0 (cull d1_all_negative vs/gs, fbfetchzs, all astchdr pass); astcve LDR 320/0, HDR 24/24 fail (cause not found; gone in g77) |
| g77 | series-se (0052 retired, + 0067, 0068) | pass | 81/0 | – | Pi: probe 81/1 (`stencilexport.test`); astcve LDR 320/0, HDR 24/0, u8 160/160 fail (decoder endpoint expansion; fixed in g79). Fan read 0/4 during the u8 steps |
| g78 | series-dc (+ 0069) | pass | 83/0 | – | M5 only |
| g79 | series-dc, 0067 with the unorm8 decoder variant | pass | 83/0 | – | **Pi: probe 83/1 (only `stencilexport.test`, hardware), depthclampsep near/far pass; astcve LDR 320/0, HDR 24/0, u8 160/0**; fan 4/4 throughout. This is `series`. |
| g80 | series-dc + claude/pi5-perf 0002 (compute supergroups, 069a54c) | pass | 83/0 | – | applies cleanly; Pi: same results as g79 (probe 83/1, astcve 320/0, 24/0, 160/0). Not in `series` (the perf lane's patch). |
| g81 | g80 + claude/upscale-fp16 0039 (half pairs; meson.build context rebased) | pass | 83/0 | – | C hunks apply cleanly over 0021/0023/0028/0058/0063. GL shader-db (shim): explicit float16_t FS 102 → 106 inst, mediump ES FS 92 → 92 (GL does not lower mediump; per-stage fp16 caps off). No GL gain as is. Not run on the Pi. |

In g11, core exposes 213 extensions, compat 291 and ES 160. glcaps confirms
EXT_memory_object(_fd), EXT_semaphore_fd, EXT_depth_bounds_test,
MESA_texture_const_bandwidth, ARB_compute_variable_group_size, BPTC on all three APIs,
INTEL_blackhole_render, ARB_gpu_shader_int64 and ARB_shader_ballot.

fp64 builtins: first-draw (compile) time on the M5, in ms. The Pi will be several times
slower. Link time is under 0.3 s in every case.

| Run | determinant dmat4 | inverse dmat3 | inverse dmat4 | inversesqrt dvec4 | refract dvec4 | sqrt dvec3 | sqrt dvec4 | mix dvec4 |
|---|---|---|---|---|---|---|---|---|
| g9 | 14225 | 18729 | 271045 (inverse used 4×) | 11807 | 22210 | 9758 | 17170 | 600 |
| g11 | 14253 | 19810 | > 860000 with one inverse, while three other agents were building | – | – | – | – | – |
| g12 | 17954 | 24116 | > 240000 | 16373 | 30236 | 14208 | 23075 | 790 |
| g14 (no 0018) | 19034 | 25593 | > 240000 | 13757 | 21680 | 9494 | 16833 | 576 |
| g16 (0018) | 5622 | 6470 | > 240000 | 4174 | 8097 | 3560 | 6119 | 238 |
| g19 | 4559 | 5444 | > 240000 | 4015 | 7441 | 3387 | 5898 | 234 |
| g20 (0021) | 2269 | 3005 | > 400000 | 2125 | 3471 | 1891 | 3038 | 177 |
| g21 (0022) | 2321 | 3053 | > 600000 | – | – | – | – | – |
| g22 (0023) | 2312 | 2194 | > 600000 | 1507 | 3243 | 1277 | 2041 | 160 |

Profile runs (G3 profile with one compile, 6 GB cap), inverse dmat4 first draw: g48 (0001–0056) 48305 ms, 123,699 instructions, 1971:7912 spills:fills; g52 (+0057/0058) 44240 ms, 118,263 instructions, 1879:6086. One run each. `ra_reset_node_interference` dropped from 38.9% to 0. The largest remaining costs are v3d's spill loop (`v3d_register_allocate` 28.6% self, `is_end_of_tmu_sequence` 8.9%). Values not yet checked on the Pi GPU.

g22 inverse dmat4 peaks at 5.2 GB (6.2 GB before 0022) and still does not finish in 600 s.

Peak memory per case (G2, g19 and g20 alike): determinant 442 MB, inverse dmat3 674 MB,
inverse dmat4 6.2 GB, the others under 0.7 GB. The guest has 11 GB shared by three agents,
so the full inverse dmat4 compile cannot be profiled there; with a 4.5 GB cap it stops at
about 1.9 GB resident in the strategy probes (1 GB of it the register allocator's
interference matrix, 0.45 GB liveness bitsets). 0022 is the first memory step.

The g11 profile was lost because `timeout` killed the process before the profiler's atexit
handler ran. sigprof now dumps its samples on SIGTERM, and g12 profiles determinant dmat4.

## The GL version

Until g17, Mesa's `compute_version` held core GL at 4.0 for three GL 4.1 limits:
MaxTextureSize and MaxRenderbufferSize 4096 (16384 needed) and MaxCubeTextureLevels 13
(15 needed). Every extension term for 4.1–4.6 was already met. 0020 provides the limits
(16384, 16384, 15), and from g18 every term in explain.txt is `ok`: core 4.6 and compat
4.6, GLSL 4.60.

### 16K on the Pi GPU (`scripts/pi-probe.sh`, g21 kit, run under `flock ~/claude-gpu.lock`)

- **Sampling: native 16384 works.** `ONLY16K=1 PROBE16K_CASES=c1024,c8192,c8200,c16383,w16384,t16384`
  (out-g21-16k-sample2): all 6 pass, every texel right (16384×4 and 4×16384 RGBA8UI, texelFetch).
  The TMU reads a 0 size field as 16384. The first run (out-g21-16k-sample) failed every case
  because the probe's integer texture kept the default LINEAR filters and so was incomplete;
  that was the probe's bug, fixed in tests/probe16k.c.
- **Rendering with g21: 4 of 5 fail** (out-g21-16k-render): render.wide, render.tall,
  render.square and blit.shift5000 fail; mip.level1 passes. The `diag` case
  (out-g21-16k-diag) located it: clears are right in every window, but draws with a
  viewport of half-width 8192 are dropped or misplaced, while half-width 4096 draws right.
  0024 fixes this (hardware viewport limited to the render area).
- **Rendering with g24 (0024): render.wide, render.square, blit.shift5000 and mip.level1 pass**,
  every pixel right; the diag rows are right at 16384 (out-g24-16k-render). render.tall failed
  only in the probe's own scissor check, which read a 300-pixel box past the edge of the
  256-wide target; fixed in the probe.

### Programmable stages on the Pi GPU (`tests/stageprobe.c`)

Each stage combination (VS+FS, +GS, +TCS/TES triangles, +TCS/TES quads, all five) draws a
full-screen quad, every stage checks what it read and adds a bit, and three pixels are
compared. g21/g24 kits, run under flock:

- Pass: flat, float and double uniforms, float UBOs, double varyings, 64-bit vertex
  attributes, transform feedback of positions and of doubles, DrawElements, DrawRange,
  DrawElementsInstanced with base vertex, through every pipeline.
- Fail before 0025–0027: tessellation with a double UBO (`ubo`, `uboi`), MultiDrawElements
  of patches (`bvm`), VS+TCS+TES+FS with clip or cull distances (`clip`, `clipx`, `cull`),
  and isolines point_mode with one-vertex patches (`isopt`, KHR-GL46 cull_distance.coverage).

### g26 on the Pi GPU (`pi-kit-check.sh kit-g26 out-g26 gl40-codex pi-gl46-cull pi-gl46-fp64`, 82 s)

| Check | g21/g24 | g26 (0001–0027) |
|---|---|---|
| stageprobe (86 cases) | ubo, uboi (all tess pipelines), bvm, vttf.clip/clipx/cull, isopt fail | **84 pass**; only isopt.te and isopt.gs fail |
| probe16k (11 cases) | g24: 10 pass, render.tall probe bug | **11 pass** |
| gl40-codex (39) | g21: 34 pass, 5 fail | 35 pass, 4 fail (named_uniform_blocks now passes) |
| pi-gl46-cull (218) | g24: 177 pass, 16 NotSupported, 25 fail | **201 pass**, 16 NotSupported, 1 fail (coverage) |
| pi-gl46-fp64 (9) | – | 7 pass, 2 fail (max_uniform_components, varyings) |

The 16 NotSupported cull_distance cases ask for more combined clip+cull distances than
MaxCombinedClipAndCullDistances 8. Each of the 5 remaining CTS fails, run alone
(`lists/one-*.txt`), logs `a tessellated draw was dropped (unsupported stage)` (or
`unsupported draw` for AEP_shader_stages). Four of them use a TES with `point_mode`
(isolines or quads) feeding a GS that takes points, the same shape as stageprobe
`isopt`. `9002-patch-trace.patch` (debug only, not in `series`) names each rejection site
under `V3D_PATCH_DEBUG=1`.

## Codex's reported GL 4.0 failures (parent's `kit-next-gl` run, read on the Pi)

That run (Pi5-next, GL 4.0 mustpass) had 87 Fail and 1 InternalError. Reading its QPA:

- 70 `texture_gather`: compute shaders in a GL 4.0 context; this build is 4.6.
- 9 `transform_feedback_overflow_query_ARB`: MAX_VERTEX_STREAMS 1; 0002/0005.
- `draw_xfb_stream_instanced` (InternalError): "invalid stream 1 … MAX_VERTEX_STREAMS - 1
  (0)"; 0005 gives 4 streams.
- `fp64.conversions`, `fp64.valid_constructors`, `shader_subroutine.ssbo_atomic_image_load_store`:
  `#version 420`/`410` shaders refused by a 4.00 compiler; GLSL is 4.60 now. Under the
  shim, valid_constructors passes and the others compile and fail only on draw results.
- Still open and needing the GPU: `fp64.named_uniform_blocks` (all five stages report 0),
  `fp64.max_uniform_components` (TCS stage XFB contents), `fp64.varyings` (GS doubles,
  white pixel), `draw_elements_base_vertex_tests.AEP_shader_stages` and
  `shader_subroutine.same_subroutine_and_subroutine_uniform_but_different_type_used_in_all_stages`.
  All five draw through the full VS+TCS+TES+GS+FS pipeline (Codex's compute tessellation
  and GS emulation), so they are one investigation on the Pi.
- 218 `cull_distance` were NotSupported there; 0003 exposes ARB_cull_distance.

Case lists for the Pi are ready in `cts-lists/`: `pi-gl46-a` (554 cases of the 4.1–4.6
feature groups), `pi-gl46-b` (limits, internalformat, clear_tex_image), `pi-gl46-cull`,
`pi-gl46-dsa`, `pi-gl46-fp64`, and `gl40-codex` (the 39 Codex fails besides gather and
overflow).

## Left, with reasons

- **Tessellation with point_mode into a GS**: 4 CTS cases and stageprobe isopt (above).
- **CTS lists not yet run on the Pi**: pi-gl46-a (554, in parts), pi-gl46-b, pi-gl46-dsa,
  and the probe's own pixel cases (cull, derivative, streams, smallext, floatfilter,
  depthbounds, varsize, seamless, pstats).
- **fp64 compile time and memory**: determinant and the other timed cases now compile in
  2–3.5 s on the M5 (from 14–30 s at g12). A single inverse dmat4 still takes over 400 s
  and 6 GB; it needs a profile on a machine with the memory (the Pi has 16 GB, once CPU
  work is allowed there again).
- **Open extension-gap items**: see `ext-reasons.tsv`.
