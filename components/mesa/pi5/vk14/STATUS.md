# Pi 5 V3DV: Vulkan 1.4 and profiles lane (claude/pi5-vk14)

Goal: a complete, correct Vulkan 1.4 on the V3D 7.1.10.2 with the Khronos Roadmap 2022 and 2024
profiles and the Android Baseline 2022 profile met as far as the hardware allows, plus the
extensions DXVK, VKD3D-Proton, Zink and Godot 4 need.

Scope since 2026-12-18 (owner, R-0667): every feature and extension in the Vulkan 1.4 spec and
registry that the V3D 7.1 can do, implemented natively in V3DV on the GPU: no layer on top and no
CPU fallback where the GPU can do the work. Where the hardware lacks a unit, the driver emulates
it on the GPU, as the GL lane does for tessellation. That includes tessellationShader,
shaderFloat64/shaderInt64 (done in 0002), and ray tracing: VK_KHR_acceleration_structure,
ray_query and ray_tracing_pipeline natively in V3DV. Today ray tracing on the Pi comes from the
path-tracing session's compute layer VK_LAYER_COMMAND_compute (Pi path /var/tmp/claude-rt); learn
from it and from radv, anv, lavapipe and turnip. Order: the Quake II RTX checklist first, then the
open profile gaps, then the reference-driver gaps. A gap is recorded only with a concrete reason
the hardware cannot do it.

## Pipeline binary replay on December 19

The development series adds [0083](patches/0083-pipeline-binary-tessellation.patch)
after the 81 patches pinned in `FINAL_SERIES`. That historical bundle is
unchanged. Both the b1220 and full 0082 builds lost the patch size, domain
origin and tessellated VPM configuration on six binary replays despite
successful API calls. The [offline regression](regressions/binary-tess/README.md)
reproduced all six failures on reversal and passed on both corrected builds.
No work was submitted to the Pi. The earlier device loss remains unresolved.

## Layout

- `patches/` and `series`: this lane's patches, applied in order on top of
  `../combined/next/Pi5-next.patch` (sha256 d9fc6f7a… since 5bfdeb5; f6dc0401… before; Vulkan identical) on clean Mesa `5040b58efe`.
- `scripts/vk14.sh` (M5 guest) and `scripts/run-m5.sh` (M5 host): build GL + Vulkan, dump the
  Vulkan capabilities under the V3D no-device shim, run `../combined/scripts/tests.sh` (T1–T5).
  M5 directory `~/Developer/command-build/command-os/work/claude-vk14/`, build lane `gl27-claude-vk14`.
- `tools/vkdump.c` + `tools/gen_vkdump.py`: vulkaninfo-style JSON dump of one ICD loaded
  directly (no loader). Every Features2/Properties2 struct is generated from the tree's vk.xml.
- `scripts/gaps.py`: compares a dump against `profiles/*.json` (KhronosGroup/Vulkan-Profiles,
  commit in `profiles/SOURCE`): LunarG minimum requirements 1.0–1.4 (the core "Required
  Limits"/"Feature Requirements"), Roadmap 2022/2024/2026, Android Baseline 2022. Direction of
  each limit comes from vk.xml `limittype`. `known-gaps.tsv` holds the gaps that are platform or
  hardware blockers, with the reason.
- `results/`: dumps and gap reports per build.
- Pi GPU lock rule (coordinator, 2026-12-18, after a v59 job held `~/claude-gpu.lock` ~26 min
  waiting inside it): `scripts/pi.sh` and `scripts/deqp.sh` wait for other CTS runs *before*
  `flock`, never inside; inside the lock only the GPU command runs, under
  `timeout -k 10 1140` (19 minutes). No loops or polling inside the lock.
- Pi GPU queue rule (coordinator, 2026-12-19, the queue reached 29 jobs): at most 2 of this
  lane's jobs waiting or running on the lock; checks are chained into one `pi.sh` run
  (`GODOT_FPLUS=1` adds the Godot Forward+ start check, `scripts/godot-fplus.sh`).
- Downloads (R-0673): allowed without asking, from the official upstream only (project's own
  GitHub org or site, deb.debian.org, Khronos; never mirrors). Each one is recorded here with
  URL, size, licence and checksum. Downloads so far: `profiles/` (KhronosGroup/Vulkan-Profiles,
  commit in `profiles/SOURCE`). Still ask first for paid, account, click-through licence or
  unknown prebuilt executables.
- Language (R-0663, 2026-12-18): new driver code is C++ or Rust, never plain C. Fixes to
  upstream C files stay minimal and call into a C++ unit. Whole new C files this lane added,
  to port to C++ when next touched, or in a cleanup pass before the final conformance run
  (`v3dv_fp64.cpp` from 0002 is already C++):

  | File (src/broadcom/…) | Added by | Lines | Port status |
  |---|---|---|---|
  | compiler/v3d_nir_lower_sampler_reduction.c | 0035 | 527 | ported: `.cpp` (std::vector, extern "C" entry) since v63; folds into 0035 in the series rework |
  | compiler/v3d_nir_lower_pipeline_stats.c | 0037 | 133 | to port |
  | vulkan/v3dv_query_stats.c | 0037 | 271 | to port |
  | compiler/v3d_nir_lower_texel_buffer_offset.c | 0033 | 170 | to port |
  | compiler/v3d_nir_lower_bindless_size.c | 0013 | 136 | to port |
  | vulkan/v3dv_linear_mod.c | 0031 | 205 | to port |
  | vulkan/v3dv_nir_lower_cooperative_matrix.c | 0020 | 919 | to port |
  | vulkan/v3dv_pipeline_binary.c | 0019 | 227 | to port |
  | vulkan/v3dv_bc.c | 0017 | 483 | to port (GLSL `bc/*.comp` shaders stay GLSL) |
  | vulkan/v3dv_xfb.c | 0007 | 1169 | to port |

  The debug hooks in 0038 (`V3D_HWPROBE_*`, `V3DV_MINMAX_DEBUG`) are small edits to upstream
  C files and are removed before the final series.

## Builds

| Run | Stack | GL / Vulkan sha256 | Vulkan | Gaps (open/blocked) | T1/T2 |
|---|---|---|---|---|---|
| v59 | + 0038 bisect bits, run-time indexed lookups bindless | results/v59-m5.txt | | | pass / pass; Pi GPU: q2rtx 40/40, minmax, pstats 72, texoff 133, descidx, misc; hwprobe 46 variants |
| v58 | + 0038 (hardware probe hooks) | | | | pass / pass |
| v57 | 0038 draft (V3DV_MINMAX_DEBUG) | | | | pass / pass; Pi GPU: q2rtx 40/40, pstats 72/72, minmax 198/198 |
| v56 | 0037 with the early-Z rule | | | | pass / pass |
| v55 | + 0037 | | 1.4.370, pipelineStatisticsQuery true | | pass / pass; q2rtx and pstats shims pass |
| v53–v54 | 0037 drafts | | NIR_PASS passes the shader first; v3dv_query_stats.c needed v3dv_image.h | | |
| v52 | + 0036 | | 1.4.370, 166 exts | | pass / pass; Pi GPU: q2rtx 39/40 (pipelineStatisticsQuery), minmax 198, texoff 133, robust2 201, xfb 35, cond 516 |
| v51 | + 0035 | | samplerFilterMinmax true | | pass / pass, minmax shim |
| v50 | 0035 draft | | nir_uif does not exist | | |
| v49 | + 0034 | | descriptor indexing default, limits 1 << 20 | | pass / pass; Pi GPU: q2rtx 38/40, descidx 8/8, texoff 4 fails (fixed in 0036) |
| v48 | + 0033 | results/v48-m5.txt | 1.4.370, 164 exts (165 opt-in); uniform/storageTexelBufferOffsetSingleTexelAlignment true | | pass / pass (T3a–c, T4, T5 identical), 25/25 shim (texoff added) |
| v47 | 0033 draft | | compile error in the draft, fixed for v48 | | |
| v46 | + 0032 | results/v46-m5.txt | 1.4.370, 164 exts; multiviewGeometryShader true | | pass / pass (T3a–c, T4, T5 identical), 24/24 shim (mvgs added) |
| v45 | + 0031 | results/v45-m5.txt, v45-modprobe-m5.txt (v42-modprobe-m5.txt before) | 1.4.370, 164 exts | | pass / pass (T3a–c, T4, T5 identical), 23/23 shim (modprobe added) |
| v43–v44 | 0031 drafts | | v3dv_linear_mod.c could not use the per-version format table; the format check moved to v3dv_formats.c | | |
| v42 | + 0028–0030 | results/v42-m5.txt, v42-*gaps.txt | 1.4.370, 164 device exts (165 opt-in); gaps 55 default / 14 opt-in (unchanged: these are not profile items); reference-driver list 344 → 316 | | pass / pass (T3a–c, T4, T5 identical), 22/22 shim (ubounsized and eds3 added) |
| v40–v41 | 0028/0029 drafts | | v40: the M5 glslang predates GL_EXT_uniform_buffer_unsized_array (shader rewritten as SPIR-V assembly); v41: test used VkPolygonModeEXT | | |
| v39 | + 0026, 0027 | results/v39-m5.txt | 1.4.370, 160 device exts (161 opt-in) | | pass / pass (T3a–c, T4, T5 identical), 20/20 shim (vidyn records, fatomic compiles the CAS loop) |
| v37–v38 | 0026 drafts | | v37: NIR builder call missing bit size; v38: C++ users of v3dv_pipeline.h (tests' ranges.cpp) could not see the nested vertex structs, fixed by moving them to file scope | | |
| v36 | + 0025 | results/v36-m5.txt | 1.4.370, 157 device exts (158 opt-in) | | pass / pass (T3a–c, T4, T5 identical), 18/18 shim; mviewport VS-viewport mode records |
| v35 | + 0024 | results/v35-m5.txt | 1.4.370, 156 device exts (157 opt-in) | | pass / pass (T3a–c, T4, T5 identical), 18/18 shim |
| v34 | + 0023 | results/v34-m5.txt | 1.4.370, 154 device exts (155 opt-in) | | pass / pass (T3a–c, T4, T5 identical), 18/18 shim |
| v33 | + 0022 | results/v33-m5.txt | 1.4.370, 154 device exts | | pass / pass, 18/18 shim |
| v31 | + 0021 | | 1.4.370, 154 device exts (155 opt-in) | 55 / 2; opt-in 14 / 2 (Roadmap 2022, 2024: 0); reference list 348 open | pass / pass, 18/18 shim |
| v30 | + 0020 | | 1.4.370, 153 device exts | | pass / pass, 18/18 shim |
| v29 | + 0019 | results/v29-m5.txt | 1.4.370, 152 device exts | | pass / pass, 17/17 shim; Pi GPU 17/17 |
| v27 | + 0018 | Vulkan e3a6cd2e… (results/v27-m5.txt) | 1.4.370, 151 device exts (152 opt-in) | see v21 + BC | pass / pass (T3a–c, T4 pass, T5 identical) |
| v23 | + 0016–0017 | Vulkan 94834a92… (results/v23-m5.txt) | 1.4.370, 151 device exts, + textureCompressionBC | see v21 + BC | pass / pass (T3a–c, T4 pass, T5 identical) |
| v21 | + 0013–0015 | (see results/v21-*) | 1.4.370, 151 device exts (152 with V3DV_DESCRIPTOR_INDEXING=1) | 57 / 2; opt-in 16 / 2 (Roadmap 2022 and 2024: 0); reference-driver list 359 open | pass / pass (T3a–c, T4 pass, T5 identical) |
| v15 | + 0009–0012 | (see results/v15-*) | 1.4.370, 147 device exts | 63 / 2; reference-driver list 390 open | pass / pass |
| v10 | + 0004–0008 (base d9fc6f7a) | (see results/v10-*) | 1.4.370, 140 device exts | 69 / 2; reference-driver list 400 open | pass / pass (T3a–c, T4 pass, T5 identical) |
| v0 | Pi5-next only | (git hash in version string; see note) | 1.4.370, 121 device exts | 118 / 2 | pass / pass |
| v4 | + 0003 | (see results/v4-*) | 1.4.370, 135 device exts | see v4-gaps / v4-refgaps | pass / pass (T3a–c, T4 pass, T5 identical) |
| v3 | + 0002 | (see results/v3-*) | 1.4.370, 123 device exts, shaderFloat64+shaderInt64 | 113 / 2; reference-driver list 429 open | pass / pass (T3a–c, T4 pass, T5 identical) |
| v1 | + 0001 | ca8bef56… / 4225e04e… | 1.4.370, 123 device exts | 113 / 2 | pass / pass (T3a–c, T4 pass, T5 identical) |

Note on v0: the first run committed the tree inside the build, which changed the version string
(`git-e0a6c88a64`), so T3a–T3c compared different strings and failed. Fixed in vk14.sh (no
commit; `git write-tree`), rerun as v1.

## Baseline (v0, M5 under the no-device shim)

- Vulkan 1.4.370 core: LunarG minimum requirements 1.1–1.4 have 0 gaps. 1.0 lists
  `maxDescriptorSetSampledImages` 64 < 96: the spec minimum scales with the number of supported
  stages (footnote of the Required Limits table: n × per-stage minimum, n = 4 here without
  tessellation), so 64 is compliant today and must rise to 96 when tessellation is added.
- Roadmap 2022: descriptor indexing (non-uniform indexing, update-after-bind, partially bound,
  variable count, runtime arrays, 500 000 update-after-bind limits) and the per-stage
  sampler/sampled-image/storage-image/storage-buffer limits.
- Roadmap 2024: multiDrawIndirect, shaderDrawParameters, VK_KHR_shader_subgroup_uniform_control_flow.
- Android Baseline 2022: shaderDrawParameters, linear-tiling TRANSFER_SRC/DST for ASTC/ETC2/EAC,
  SNORM and E5B9G9R9; VK_GOOGLE_display_timing; the two Android-only extensions are platform gaps.
- Not exposed: tessellationShader, shaderFloat64, shaderInt64, multiViewport, cull distance,
  pipelineStatisticsQuery, textureCompressionBC, transform feedback, drawIndirectCount,
  samplerFilterMinmax, shaderOutputLayer/ViewportIndex, sparse, ray query.

## Done

### 0001-draw-parameters (v1)

- `shaderDrawParameters` + `VK_KHR_shader_draw_parameters`, `multiDrawIndirect`,
  `VK_KHR_shader_subgroup_uniform_control_flow`. Roadmap 2024's own gaps are now 0.
- BaseVertex: new uniform `QUNIFORM_FIRST_VERTEX` (firstVertex or vertexOffset of a direct draw).
  For indirect draws the vertex shader reads the record itself: a new NIR intrinsic
  `load_draw_param_addr_v3d` (uniform `QUNIFORM_DRAW_PARAM_ADDR`, the GPU address of the
  record's firstVertex/vertexOffset field, 0 for direct draws) and a VS lowering
  `addr ? load_global_constant(addr) : load_first_vertex`. Works on any V3D, no new hardware
  state. DrawIndex: the existing `QUNIFORM_DRAW_ID`.
- Indirect draws with drawCount > 1 are split into one packet per record only when the vertex
  shader reads DrawIndex or BaseVertex (scanned once per pipeline from the VS/VS-bin uniform
  lists); otherwise they stay one multi-record packet. Strides over the packet's 8-bit
  (×4 bytes) field are split as in upstream Mesa !46894 (v3dvx_cmd_buffer.c hunk taken as is).
- vkCmdDrawMulti*EXT batches draws under one pre-draw when the shader reads no draw parameter
  (from upstream !46894), else draws one by one with DrawIndex = i. DrawIndex resets to 0 after
  every multi/indirect command (the bug Codex's `drawidvk46` lane noted).
- Reused: upstream Mesa !46894 (Igalia, merged 2026-12-16) for the batching and stride split;
  upstream drops DrawIndex because it does not expose shaderDrawParameters, so this lane keeps it.
- Tested: M5 noop shim: builds, T1–T5, `tools/drawparams.c` records every draw type (direct,
  indexed, multi, indirect, indexed indirect, split and unsplit, stride 1040 > 1020) and creates
  the three pipelines. Pixel checks (512 pixels, VKT_GPU=1) wait for the Pi.

### 0002-fp64-int64 (v3)

- `shaderFloat64` and `shaderInt64` on hardware with neither. Doubles: Mesa's soft-fp64
  library (`src/compiler/glsl/float64.glsl`) built to SPIR-V at build time with
  `glsl2spirv.py`, exactly as turnip does (`tu_shader.cc`, library preparation copied from
  `tu_spirv_to_nir_library`), applied with `nir_lower_doubles(…, nir_lower_fp64_full_software)`.
  Division and reciprocal use the exactly rounded integer quotient of this tree's GL driver
  (`mesa/state_tracker/quotient_nir.hpp`, `binary64::lower`/`prepare_rsqrt_seeds`), so GL and
  Vulkan doubles match. 64-bit float subgroup reductions/votes are exposed as ALU first (the
  `st_glsl_to_nir` approach). int64: `nir_lower_int64` (all options), int64↔float conversions,
  64-bit phis; 64-bit push constants split into 32-bit uniform pairs; 64-bit varyings split by
  `nir_lower_io_lower_64bit_to_32`. Memory access was already capped at 32 bits.
- Tested on the M5 (noop shim): T1–T5 unchanged; `tools/compile.c` compiles 17 64-bit shaders
  (add/div/shift int64, double add/div/sqrt, push constants, shared memory, subgroup add on int64
  and double, conversions, comparisons, mix, fma, fract/floor/ceil/min/max); `tools/fp64.c`
  (32 results × 64 invocations against the CPU, exact or ≤ 1–4 ULP) compiles and records. The
  GPU check waits for the Pi.
- Bug found and fixed on the way: `nir_shader_info::bit_sizes_*` only count ALU, so a shader
  whose only 64-bit operation is a subgroup op or a load/store was skipped and crashed the
  backend (`Unknown NIR ALU inst: pack_64_2x32_split`); now every def is scanned.

### 0003-small-extensions (v4)

- KHR/EXT_calibrated_timestamps (device domain is CLOCK_MONOTONIC: the kernel writes
  timestamp queries with ktime_get_ns(); runtime `vk_common_GetCalibratedTimestampsKHR`),
  EXT_global_priority(+_query) (aliases of the exposed KHR_global_priority, MEDIUM only),
  EXT_memory_priority and EXT_pageable_device_local_memory (hints; v3d has no residency
  priority), EXT_zero_initialize_device_memory (device memory BOs never come from the BO cache,
  so the kernel zeroes them), EXT_shader_replicated_composites, AMD_shader_trinary_minmax
  (vtn lowers to min/max), GOOGLE_decorate_string / hlsl_functionality1 / user_type.
- Tested on the M5 shim: `tools/misc.c` (time domains, calibrated timestamps against
  CLOCK_MONOTONIC within 1 ms, vkSetDeviceMemoryPriorityEXT, trinary shader compiles). GPU
  part of misc (min3/max3/mid3 values) waits for the Pi.

### 0004-robustness2 (v7)

- robustBufferAccess2 / robustImageAccess2 (VK_EXT_robustness2): UBO/SSBO loads and stores
  are split into scalars and bounds-checked against the descriptor range in the shader
  (out-of-range loads return 0, stores are dropped); vertex fetch past the bound range reads
  0 through QUNIFORM_VATTR_VALID/MODE. maxDescriptorSetSampledImages raised to 96 (spec
  footnote). Also EXT_attachment_feedback_loop_dynamic_state, EXT_map_memory_placed (placed
  map/unmap through MAP_FIXED), KHR_depth_clamp_zero_one.
- Tested on the M5 shim: `tools/robust2.c` (+ `robust2.comp/.vert`) compiles and records;
  `tools/misc.c` maps memory at a placed address (needs the drm-shim MAP_FIXED fix below).
  GPU values wait for the Pi.

### 0005-multiviewport (v9)

- multiViewport with 16 viewports/scissors. Reuses Codex's GL viewport-array compiler code
  (`compiler/v3d_viewport.*`): a geometry shader that writes ViewportIndex moves each vertex
  into its viewport through a 16-row view table in GPU memory (scale, bias, scissor bounds;
  `QUNIFORM_VIEW_TABLE_ADDR`), the hardware viewport is a fixed 8192×8192 window, and the
  fragment shader discards fragments outside the selected viewport's scissor. Hardware Z uses
  viewport 0's depth transform; clipper-made vertices get viewport 0's depth (limitation, same
  as GL). Pipelines without such a geometry shader are unchanged.
- Fixed a bug on the way: vkCmdSetViewport/vkCmdSetScissor with firstViewport > 0 wrote from
  slot 0.
- `src/drm-shim/drm_shim.c`: honour MAP_FIXED (test infrastructure only, not used on the Pi).
- Tested on the M5 shim: `tools/mviewport.c` (4 viewports, one with negative height, its own
  depth range and scissor, then a single-viewport pipeline) compiles and records. Pixel checks
  wait for the Pi.

### 0006-android-linear (v9)

- Linear-tiling TRANSFER_SRC/DST for every sampleable colour format (Android Baseline 2022:
  SNORM, E5B9G9R9, ETC2/EAC, ASTC).
- Tested on the M5 shim: `tools/lincopy.c` (43 formats: features, image format properties,
  buffer→linear image→buffer round trip with partial blocks). Values wait for the Pi.

### 0007-transform-feedback (v9)

- VK_EXT_transform_feedback: transformFeedback, 4 buffers, 1 stream, transformFeedbackDraw;
  no geometryStreams and no transform feedback queries yet. Design in the header of
  `v3dv_xfb.c`: the coordinate shader of the last pre-rasterization stage writes the captured
  outputs (gaps and stride padding become extra spec words) and the binner's transform
  feedback block stores them, as the GL driver does. Capture offsets live on the GPU: a
  one-invocation driver compute job turns counter buffers into the TRANSFORM_FEEDBACK_BUFFER
  packets of a sub-list the job branches to, and adds the words each job wrote (hardware
  counts, PRIMITIVE_COUNTS_FEEDBACK op 1) after it. vkCmdDrawIndirectByteCountEXT computes its
  VkDrawIndirectCommand the same way. Not in secondary command buffers inside a render pass.
- No upstream implementation to reuse: upstream v3dv has no transform feedback; the packet use
  follows Mesa's GL v3d driver (`v3dx_emit.c`, `v3dx_job.c`, `v3d_program.c`).
- Tested on the M5 shim: `tools/xfb.c` (+ `xfb.vert/.frag`): capture with a gap and padded
  stride into two buffers, End/Begin with counters inside one render pass (job split), and a
  draw-by-byte-count capture in a second pass. GPU values wait for the Pi.

### 0008-conditional-rendering (v10)

- VK_EXT_conditional_rendering (conditionalRendering; inheritedConditionalRendering is not
  exposed). Draws: the first draw of a job while it is active opens a region with a BRANCH
  packet whose target a driver compute job writes before the job runs (the next packet if the
  predicate passes, else the end of the region); all state is emitted again after a region.
  vkCmdClearAttachments is conditional, transfers and driver operations are not. Dispatches:
  the compute job writes the workgroup counts or zeroes and the dispatch goes through the
  indirect-dispatch path. Not covered: conditional vkCmdDispatchIndirect, regions inside
  secondary command buffers.
- Tested on the M5 shim: `tools/cond.c` (+ `cond.comp`): four conditional draws (zero /
  non-zero, plain / inverted) and an unconditional one in one render pass, three conditional
  dispatches. GPU values wait for the Pi.

### 0009-draw-indirect-count (v11)

- Vulkan 1.2 drawIndirectCount, VK_KHR/AMD_draw_indirect_count. The count lives in GPU
  memory, so a driver compute job that runs before the render job patches the command list:
  either the record count of one indirect packet (count word made 4-byte aligned with NOPs),
  or, when every draw needs its own packet (BaseVertex/DrawIndex, strides over 1020 bytes),
  a BRANCH before each packet whose target skips the draws at or past min(count, max).
  Up to 65536 per-draw packets; multiview repeats them per view.
- M5 shim: `tools/drawcount.c` records a non-indexed count draw (count 3 of 4), an indexed
  one with gl_DrawID and a 1200-byte stride (count 9 clamped to 2), and a count of 0.
  Pixels wait for the Pi.

### 0010-maintenance9 (v13)

- VK_KHR_maintenance9: defaultVertexAttributeValue (0,0,0,1): vertex shader inputs without a
  vertex attribute are replaced with constants in the compiler (`va_missing_mask`) and keep
  an attribute record that reads nothing, so the VPM layout of the other inputs is unchanged.
  VK_QUERY_POOL_CREATE_RESET_BIT_KHR (pool reset at creation), devices with no queues, the
  queue-family ownership property (one family), image2DViewOf3DSparse false (no sparse).
  Bit operations on 8/16/64-bit integers: `tools/shaders/c_m9_bits.spvasm` (SPIR-V assembly,
  GLSL has no such overloads).
- M5 shim: `tools/m9.c` (features/properties, queue property, reset occlusion pool reads
  unavailable, a device without queues, a draw whose shader reads two unbound inputs). The
  timestamp-pool reset check and the pixels need the GPU (the shim reports every syncobj as
  signalled).

### 0011-copy-memory-indirect (v14)

- VK_KHR_copy_memory_indirect (indirectMemoryCopy; indirectMemoryToImageCopy not exposed):
  a driver compute shader, one 16x64-invocation grid per command, copies words (addresses and
  sizes are 4-byte aligned by valid usage).
- Barrier fix for all driver compute work (0007–0011): DRAW_INDIRECT, TRANSFORM_FEEDBACK,
  CONDITIONAL_RENDERING and COPY_INDIRECT stages now also count as compute in
  v3dv barriers, so a later job waits for the driver's compute jobs.
- M5 shim: `tools/copyind.c` (3 commands: 4 bytes, 0 bytes, 70000 bytes).
- The lane's shim tests now use a no-device shim built from this tree (scripts/vk14.sh builds
  it with the meson flags of src/util); with it `misc` passes (placed memory maps).

### 0012-legacy-extensions (v15)

- VK_EXT_shader_subgroup_vote, VK_EXT_shader_subgroup_ballot, VK_EXT_buffer_device_address
  (older forms of core functionality; SPIR-V capabilities follow from vk.xml).
  `tools/shaders/c_ext_ballot.comp` compiles a shader using ARB_shader_ballot / group_vote.

### 0013-descriptor-indexing (v19; opt-in until validated on the GPU)

- VK_EXT_descriptor_indexing and every Vulkan 1.2 descriptor-indexing feature (non-uniform
  indexing of all descriptor types, update-after-bind, partially bound, variable count,
  runtime arrays, update-unused-while-pending), limits 1<<20. **Advertised only with
  `V3DV_DESCRIPTOR_INDEXING=1`** until the Pi GPU runs pass, then on by default.
- Design (V3D 7.1, `devinfo.ver >= 71`): a binding goes bindless when it has
  UPDATE_AFTER_BIND or VARIABLE_COUNT, a buffer binding is PARTIALLY_BOUND, its array is
  larger than the 24 texture units, or the descriptor map is full. Everything else keeps the
  old descriptor-map path, so existing pipelines compile exactly as before.
  - Textures/samplers: the TMU takes the texture-state and sampler-state addresses straight
    from the descriptor BO (p0/p1 = address | config via the TMUC magic write). Non-constant
    indices are made uniform per lane group by nir_lower_non_uniform_access.
  - Images: `bindless_image_*` intrinsics, same TMUC route.
  - UBO/SSBO: 32-byte descriptors {address, range}; loads/stores/atomics become global
    memory ops with a bounds check against the range (out of range: loads and atomics 0).
  - Size queries: a 32-byte info block after each texture state record (width, height,
    depth, layers, levels, samples) answers txs/levels/samples/imageSize
    (`v3d_nir_lower_bindless_size.c`).
  - nir_lower_robust_access and the null-descriptor pass learned bindless images (they made
    a non-bindless `image_size` from a bindless handle; that crashed v17/v18).
- Hardware assumption still to prove on the Pi: which lane's value the TMUC register write
  takes. The non-uniform loop makes the handle uniform within each iteration, so any lane is
  right; a Pi probe (V3D_TMUC_REGISTER=1 path) checks it.
- Known limits: RGB32 texel buffers inside bindless arrays (the RGB32 txf lowering skips
  bindless handles); unnormalized-coordinate samplers through bindless handles.
- M5 shim: `tools/descidx.c` (64 SSBOs, 100 uniform texel buffers, 30 storage texel buffers,
  4096-variable-count UBO array with 32 allocated, all UAB + partially bound, written after
  recording; plus an update-after-bind inline uniform block from 0014).

### 0014-cull-distance-inline-uab (v20) and 0015 fixes

- shaderCullDistance (maxCullDistances 8): learned from Asahi's
  `agx_nir_lower_cull_distance.c`. The last pre-rasterization stage also writes
  (distance >= 0 ? 1 : 0) to noperspective varyings (VAR30/VAR31). A primitive is culled when
  that is 0 at all its vertices; for a linear quantity that means 0 at the fragment with zero
  ddx/ddy, so the fragment shader demotes there. Asahi reads plane coefficients; V3D uses
  FDX/FDY. Cost: up to 8 varying components when a shader writes cull distances.
- vk_nir merges gl_CullDistance into the CLIP_DIST0 array after the clip distances. 0015
  makes the cull lowering use `clip_distance_array_size`/`cull_distance_array_size` and fixes
  the fragment clip mask: it now counts only clip distances (it counted the whole array) and
  comes from the geometry shader when there is one (it always used the vertex shader).
- descriptorBindingInlineUniformBlockUpdateAfterBind: update-after-bind inline uniform blocks
  are read from descriptor memory when the shader runs (the uniform-stream copy is made at
  record time). Opt-in with 0013.
- M5 shim: `tools/cull.c` (4 quads, with and without a pass-through geometry shader).

### 0015-clock-derivatives-untyped (v21)

- VK_KHR_shader_clock (subgroup + device): V3D has no shader-readable timer, so a clock read
  is an atomic increment of a device-wide counter (`device->clock_bo`, QUNIFORM_CLOCK_ADDR).
  Monotonic for the device and so for each subgroup; unit = clock reads, high word 0.
- VK_KHR_compute_shader_derivatives + NV (quads and linear): QPU FDX/FDY work on lane quads
  in any stage; quad groups use nir_lower_compute_system_values'
  `shuffle_local_ids_for_quad_derivatives` (2x2 blocks into lanes 0 1 / 2 3, the same layout
  as the fragment quad). Implicit-LOD sampling in such compute shaders follows.
- VK_KHR_shader_untyped_pointers: SPIR-V front end support (as lavapipe and panvk expose).
- M5 shim: `tools/cs2.c` (clock and both derivative groups), `c_untyped.spvasm` compile.

### 0016-gpu-fixes (v23), found by the first Pi GPU run (v21)

- Multi-viewport emulation never ran: the activation test read `info.outputs_written`,
  which is not gathered at that point. Now it looks for a VARYING_SLOT_VIEWPORT output.
- robust2 point size and varyings were shifted by one: lower_robust_vertex_input called
  nir_shader_gather_info after v3d_nir_lower_io, which dropped PSIZ from outputs_written,
  so the shader record left out the point size. It now only sets the sysval bits it adds.
- Compute derivatives in quads were wrong: `lower_cs_local_id_to_index` skips Mesa's quad
  shuffle. Our own `lower_quad_local_ids` pass maps lane l to quad l/4 (2x2).
- maintenance9 DEVICE_LOST (GPU hang, V3D_ERR_STAT 0x1000): with every VS input missing,
  no attribute record was read by the VS (GFXH-930). One record is now forced to be read.

### 0017-bc-emulation (v23): textureCompressionBC

- BC1–3 are native (TEXTURE_DATA_FORMAT_BC1/2/3). BC4/5/6H/7 have no hardware format.
  Each such image gets a *twin* image in the decoded format: RG(BA)8 UNORM/SNORM, RGBA16F
  for BC6H, RGBA8 or SRGB8_A8 for BC7. Views of the BC image open the twin.
- Copies into the BC image (buffer→image, image→image from uncompressed or same-format BC)
  first store the raw blocks into the BC image, then run a compute decode into the twin
  (`v3dv_bc.c`, internal CSD with a push descriptor set). The barrier code then treats a
  transfer source stage as compute as well.
- Decoders: rgtc.comp (BC4/BC5, own code, MIT). bc6.comp and bc7.comp are adapted from
  Granite (Hans-Kristian Arntzen, MIT); bitextract.h comes from Granite too. They are built
  to SPIR-V by glslang at Mesa build time.
- Limits: 2D images only, optimal tiling, no host image copy, no storage. Writes to the BC
  image other than copies (for example a render or clear) do not reach the twin; a
  compressed format allows neither.
- Tests: `tools/bc.c` uploads every BC1/4/5/6H/7 format through a buffer copy with two
  regions. It also copies BC7 from RGBA32UI and from BC7. Results are compared texel by
  texel with a CPU decoder. **Pi GPU v23: 855 checks, 0 fail.**

### 0018-bindless-tmuc-order-phi-fixes (v27): descriptor indexing on the GPU

- Invalid NIR in the bindless bounds-check lowering (`v3dv_pipeline.c`) and the
  transform-feedback lowering (`v3dv_xfb.c`): the zero for the out-of-bounds phi was built
  after `nir_pop_if`, so it did not dominate the phi. It is built before `nir_push_if` now.
  This fixed descidx comp 7 (an update-after-bind inline block read 0) and a compiler
  segfault in `nir_opt_remove_phis`.
- Non-uniform bindless lookups (`v3d_tex.c`). The TMU takes a texture/sampler/image handle
  written through the tmuc register from one lane. Inside the
  `nir_lower_non_uniform_access` loop, only the active lanes carry the current handle, so
  the TMU could use a stale one: descidx comp 1 read element 0 for every invocation.
  `vir_uniformize()` now ORs the active lanes' handle across all 16 lanes (inactive lanes
  contribute 0, four XOR shuffles). The handle config writes also come after the
  coordinate/parameter setup now.
- **Pi GPU v27: all 16 lane tests pass, descidx included (results/v27-pi.txt).**

### 0019-pipeline-binary (v29): VK_KHR_pipeline_binary

- One binary per pipeline: the serialized `v3dv_pipeline_shared_data` (the pipeline cache
  entry), keyed by the pipeline's blake3. Creating a pipeline from binaries works like a
  forced cache hit. `vkGetPipelineKeyKHR` makes a key-only dry run of pipeline init; with no
  create info the global key is the blake3 of the cache UUID. Structure of
  `v3dv_pipeline_binary.c` learned from radv (MIT): count/VK_INCOMPLETE semantics, the three
  sources (keys + data, an existing pipeline, a create info), NOT_ENOUGH_SPACE.
  pipelineBinaryInternalCache follows the default pipeline cache.
- Test `tools/binary.c`: 15 checks under the shim, **591 checks on the Pi GPU (v29), 0 fail**
  (dispatch from a binary, data round trip, keys, internal cache, missing-binary path).

### 0020-cooperative-matrix (v30): VK_KHR_cooperative_matrix

- `v3dv_nir_lower_cooperative_matrix.c` is lavapipe's `lvp_nir_lower_cooperative_matrix.c`
  (Red Hat, MIT), credited in the file: one lane per row, a vector of `CMAT_LEN` per lane.
  V3D subgroups are 16 wide, so v3dv lists 16x16x16 subgroup-scope matrices: f32, f16 with f32
  and f16 accumulators, u8/s8 with 32-bit accumulators. Compute only.
- maxCustomBorderColorSamplers 24 → 4096 (border colours live in each sampler state; there is
  no table). VKD3D-Proton asks for 2048.
- Test `tools/cmat.c` (4 shaders, D=A*B+C, column/row major, length()): 6 checks under the
  shim. Pi GPU run was cut by the Pi restart (coordinator, CMA change); to re-run.

### 0021-dynamic-rendering-unused-attachments (v31)

- Dynamic rendering keeps a render target for every colour slot (trailing NULL ones
  included), so a pipeline writing an output whose attachment is NULL has a target. M5 only.

### 0022-storage-write-without-format (v33): shaderStorageImageWriteWithoutFormat

- A store without a format is expanded into one formatted store per packing, picked at run
  time from the view's format: `QUNIFORM_IMAGE_FORMAT` for bound images, a new
  `V3D_BINDLESS_INFO_FORMAT` word in the descriptor info block for bindless ones
  (`v3d_nir_lower_image_load_store.c`). 33 packings: 32-bit, 16-bit float/unorm/snorm/int,
  8-bit unorm/snorm/int, 10:10:10:2 unorm/uint, 11:11:10 float. Those formats get
  `STORAGE_WRITE_WITHOUT_FORMAT` (images and texel buffers). DXVK and VKD3D-Proton use this
  for typed UAVs. M5 only; dEQP list `wwf` (image.*.without_format) queued for the Pi.

### 0023-clip-cull-input-attachment-index (v34): two dEQP failures

- dEQP clipping (v24 run): 28 fails, all `clip_cull_distance*`, i.e. clip and cull distances
  in one shader. `nir_merge_clip_cull_distance_vars` keeps gl_CullDistance as its own compact
  variable packed after the clip distances (location CLIP_DIST0 + n/4, location_frac n%4,
  own indices from 0). The cull lowering looked for the variable at CLIP_DIST0, found the
  clip array and gave up, so nothing was culled. It now finds the cull variable by its packed
  position. (Clip-only and cull-only cases passed.)
- dEQP `descriptor_indexing.input_attachment` (v27): `subpassLoad(data[nonuniformEXT(i)])`
  read nothing. The TLB input-attachment lowering used the decoration's
  input_attachment_index for every array element. It now adds a constant array index and
  leaves dynamically indexed loads to the texture path. (A dynamically indexed load of an
  attachment that is also being written in the same subpass would read memory, not the tile.)
- M5 v34 pass; both dEQP lists (`clipcull`, `descidx`) to re-run on the Pi.

### 0024-image-2d-and-sliced-views-of-3d (v35): Zink needs these

- VK_EXT_image_2d_view_of_3d (image2DViewOf3D, sampler2DViewOf3D) and
  VK_EXT_image_sliced_view_of_3d. Such a view sees one mip level, so its texture state
  describes that level as level 0 of a texture that starts at the first slice: base pointer
  at `v3dv_layer_offset(image, level, slice)`, minified size, level-0 tiling flags (UIF, XOR,
  UB pad) from that level, array stride = the level's slice size. Sliced storage views get the
  second texture state (as cube-array storage does) and imageSize().z = slice count, bound and
  bindless. Learned from panvk's storage view and lavapipe. dEQP list `view3d` for the Pi.

### 0025-shader-viewport-index-layer (v36): Vulkan 1.2 shaderOutputViewportIndex / shaderOutputLayer

- VK_EXT_shader_viewport_index_layer and the 1.2 features shaderOutputViewportIndex and
  shaderOutputLayer (Roadmap 2024, DXVK, VKD3D-Proton, Zink for GL's
  ARB_shader_viewport_layer_array). V3D only takes the layer and viewport from a geometry
  shader, so a VS that writes either gets the passthrough GS the multiview path already adds
  (generalised; it now also forwards gl_PrimitiveID, compact and location_frac outputs). The
  SPIR-V is scanned for Layer/ViewportIndex built-ins first, so other pipelines are unchanged.
  Same idea as honeykrisp's and panvk's lowering of VS layer output into a hardware-specific
  stage. tools/mviewport.c mode 2 (shaders/mvl.vert) checks a 4-quadrant pattern drawn by the VS
  alone; dEQP list `vplayer` for the Pi.

### 0026-vertex-input-dynamic-state (v39): VK_EXT_vertex_input_dynamic_state (V3D 7.x)

- DXVK, Zink and VKD3D-Proton use it to avoid pipeline variants per vertex layout; it is
  also the base of EXT_legacy_vertex_attributes. The attribute records are packed at draw time
  (`v3dX(pack_dynamic_vertex_input)` into the command buffer's state, once per pipeline or VI
  change) and the robustness uniforms read the same state. The compiler's format-dependent VS
  key bits become runtime: BGRA R/B swap is a bcsel on a new QUNIFORM_VA_SWAP_RB_MASK
  (both components are loaded), and inputs without an attribute get an empty record of an
  integer or float format by the shader input's type (new `int_inputs_mask` in the VS prog
  data), which the hardware fills with (0, 0, 0, 1). V3D 4.2 is left out: it keys a default
  attribute buffer on the formats. Design as in panvk/hk (driver-owned `vi` storage for the
  runtime). tools/vidyn.c: RGBA8 vs BGRA8 on one pipeline, offsets and strides, missing float
  and uint inputs, instance rate with divisor 2. dEQP list `vidyn` for the Pi.

### 0027-shader-atomic-float (v39): VK_EXT_shader_atomic_float and _float2 (32-bit)

- Buffer, shared and image float32 exchange (TMU moves the bits; R32_SFLOAT gains the
  storage-image atomic bit, as GL's OES_shader_image_atomic already relies on) and add, min,
  max as a compare-and-swap loop at the deref level before vars_to_ssa: an atomic read by
  cmpxchg(0, 0), then cmpxchg until the returned bits equal the expected bits. turnip and panvk
  expose exchange only; the loop is what lavapipe's and the GL drivers' emulation does.
  16/64-bit float atomics stay off (no 16/64-bit TMU atomics). tools/fatomic.c: 256
  invocations add 1.0 (every return value 0..255 seen once), add id, min, max, exchange and a
  shared-memory sum. dEQP list `fatomic` for the Pi.

### 0028-ubo-unsized-array-legacy-vertex-attributes (v42)

- VK_EXT_shader_uniform_buffer_unsized_array (as turnip, hk, nvk: UBO loads are TMU loads
  bounded by the buffer range, nothing depends on the block size).
  tools/ubounsized.c + shaders/ubounsized.spvasm index a UBO runtime array dynamically.
- VK_EXT_legacy_vertex_attributes on V3D 7.x, with dynamic vertex input: the fetcher reads any
  byte address and converts by the attribute format, so unaligned offsets/strides and a
  format type that differs from the shader type work as anv/turnip/nvk expose them;
  nativeUnalignedPerformance = false. tools/vidyn.c rows 6–7 (unaligned uvec4 at stride 18, a
  uint format read by a float input). dEQP list `legacyva`.

### 0029-extended-dynamic-state3-subset (v42): VK_EXT_extended_dynamic_state3

- Dynamic where the state is a field of a per-draw packet: polygon mode, provoking vertex,
  line rasterization mode (CFG_BITS), depth clamp, depth clip and depthClipNegativeOneToOne
  (7.x CFG_BITS Z clip/clamp mode, and the viewport Z transform now reads the runtime's
  value), sample mask (SAMPLE_STATE) and colour write mask (COLOR_WRITE_MASKS; software
  blending already leaves the mask to the hardware). The runtime holds static values too, so
  the packets always read the runtime state. Not dynamic: alpha to coverage/one, logic op,
  blend enable/equation (compiled into shaders with software blending), rasterization
  samples (job MSAA), stipple, conservative raster, sample locations
  (hardware). dynamicPrimitiveTopologyUnrestricted = false. tools/eds3.c: fill/line/point,
  last-vertex provoking and an R|A write mask on one pipeline. dEQP list `eds3`.

### 0030-depth-clamp-control (v42): VK_EXT_depth_clamp_control (7.x)

- A user-defined clamp range goes into CLIPPER_Z_MIN_MAX_CLIPPING_PLANES in place of the
  viewport's range (static or dynamic). dEQP list `dclamp` on the Pi will show whether the
  hardware applies that range only while clamping.

### 0032-multiview-geometry-shader (v46): multiviewGeometryShader

- v3dv runs multiview by replaying each draw once per view, with the view index as a uniform. A
  passthrough geometry shader writes gl_Layer = view index.
- With an application geometry shader, v3dv used to refuse multiview. Now the application's
  shader gets the same store before every EmitVertex (gs_write_view_index_layer). Its own
  gl_Layer writes are not allowed under multiview, so they cannot conflict.
- Geometry-shader uniforms are already re-emitted when the view index changes.
- tools/mvgs.c: viewMask 0b101 over 3 layers. The GS output and the FS gl_ViewIndex must give
  (10L+7, L, 5, 1) in layers 0 and 2, and layer 1 must keep its clear value. The pixel checks need
  the Pi GPU. dEQP list `mvgs`.

### 0033-texel-buffer-single-texel-alignment (v48): texel buffer views at any texel offset

- `uniformTexelBufferOffsetSingleTexelAlignment` and `storageTexelBufferOffsetSingleTexelAlignment`
  true (2 of the 8 gaps against VKD3D-Proton's feature-level 11_0 profile).
- The TMU needs a 64-byte aligned base. A view at another offset points its texture state at the
  aligned address below and is widened by the texels in between. The texel offset reaches the
  shader as a new uniform for bound descriptors and through the bindless info block for bindless
  handles; a compiler pass adds it to the texel coordinate (negative coordinates stay negative,
  so they stay out of bounds).
- tools/texoff.c + tools/shaders/texoff.comp (2 shim checks; values need the Pi GPU). dEQP list
  `texoff`.

### Quake II RTX 1.8.1 checklist (tools/q2rtx.c, Pi GPU v57 and v59: 40/40 pass)

Features Q2RTX enables (vkpt/main.c), all true by default:

| Item | Result | Where |
|---|---|---|
| descriptorIndexing, runtimeDescriptorArray | pass | 0013, default since 0034 |
| shaderSampledImageArrayNonUniformIndexing, shaderStorageBufferArrayNonUniformIndexing | pass | 0013/0018, default since 0034 |
| descriptorBindingPartiallyBound, VariableDescriptorCount, SampledImageUpdateAfterBind | pass | 0013, default since 0034 |
| samplerFilterMinmax (+ filterMinmaxSingleComponentFormats, FILTER_MINMAX on R32_SFLOAT/D32) | pass, minmax 198/198 on the GPU | 0035 |
| bufferDeviceAddress | pass | earlier |
| shaderFloat16 | pass (16-bit storage/int16: claude/upscale-fp16 lane) | earlier |
| robustBufferAccess, fullDrawIndexUint32, imageCubeArray, independentBlend, samplerAnisotropy, shaderStorageImageExtendedFormats | pass | upstream |
| shaderUniformBuffer/SampledImage/StorageBuffer/StorageImageArrayDynamicIndexing | pass | upstream + 0013 |
| pipelineStatisticsQuery, real counters | pass, pstats 72/72 on the GPU | 0037 |

Descriptor shape: the global set with no binding flags (COMBINED_IMAGE_SAMPLER x 8192 indexed
non-uniformly, 70 single storage images, 70 single combined samplers) is supported and read
correctly from one compute shader, and the same with UPDATE_AFTER_BIND | PARTIALLY_BOUND |
VARIABLE_COUNT (2048, even entries only). Limits it needs: maxPerStageDescriptorSamplers and
SampledImages >= 8278, StorageImages >= 78, maxPerStageResources >= 8396: all limits are 1 << 20
with bindless (0034), against radv ~8M, turnip 16M and anv's heap size. Ray queries are the
ray-tracing lane's (see the scope note at the top).

### 0034-descriptor-indexing-default (v49)

Descriptor indexing is on by default (V3DV_DESCRIPTOR_INDEXING=0 turns it off). With bindless
every per-stage and per-set descriptor limit is 1 << 20. RGB32 texel buffers in bindless arrays
and unnormalized samplers through bindless handles (the sampler slot's P1 word is OR'd into the
handle) close the two gaps the first GPU run found.

### 0035-sampler-filter-minmax (v51): samplerFilterMinmax

VK_EXT_sampler_filter_minmax / Vulkan 1.2 samplerFilterMinmax on 7.x. The hardware has no
reduction mode (checked on the Pi, R-0668, tools/hwprobe.c v59): the 7.1 Sampler State has no
such field and its only unassigned bit (63) and the Texture Shader State's (57, 133) change
nothing; TMU ops 0-7 and 11-14 for a lookup hang it and 8-10 are the read atomics. So the shader
does it, like the GL lane (0054/0056): the sampler slot is 64 bytes (state, P1 word, reduction
word, a nearest-filter copy of the state, LOD bias, LOD clamp), and the pass
`v3d_nir_lower_sampler_reduction.c` replaces a lookup by a branch on the reduction word: mode 0
is the original lookup; MIN/MAX fetch the corners of non-zero weight of the level(s) with the
nearest state and reduce (cube faces, bias, clamp and implicit LOD through a LOD query).
Dynamically indexed lookups go bindless so the slot can be read at run time.

Open: the pass loses the device in the 8 dEQP descriptor_indexing.sampler_*in_loop* cases
(fragment shaders, implicit LOD inside a loop); with the pass off (V3DV_MINMAX_DEBUG=1) they pass.
Being bisected with the 0038 debug bits.

### 0036-texel-offset-after-robustness (v52)

`v3d_nir_lower_texel_buffer_offset` now runs after nir_lower_robust_access: robustness checked
coordinates that were already shifted by the texel offset (texoff imageLoad/Store 37-39 on the
GPU). texoff 133/133 on the Pi.

### 0037-pipeline-statistics-query (v55): pipelineStatisticsQuery with real counts

All 11 statistics. The 7.1 performance counters (v3d_performance_counters.h) count quads, cycles
and binned primitives for a whole job, with no shader invocation or input-assembly counts, so
they cannot give per-query Vulkan statistics; the counts come from the shaders and the draw
calls:

- each query has a 64-byte record in the pool BO (word i = statistic bit i, word 15 the
  availability); shaders add with a subgroup reduction and one atomic per subgroup through the
  uniform QUNIFORM_PIPELINE_STATS_ADDR(bit), which is 0 when no query is active, the statistic
  is not enabled, or the work is the driver's own (meta operations, internal compute);
- vertex shader invocations in the coordinate (binning) shader, geometry shader invocations and
  primitives in the binning GS (its primitives are also clipping invocations and primitives),
  fragment shader invocations (non-helper lanes), compute shader invocations;
- input-assembly vertices and primitives, and clipping counts without a GS, from the draw
  parameters: added at record time for direct draws, by a driver compute op at query end for
  indirect draws (the xfb compute shader gained STATS_RESET, END and COPY ops);
- the fragment shader stays early-Z when the statistics atomic is its only memory write.

Limits: primitive restart is not subtracted from IA primitives; clipping primitives equal clipping
invocations (no clipper output count); secondary command buffers and
vkCmdDrawIndirectByteCountEXT are not counted; no tessellation statistics until the hardware
tessellation lane (claude/pi5-hw) lands. PTB-primitives-binned could later give the post-clip
count.

### Min/max DeviceLost: fixed (v62)

`sampler_in_loop` lost the device with the reduction branch in a loop (bisect: the slot
load alone passed, the branch body did not). v62 does the reduction with one gather
(`textureGather` at an explicit level, component 0) per level instead of four nearest
lookups, which is much smaller code: samploop 18/18 at every V3DV_MINMAX_DEBUG value
including 0, gatherlod 18/18 (gather at an explicit level matches at levels 0, 1, 2),
minmax 198/198, q2rtx 40/40, pstats 72/72 on the Pi. The pass is C++ since v63
(`v3d_nir_lower_sampler_reduction.cpp`). hwprobe v62: TEXTYPE 48 decodes the test block exactly
as the BC1 reference; 49 and 50 give the same colours with BC2/BC3-style alpha (no
reference for those yet), consistent with R-0668's native BC1–3.

### 0038-debug-hw-probe (v58, debug only)

Environment hooks, inactive unless set: V3D_HWPROBE_SAMPBIT / TEXBIT (set one state bit),
V3D_HWPROBE_TEXTYPE (read an RGBA32UI view as another texture type, 4x4 per texel),
V3D_HWPROBE_TMUOP (op of regular lookups), V3DV_MINMAX_DEBUG (bisect bits of 0035) and
V3DV_DYN_EXPAND=1 (the old if-ladder for run-time indexed lookups). tools/hwprobe.c runs each in
a child process. Native BC4-7 (R-0668): codes 51-63 and 80-95 return 0 and 78/79 magenta; the
check against the native BC1-3 codes as controls is the next probe run.

### Native ray tracing plan (R-0667; after the Q2RTX checklist and the min/max DeviceLost)

Prior work found (learn from, don't redo): `~/Developer/Command-OS/components/mesa/ray-query/`
has an experimental V3DV ray-query patch set on Deckard Mesa 4e819fca (0002-v3dv-ray-query:
Lavapipe's MIT traversal and inline-query state machine in the V3D compiler, low 32-bit
addresses; 0005-compute-build: a C++ device builder, leaves in primitive order, two-child tree).
It never ran on the Pi GPU (DRM shims only, zero submissions) and is gated behind
`COMMAND_MESA_COMPUTE_AS=1`. The Windows/macOS `compute/` layer (VK_LAYER_COMMAND_compute) is
the working reference for traversal layout, node sizes and Q2RTX behaviour.

Plan, native in V3DV, default on, no layer, no CPU work:
1. **Acceleration structures** (VK_KHR_acceleration_structure + deferred host ops): Mesa's
   common `vk_acceleration_structure` builder (LBVH/PLOC compute shaders, used by radv, anv,
   turnip, nvk, lavapipe) for the IR, and a V3DV encode compute shader (C++ NIR builder)
   that writes the traversal layout. Lavapipe encodes on the CPU, so that step is new.
   Risks on V3D 7.1, to probe first: `morton_sort.comp` spins across workgroups
   (forward-progress), `hploc` uses 64-bit keys and atomics (pick LBVH/PLOC, or lower
   64-bit atomicMin in NIR for internal shaders), int8/int16/fp16 types in builder shaders
   (lowered internally; the fp16 feature itself is claude/upscale-fp16's), subgroup ballot
   and clustered ops at V3D_CHANNELS = 16.
2. **Ray query** (VK_KHR_ray_query): NIR lowering after Lavapipe's
   `lvp_nir_lower_ray_queries.c` and radv's software box/triangle tests (`emulate_rt`),
   moved to C++ (R-0663); full descriptor support (arrays, bindless) unlike the earlier
   subset.
3. **Ray tracing pipeline** (VK_KHR_ray_tracing_pipeline, maintenance1, position fetch):
   one compute kernel per pipeline with the shader groups inlined, as
   `lvp_ray_tracing_pipeline.c` does; SBT reads through device addresses.
4. Checks: dEQP-VK.ray_query.* and ray_tracing_pipeline.* in under-20-minute parts, a
   Q2RTX-shaped probe, then Quake II RTX on the Pi under Command OS r26.

### 0039-acceleration-structure (v70, opt-in `V3DV_RT=1` until it passes on the GPU)

Step 1 of the plan. VK_KHR_acceleration_structure and VK_KHR_deferred_host_operations on
V3D 7.x with descriptor indexing, all built on the GPU:
- Mesa's common builder (`vk_acceleration_structure`, LBVH/PLOC; `with_bvh` now includes
  broadcom) makes the IR; V3DV shaders in `src/broadcom/vulkan/bvh/` do the rest:
  `init.comp` (IR header), `encode.comp` (2-wide layout of `v3dv_bvh.h`: 64-byte header,
  56-byte boxes, triangle/AABB/instance leaves; instances get world-to-object inverses),
  `copy.comp` (clone, compact, serialize with UUIDs and the instance list, deserialize with
  the pointers patched), `fill.comp` (`cmd_fill_buffer_addr`).
- `cmd_dispatch_unaligned` is native: whole groups, then the last group with a smaller CSD
  workgroup size (the hardware masks the rest), `v3dv_rt_dispatch_unaligned`.
- V3DV buffers are not `vk_buffer`s, so V3DV creates the structures itself (device address
  from `GetBufferDeviceAddress`, VkBuffer kept for descriptors and queries). Found by
  reading, before any GPU run: the common create would have read garbage addresses.
- Descriptors: a storage-buffer descriptor on the header's `self_ptr` (8 bytes).
- Property queries (compacted size, size, serialization size, bottom-level pointers) are
  pipeline-statistics records with one value, written on the GPU by the stats driver op
  from the header (`v3dv_cmd_buffer_as_property_query`).
- New code is C++ (`v3dv_acceleration_structure.cpp`) and GLSL; the C edits are hooks.
- `tools/rtbuild.c`: builds an indexed two-geometry triangle BLAS, an AABB BLAS and a TLAS
  of 3 instances, clones, serializes, deserializes and queries, then walks every structure
  on the CPU (each leaf once, boxes contain children, inverse transforms, sizes, UUIDs).
  M5 shim v70: records and compiles every builder shader through the V3D compiler, 6/6.
  Pi GPU: pending (v70 run queued).
- Not yet: host (CPU) builds and copies (`accelerationStructureHostCommands` false), the
  indirect build, update builds.

### 0040-ray-query (v72, opt-in `V3DV_RT=1` with 0039)

Step 2 of the plan. VK_KHR_ray_query (`rayQuery`) in the shader, `v3dv_nir_ray_query.cpp`:
- Lavapipe's traversal, watertight triangle test, AABB/instance handling and query state
  machine (`lvp_nir_ray_tracing.c`, `lvp_nir_lower_ray_queries.c`, MIT), ported to C++;
  V3DV shares Lavapipe's node layout, so the changes are the 64-byte header (root node
  at 64), 32-bit global addresses for V3D's TMU (`gload`) and the 53-entry stack in
  scratch (V3D lowers large temporary arrays to scratch).
- Descriptor operands: spirv_to_nir gives a 64-bit `load_vulkan_descriptor`; the pass
  rebuilds the chain as a storage-buffer descriptor (the layout already stores AS
  bindings as storage buffers) and loads the 8-byte `self_ptr`; arrays and reindexing
  work the same way. `OpConvertUToAccelerationStructureKHR` addresses pass through.
- Runs in `preprocess_nir` before the variables are lowered.
- Check: `tools/rtbuild.c` + `shaders/rayquery.comp`: 1776 rays straight down through
  the TLAS (two triangle instances, one AABB instance, one scaled), non-opaque
  triangles confirmed and AABBs intersected in the shader, compared ray by ray with a
  CPU brute force (type, t, custom index, primitive and geometry index). M5 shim v72:
  the shader compiles through the whole V3DV pipeline, rtbuild 7/7. Pi GPU: queued.

### Pi GPU v87 (0001-0047, r26, one lock hold): ray tracing runs on the GPU
- rtbuild 39/39 and rtbuildbig 39/39 (3000-triangle BLAS: 2999 internal nodes, depth 13; every
  structure walk, copy, serialize/deserialize, the three property queries and 1776 ray queries
  against a CPU brute force, 0 wrong); rtpipe 12/12 (direct, indirect and indirect2 traces of
  2640 pixels each, 0 wrong). So 0039-0043 work on V3D 7.1; still opt-in (V3DV_RT=1) until dEQP
  ray_query/ray_tracing run.
- q2rtx 40/40, minmax 198/198, samploop 18/18 lost 0, pstats 72/72, fp64 2048/2048, descidx 8,
  misc 25, texoff 133. No GPU reset during the run.
- Godot 4.8 (~/claude-pi/bin/godot, scripts/godot-fplus.sh): on the kit "Vulkan 1.4.370 - Forward+";
  on the system driver "less than 48 textures per stage ... fallback to the Mobile renderer".
  Both rc 0 after 90 frames.

### 0041-ray-tracing-pipeline (v83, opt-in `V3DV_RT=1`)
- VK_KHR_ray_tracing_pipeline + VK_KHR_ray_tracing_maintenance1 in `v3dv_ray_tracing_pipeline.cpp`
  (C++ port of Lavapipe's lvp_ray_tracing_pipeline.c): all stages of a pipeline are inlined into one
  compute kernel; group handles are 32 bytes (first word a process-wide index); the RT bind point has
  its own pipeline and descriptor state; a trace saves the compute state, dispatches and restores it.
  Traversal shared with ray query in `v3dv_nir_rt.h`.
- Limits (lifted by 0051 below, except the fixed stack size): maxRayRecursionDepth 1 (traceRay works
  in raygen only; in closest-hit/miss/callable it does nothing); callables from raygen/closest-hit/miss,
  not from a callable; no pipeline libraries (LIBRARY flag returns FEATURE_NOT_PRESENT); no
  capture/replay handles; stack size fixed at compile time. Indirect traces use a grid-stride loop over 512 workgroups (V3D's indirect CSD reads raw counts).
- tools/rtpipe.c (+7 shaders): raygen, 2 miss, triangle and procedural hit groups (any-hit ignores
  every third box), a callable reading its shader record; direct, indirect, indirect2 traces; per-pixel
  CPU reference. M5 shim v83/v86: rtpipe 9/9 (compiles the combined kernel through V3D). Pi GPU: pending.

### 0042-v3dv-bvh-lbvh-only (v84): the Pi GPU hang in builds (v72 rtbuild DEVICE_LOST)
- v72 on the Pi: rtbuild lost the device in its first build (dmesg "Resetting GPU for hang" at
  22:42:52, the file time of rtbuild.gpu.out; V3DV did report VK_ERROR_DEVICE_LOST).
- Cause: the common builder picks PLOC for BLASes with more than 4 leaves; ploc_internal.comp has
  `local_size_x = 1024` (PLOC_WORKGROUP_SIZE) and its workgroups spin on each other (fetch_task).
  V3D runs at most 256 invocations per workgroup. V3DV's get_build_config now turns PLOC/H-PLOC into
  LBVH (Morton order, bottom-up merge by atomics, no spinning).
- tools/rtbuildbig.c = rtbuild with 3000 triangles, so the Morton sort runs several workgroups that
  wait on each other's done counters across the GPU (atomics, so coherent at L2T). Pi GPU: pending.

### 0043-v3dv-rt-branchless-bounded-loads (v86)
- From Codex's ray-query work (~/Developer/Command-OS/components/mesa/ray-query, patches 0001 and
  0004, read only): box tests pick and order the two children with bcsel (no if/else, no temporaries),
  and each node type loads only its own bytes (AABB 32, triangle 44, box and instance 56) instead of
  56 for all. Same results by construction (ties keep child 0, NaN boxes inactive). Shim v86: rtbuild
  7/7, rtpipe 9/9, q2rtx 37/37.

### 0044-0046: other lanes' patches stacked (v87)
- 0044 = claude/upscale-fp16 472d002 `0039-v3d-half-float-pairs.patch` (applies unchanged on 0043).
- 0045 = claude/pi5-perf 069a54c `0002-broadcom-pack-whole-batch-workgroups-into-supergroup.patch`
  (unchanged). 0046 = its 0001 (constant propagation before nir_opt_idiv_const), re-anchored: the
  upstream context line moved in this tree's vir.c (same two passes, same place before idiv_const).

### 0047-fp64-small-width-conversions (v87): f64 <-> 16-bit conversions
- The fp16 lane's 16-bit dEQP subset found 5 failures, all in this lane's fp64 emulation (0002):
  fconvert.float64_to_float16[_no_storage] crashed (unknown NIR ALU op: soft-fp64 has no f64->f16),
  float16_to_float64[_no_storage] and convertstof.int16_to_float64 were wrong.
- v3dv_fp64.cpp now lowers them before the library: 8/16-bit -> f64 widen to 32 bits first (exact);
  f64 -> f16 narrows to f32 with round-to-odd (truncate + sticky bit; overflow -> largest odd float,
  underflow -> signed 0, NaN/inf kept) and then converts with the instruction's own rounding, which
  is a single correct rounding; f64 -> [iu]8/16 goes through 32 bits. dEQP list `f64f16`. Pi: pending.

### 0048-global-priority-levels (v88, Pi run on v89): VK_KHR_global_priority for OpenXR (Monado asks for REALTIME)
- Before (Pi5-next base, also prefix-next): any level but MEDIUM failed vkCreateDevice with
  INITIALIZATION_FAILED, so Monado never got the NOT_PERMITTED it falls back on.
- Now (v3dv_priority.cpp): LOW and MEDIUM are accepted; HIGH and REALTIME need CAP_SYS_NICE
  (capget), otherwise VK_ERROR_NOT_PERMITTED, the rule amdgpu/i915 kernels enforce for RADV/ANV.
  queueFamilyGlobalPriority lists LOW, MEDIUM, HIGH, REALTIME.
- What the GPU does: nothing differs. The v3d uAPI (include/drm-uapi/v3d_drm.h) has no priority
  parameter and the kernel's drm_sched entities all run at DRM_SCHED_PRIORITY_NORMAL; giving the
  levels a real effect needs a kernel change (a context priority param), not made here.
- Checks: Khronos lane's gprio (read only, ~/claude-khronos/openxr/gprio) and dEQP list `gprio`
  (device_init.create_device_global_priority*, global_priority_query*). Pi: queued.

### 0049-workgroup-explicit-layout-scalar (v89)
- workgroupMemoryExplicitLayoutScalarBlockLayout = V3D 7.x, the same rule as scalarBlockLayout
  (shared memory goes through the TMU like SSBOs; 7.1 does not wrap vector accesses at 16 bytes).
  dEQP list `wmel` (explicit-layout cases without .zero., a third of the scalar ones, a tenth of
  the rest). Pi: queued.
- Not fixed, recorded: the perf lane's 2,229 "No compatible memory type" NotSupported in
  workgroup_memory_explicit_layout.zero.* come from MemoryRequirement::HostVisible | Cached
  (vktComputeWorkgroupMemoryExplicitLayoutTests.cpp:162). V3DV has one memory type
  (DEVICE_LOCAL | HOST_VISIBLE | HOST_COHERENT, write-combined); the v3d uAPI maps BOs WC only.
  A HOST_CACHED (non-coherent, flush/invalidate) type needs cached CPU mappings: the video lane's
  udmabuf type (v3dv_video_mem.cpp, DMA_BUF_IOCTL_SYNC) is the route to generalise. Open.

### 0051-ray-tracing-recursion-libraries (v101/v103, opt-in `V3DV_RT=1`)
- Two kernel shapes in `v3dv_ray_tracing_pipeline.cpp`. Inline (as 0041) when nothing recurses
  (chit/miss trace no rays or maxPipelineRayRecursionDepth is 1, callables neither trace nor call).
  Otherwise a scheduler: nir_lower_shader_calls splits raygen/chit/miss/callable stages at each
  traceRayEXT/executeCallableEXT into resume parts (live values spilled to the frame; 8/16-bit spills
  widened to dword read-modify-writes, V3D scratch is dword-granular); the kernel loops over one part
  or the traversal (any-hit/intersection inlined there) per iteration by an id in a register. A call
  stores (resume id, ray depth) in a 16-byte slot at the end of the caller's frame; a returning
  chit/miss/callable continues at the id below its frame. Every ray/hit built-in of a calling stage
  is read at its entry, so it survives nested traces. `V3DV_RT_SCHED=1` forces the scheduler (to run
  rtpipe through it on the Pi); `V3DV_RT_STATS=1` prints the kernel shape.
- maxRayRecursionDepth 31: the scheduler kernel is the same size for any depth, only the scratch
  stack grows (raygen + depth x largest hit/miss/traversal frame + max(8, depth + 1) x largest
  callable frame). A trace at depth maxPipelineRayRecursionDepth (undefined) and any call whose frame
  would not fit (more than that many callables on the stack) do nothing. Shim measurements
  (rtpipe2's raygen/miss/recursive chit; QPU instructions, create time on the M5):
  depth 1 inline 969 instr, 0 spills, 14 ms; scheduler depth 2/3/8/31: 1393/1393/1393/1398 instr,
  36 TMU spills, ~85 ms, spill BO per lane 7.8/9.1/15.5/44.9 KB. Inlining per level would add a
  traversal + every chit/miss per level (about another 900 instructions each, and k^depth copies for
  k traceRay sites): not practical past 2. Tried and dropped: passing the ray through the slot with the
  per-iteration state undefined at the loop top (v102: 1690 instr, 43 spills, worse).
- Any-hit no longer compiles against the pipeline's intersection frames: it runs at sp + the largest
  intersection frame and finds its hit attributes and payload below it. So stage NIR is
  pipeline-independent: VK_KHR_pipeline_library is exposed; library pipelines keep their stages' NIR
  and groups (handles too; a v3dv_pipeline with no kernel), a linking pipeline imports them after its
  own groups and builds the kernel. VkRayTracingPipelineInterfaceCreateInfoKHR accepted (unused).
- rayTracingPipelineShaderGroupHandleCaptureReplay: the capture data is the handle (a device-unique
  index); a replayed handle is reused and moves the allocator past it, so new handles never repeat
  it. Mixed stays false (a new handle made before a replay could equal the replayed one).
- vkGetRayTracingShaderGroupStackSizeKHR: each stage's frame in the kernel; the stack is sized when
  the pipeline is built, vkCmdSetRayTracingPipelineStackSizeKHR changes nothing.
- tools/rtpipe2.c (+5 shaders): chit recursing to depth 3 (a miss at any level, payload combined per
  level, built-ins read after the nested trace), the same at depth 2 (the level-2 trace does nothing),
  callable 0 calling callable 1 (shader records of both), a library + linking pipeline, capture/replay
  round trip (handles equal, later handles fresh); CPU reference per pixel under VKT_GPU=1. rtpipe's
  library check now expects success. M5 shim: rtpipe2 19/19, rtpipe 9/9 (also 9/9 with
  V3DV_RT_SCHED=1), all 33 SHIMTEST rc=0. Pi GPU: pending (rtpipe2, and rtpipe with V3DV_RT_SCHED=1).

### GPU resets in this lane's dEQP runs (coordinator, 2026-12-19)
- dmesg resets 18:59:08-19:45:27 (Pi time) match, to the second, the part-N.qpa end times of the
  v48/v49/v51/v52 `descidx`/`dicore` runs; the cases are descriptor_indexing.sampler_in_loop*,
  sampler_after_bind_in_loop* (_lifetime, _with_lod): the min/max-reduction-sampler DeviceLost of
  0035, fixed in v62 by the gather path (v62 descidx dEQP 115/115 Pass; samploop 18/18, lost 0).
- 22:42:52 = v72 rtbuild (PLOC, above). Pairs at 21:41-21:44 and 22:38-22:42 overlap other lanes'
  lock holds and v62 runs that reported no loss; not attributed.
- V3DV already turns a reset into VK_ERROR_DEVICE_LOST (check_status reads
  DRM_V3D_PARAM_CONTEXT_RESET_COUNTER; Pi5-next base), checked in vkQueueWaitIdle, vkWaitForFences,
  semaphore waits and query waits.

### Parked: zero divisor (not in `series`, untested)

- `patches/parked/zero-divisor.patch`: `vertexAttributeInstanceRateZeroDivisor`; a divisor
  of 0 uses the largest hardware divisor (0xffff), which is only right for the first 65 535
  instances of a draw. Parked by the coordinator on 2026-12-18 for the Quake II RTX descriptor
  indexing work; needs a test before it joins the series. dEQP list `zdiv` is ready.

### 0031-linear-modifier-sampled-storage (v45): gamescope scanout ("modifiers.size() > 0")

Coordinator report: gamescope's Vulkan scanout path asserted `modifiers.size() > 0` on the Pi
(2560x1440 HDMI, vc4 card2). Cause, found with tools/modprobe.c on v42 (results/v42-modprobe-m5.txt)
and gamescope's rendervulkan.cpp (read only, ~/Developer/Command-OS/work/gamescope):

- The vc4 display controller scans out LINEAR only (V3D's UIF is not a KMS modifier there), so
  gamescope's candidate list for its output images is {LINEAR}.
- gamescope creates its output images with STORAGE | SAMPLED | TRANSFER_SRC (it composites with
  compute shaders), MUTABLE_FORMAT with the sRGB twin, exportable DMA-BUF, and drops every
  modifier for which vkGetPhysicalDeviceImageFormatProperties2 fails.
- V3DV listed LINEAR for all eight formats (XR24/AR24, XB24/AB24, XR30/AR30, XB30/AB30, and the
  8-bit sRGB forms) but with features 0xc980 only: COLOR_ATTACHMENT, BLEND, BLIT_DST and
  TRANSFER, with no SAMPLED and no STORAGE, because the V3D TMU reads and writes 2D images only
  when they are tiled. The image-format query then failed for every format, so the list was
  empty.

Fix. A DRM_FORMAT_MOD_LINEAR image that is sampled, stored to or used as an input attachment
(2D, 1 level, 1 layer, 1 sample, single-plane colour) now works like this:

- The GPU uses a tiled (UIF) copy in private memory.
- The memory the application binds, exports or imports keeps the linear layout. That is what
  vkGetImageSubresourceLayout and vkGetImageMemoryRequirements report, and it honours explicit
  plane layouts.
- The copy and the linear memory are synchronised at queue family ownership transfers:
  - release to VK_QUEUE_FAMILY_FOREIGN_EXT or EXTERNAL: tiled → linear, a TLB store;
  - acquire from them: linear → tiled, a TFU or TLB load; skipped when oldLayout is UNDEFINED.

Both ends of each copy get full barriers. gamescope makes exactly these barriers: it exports
its output images, and it imports client buffers, which are LINEAR on the Pi for the same reason.
This is the hand-off point RADV uses for DCC images.

What the driver now reports:

- LINEAR modifier features are the linear features plus the optimal features (0x40008000dd83,
  the same as UIF).
- The image-format query succeeds with maxArrayLayers 1, maxMipLevels 1 and importable and
  exportable DMA-BUF memory.
- Plain VK_IMAGE_TILING_LINEAR is unchanged.
- WSI images are excluded. On the Pi they are presented through the prime blit anyway.

Cost: one 2560x1440 copy per exported frame, and one per imported client buffer each use.
Not handled: transfers recorded with vkCmdWaitEvents2, and host access to the linear memory
without an ownership transfer.

Upstream reference: v3dv's existing tiled shadow for sampling linear images (Android preview,
mesa#9712). It copies at every descriptor bind and is read only, so it cannot carry compute
writes. This patch adds the RADV-style transfer copies.

tools/modprobe.c:

- lists the modifiers of the eight formats and checks LINEAR with COLOR_ATTACHMENT, SAMPLED and
  both TRANSFER bits;
- checks the image-format query (DMA-BUF, usage COLOR_ATTACHMENT | SAMPLED | TRANSFER_SRC/DST);
- creates gamescope's exact output image (the SCANOUT line: modifier LINEAR, rowPitch 10240,
  14745600 bytes);
- has compute write a pattern, releases the image to FOREIGN and checks the mapped linear
  memory;
- writes the linear memory from the CPU, acquires the image from FOREIGN, copies it to a buffer
  and checks that.

The pixel checks need the Pi GPU, and gamescope itself must be re-run on the Pi. dEQP list
`modlin` covers drm_format_modifiers.

On the M5 (v45, noop shim): every query passes and the image records and submits, 38 checks
with 0 failures. On v42 the same probe failed 12 checks.

## dEQP-VK targeted lists (Pi GPU, `scripts/deqp.sh RUN LIST`)

| Build | List | Cases | Pass | NotSupported | Fail |
|---|---|---|---|---|---|
| v24 | robust2 | 910 | 453 | 457 | 0 |
| v24 | deriv | 559 | 185 | 374 | 0 |
| v24 | drawcount | 518 | 390 | 128 | 0 |
| v24 | clip | 257 | 101 | 128 | 28 (clip+cull, fixed in 0023) |
| v27 | descidx (every 4th) | 28 | 27 | 0 | 1 (input_attachment, fixed in 0023) |

NotSupported reasons: robust2 write-without-format (192; 0022 adds it), image atomic int64
(162), storage MS images (96), GPL (7); deriv mesh/task (366), exclusive compute queue (8);
drawcount vertex_input_dynamic_state (48), zero divisor (44), shader_object (36). The v24
clock/cond/bc/xfb lists and mviewport were cut by the Pi restart.

## Pi GPU results v29 (0001–0019)

All 17 lane tests pass, 0 fails (results/v29-pi.txt): binary 591, bc 855, cond 516,
copyind 3, cs2 196, cull 2052, descidx 8, drawcount 514, drawparams 512, fp64 2048, lincopy
129, m9 39, misc 25, mviewport 1027, robust2 201, xfb 35, compile 20 shaders.

## Pi GPU results v27 (`scripts/pi.sh v27 …`, r26, 42→44 °C)

All 16 pass, 0 fails: descidx, drawparams 512, fp64 2048, misc 25, robust2 201, mviewport
1027, lincopy 129, xfb 35, cond 516, drawcount 514, m9 39, copyind 3, cull 2052, cs2 196,
compile 20, bc 855.

## Pi GPU results v23 (`scripts/pi.sh v23 …`, flock ~/claude-gpu.lock, r26, 39→41 °C)

All pass except two:
- mviewport: 32 fails. They are a test bug: the points sit exactly on the row 1/row 2 edge,
  so the tie rule may put them in either row. The test now accepts either row; to re-run.
- descidx (opt-in only): comp 1 (a non-uniform bindless texel-buffer fetch returns the data
  of array element 0) and comp 7 (an update-after-bind inline block reads 0). Not yet fixed.

Passing: drawparams 512, fp64 2048, misc 25, robust2 201, lincopy 129, xfb 35, cond 516,
drawcount 514, m9 39, copyind 3, cull 2052, cs2 196, compile 20, bc 855.

Test fixes made after v21 (all spec-allowed behaviour, each explained in the test):
- fp64 slot 3: denormal inputs may flush (DenormPreserveFloat64 = false).
- fp64 slot 4: fma is within 1 ulp of mul+add.
- fp64 slot 12: Mesa folds double(float(x)) to x.
- drawcount and cond used a 32-wide target for 64-wide point placement.

## M5 shim results v21 (0001–0015)

VKDUMP 1.4.370, 151 device extensions (152 opt-in). T1 PASS (wrong=0 total=6240), T2 PASS
(72 cases, 0 mismatches), T3a/T3b/T3c/T4 PASS, T5 identical, TESTS fail=0. SHIMTEST rc=0 for
all 15: drawparams, fp64, compile (20 shaders, 0 failed, incl. c_untyped.spvasm), misc,
robust2, mviewport, lincopy, xfb, cond, drawcount, m9, copyind, descidx, cull, cs2. The shim
has no GPU: these prove recording and compilation, not pixels. Opt-in profile gaps
(results/v21-optin-gaps.txt): Roadmap 2022 0, Roadmap 2024 0, LunarG 1.0–1.4 0, Roadmap 2026
15, Android 1 open + 2 platform. DXVK d3d9 baseline: only textureCompressionBC left.

## M5 shim results v15 (0001–0012)

VKDUMP 1.4.370, 147 device extensions. T1 PASS (wrong=0 total=6240), T2 PASS (72 cases),
T3a/T3b/T3c/T4 PASS, T5 identical. SHIMTEST rc=0: drawparams, fp64, compile (incl.
c_m9_bits.spvasm, c_ext_ballot.comp; the spvasm needed `%buf` in its entry-point interface,
rerun with scripts/shim.sh), misc (placed maps, now with this tree's shim), robust2,
mviewport, lincopy, xfb, cond, drawcount, m9, copyind. Profile gaps 65 (63 open, 2 Android
platform); reference-driver gaps 390 open. Game profiles (`profiles/games/`, copied from
the DXVK and VKD3D-Proton repositories): results/v15-gaps-games.txt. DXVK d3d9 needs only
descriptor indexing (5 features), shaderCullDistance and textureCompressionBC; d3d11 FL11_0
adds geometryStreams and tessellationShader.

## M5 shim results v10

`SHIMTEST` drawparams, fp64, compile (17/0), robust2, mviewport, lincopy (129 checks), xfb,
cond: rc=0. misc: rc=3 at the placed map, because v10's tests still used Codex's prebuilt
no-device shim, which ignores MAP_FIXED; from v11 the lane's tests use the shim built from
this tree (scripts/vk14.sh, scripts/shim.sh).

## Goal widened (coordinator, 2026-12-18)

"get everything working on them. not just the base features": the target is every feature,
extension and limit that Mesa's most complete drivers expose (RADV, ANV, NVK, turnip,
honeykrisp, lavapipe), natively or emulated. `scripts/refdrivers.py` lists the union of
their extensions and feature bits (from upstream Mesa main's sources) minus this build;
`results/vN-refgaps.txt` per build. v1: 170 extensions + 262 feature bits missing.

## Other lanes

- Vulkan Video (VK_KHR_video_*, decode queues, HEVC decode via rpi-hevc-dec V4L2) belongs to
  the Vulkan Video agent, branch `claude/pi5-vkvideo` (`components/mesa/pi5/vkvideo/`). It
  stacks on this series and keeps to video files and the queue-family hooks; shared changes
  it asks for are taken into this series. Those items are marked "other lane" in
  known-gaps.tsv.

## What is left (with reasons)

Profiles, opt-in build (descriptor indexing on): Roadmap 2022 0 gaps, Roadmap 2024 0, LunarG
1.0–1.4 0. Descriptor indexing becomes default once the full descriptor-indexing dEQP list is
clean on the GPU (one failure left before 0023).
- Android Baseline 2022: VK_KHR_android_surface and AHardwareBuffer are Android-only
  (platform); VK_GOOGLE_display_timing is already exposed by the common WSI when the instance
  enables VK_KHR_display (or with drirc vk_google_display_timing on Wayland/X11); the dump
  enables no surface extension, so it shows as missing.
- Roadmap 2026, hardware: 64 varying components (V3D VPM limit; needs 124/112), 6 sub-pixel
  bits (rasteriser; needs 8), 7680 maximum framebuffer/viewport (needs 8192), fragment shading
  rate (no coarse shading), maxGeometryOutputComponents 64.
- Roadmap 2026 FIFO_LATEST_READY: no Mesa WSI backend implements this present mode upstream
  (only the timing helper knows it); needs WSI work and a display to test.
- Next in this lane: maintenance10 (sRGB resolve control, needs GPU), mutable descriptors
  (VKD3D-Proton), vertex_input_dynamic_state and extended_dynamic_state3 (DXVK, Zink),
  shader_viewport_index_layer, legacy_vertex_attributes, texel-buffer single-texel alignment,
  customBorderColorWithoutFormat, zero divisor, image atomic int64, storage MS images,
  shader_object, GPL, pipeline statistics, tessellation.

## Pi

- Fan rule (owner, via the coordinator, 2026-12-18): the fan runs in automatic mode and is
  held at max only while testing, by wrapping each run in `command-fan-max -- …` inside the
  flock. `scripts/pi.sh` and `scripts/deqp.sh` do this; deqp.sh's private copy of run-list.sh
  has its own fan_max/fan_auto turned into no-ops, and the script refuses to run if the copy
  still contains sudo. No sysfs fan writes remain in this lane's scripts.

Free since 2026-12-19 ~00:00 UTC, shared through `flock ~/claude-gpu.lock`. Restarted by the
coordinator for the CMA change on 2026-12-19; nothing started there until it is back.

## 0052 VK_EXT_shader_long_vector (v111, shim only)
LongVectorEXT + OpTypeVectorIdEXT in spirv_to_nir (generic, new vtn_long_vector.c: long vectors held as
scalar arrays, ALU split into <=4-wide pieces), longVector on V3D 7.1, maxVectorComponents 1024 (spec
minimum). Test tools/longvec.c + shaders/longvec.spvasm (sizes 1..1024, spec-constant size). Not supported:
bfloat16 OpDot on long vectors, OpenCL ext-inst / debug printf with long-vector args. GPU run pending.

## 0053 min/max reduction footprint in one rolled loop (v112)
Found through Quake II RTX: with samplerFilterMinmax enabled, every filtered lookup carried the reduction
path, unrolled to 8 fetches x 4 level cases (3D) and flattened by peephole-select into always-executed
code: physical_sky.comp became 62,209 instructions, 687 spills, 74 s to compile on the M5 (minutes on the
Pi). Now levels are picked first (at most two) and per-corner dimensions fetch in one loop marked
dont_unroll; 2D keeps one gather per level (second only when needed). physical_sky: 16,704 instructions,
6.2 s on the M5. Q2RTX ray-query shaders 9.9 -> 7.4 s. tools/spvcomp.c compiles any compute SPIR-V
folder (layouts from the module's decorations) and times each pipeline; used with Q2RTX's shader_vkpt.
Remaining: the heavy shaders still walk all 5 compile strategies (494-602 spills each).

## 0054 bounded RT traversal (v113)
Traversal loop capped at 65,536 node visits per call (then ends with the hits committed so far), and a
full traversal stack (53 entries) drops the push instead of writing past the array. A malformed or
over-deep BVH can no longer hang the GPU or corrupt scratch. GPU run pending.

## 0055-0058 (kit v118, M5: VERDICT rc=0, 34 SHIMTEST rc=0; Pi run queued)
- 0055: 0047's f64 -> f32 round-to-odd step sent non-zero values below the float range to signed 0;
  rtp/rtn f64 -> f16 then gave 0 instead of half's smallest denormal. Now such values become the
  smallest odd normal float (sign | 0x00800001). Reported by the Intel GL lane (its generic
  nir_lower_fp16 version is coming; the nir_conversion_builder.h rtz fix comes with its commit).
- 0056: V3DV_RT_LAZY=1 experiment (box bounds loaded per child). No effect on Q2RTX spills
  (primary_rays 501:1111 either way): a single ray-query shader is ~980 instructions with 0 spills at
  2 threads; Q2RTX's 16-20k-instruction ray-query shaders spill from their own live state, not the
  traversal. Off by default; to be dropped.
- 0057: the video lane's vkvideo-on-vk14-0042.patch (memory type 2 = udmabuf HOST_CACHED, native
  timeline syncobjs, exportable-semaphore fallback FFmpeg needs). 3-way merged; 0050's submit check
  moved into its queue_submit_jobs.
- 0058: perf lane's vk-0001 cached GPU memory for all apps (Q2RTX ray-query mode needs
  HOST_VISIBLE|HOST_CACHED, propertyFlags 0xa).
- 0050 applies cleanly on Pi5-next alone (checked with git apply on the base commit).
- FFV1: with kit v103 FFmpeg never reached the GPU (no exportable timeline semaphores, software
  fallback, md5 = software). Its 11 SPIR-V modules were captured without GPU work under the no-op
  DRM shim with the video kit v25s (~/claude-vk14/ffv1/spv-shim on the Pi). v118 includes the
  semaphore fallback, so ffv1-repro.sh v118 (one-reset cap) is the real reproduction.

## 0059-0062 shared NIR fp16/f64 rounding (kit v119, M5: VERDICT rc=0, 34 SHIMTEST rc=0)
0059-0061 = claude/intel-gl 8283c2a components/mesa/shared-nir (sha256 d8cc8ed3, ee525ea1, daa90046):
generic round-to-odd f64 -> f16, the nir_round_float_to_float rtz sign fix, directed f64 -> f32.
0062: v3dv runs nir_lower_fp16_casts(nir_lower_fp16_split_fp64) before its own pass, which keeps only
the [iu]8/16 <-> f64 cases; 0047's float path and 0055 are superseded (helper removed). f64f16 dEQP
list on v119 queued.

## 0063 perf 0005, 0064 hardware tessellation, 0065 tessellation gaps (kits v122, v131)
- 0063 = claude/pi5-perf d746d67 0005 (has_control_barrier from the final NIR); include conflict only.
- 0064 = claude/pi5-hw d2b8243 hw-tess-delta.patch; tessellationShader on. Merge conflicts resolved in
  6 files (draw chunking with this lane's draw signature, xfb + tess binning outputs, passthrough GS kept).
- 0065: transform feedback from the TES as last stage; TES writing gl_Layer/gl_ViewportIndex through the
  passthrough GS; multiview with tessellation (multiviewTessellationShader = true); fixes: compiler crash
  on VS/TES writing gl_Layer, clip/cull distances dropped through a passthrough GS, FS clip planes from the
  TES. Limits: XFB together with TES layer/viewport (TES stays last for the capture); gl_PrimitiveID after
  a passthrough GS counts GS primitives. Test tools/tesslast.c (shim 10 checks; GPU run pending).
- v118 on the Pi GPU: all 13 tools pass (see logs); HOST_CACHED type 2 (0xa) reported; Q2RTX compiles on
  the Pi CPU: primary_rays 32.0 s, reflect_refract 24.7, physical_sky 22.7, indirect 21.3, instance_geometry
  13.7, direct 5.5.

## 0071 RA interference sweep: same code, less compile time (kits v141x, v142x, v143)
- v3d_ra_interference.cpp: the allocator's interference graph is built by a sweep over live intervals
  in start order instead of testing all n^2 temp pairs (20-25k temps in Q2RTX's heavy shaders); edges
  are added in exactly the old order, so ra_allocate sees the same graph. The per-block live-range
  extension (vir_compute_start_end) walks the set bits of live_in&defin / live_out&defout word by word.
- Proof: QPU disassembly of all 35 Q2RTX shaders identical v138 vs v143 (254740 lines, sha
  de00997c72aafa1e); experiment kits hashed the final code + uniforms: 7/7 and 35/35 identical.
- M5 shim spvcomp, medians of 3: primary_rays 9074 -> 6763 ms, reflect_refract 6389 -> 5070,
  physical_sky 6639 -> 5005 (about -20..25%). Per attempt: RA setup ~250 -> ~170 ms (4t), ~180 -> ~90 (2t);
  spill-graph updates ~600 -> ~120 ms per finished strategy. Pi timing not run yet.
- Not done (measured as small): reusing NIR across strategies (~60 ms of NIR per attempt); skipping the
  4t attempts needs a clique bound that includes uniform/reconstruct spills (~0.5 s, not proven safe yet).

## Adaptive-graph capability files (R-0681, R-0683)
- scripts/caps.py writes caps-KIT.graph (format: pi5-driver-source GRAPH_CAPS_FORMAT.md) and caps-KIT.json.
  Core tokens and limits from the GPU vkdump; feature tokens only with their dEQP list clean on the kit
  (scripts/caps-deqp.sh -> results/KIT/deqp-summary.json). driver_limits in the JSON lists everything
  that would take Godot 4.8 off its clustered path; each one is a driver limit to remove.
- results/v118/caps-v118.graph: vkdump from the Pi GPU, no dEQP evidence for v118 yet, so only core
  tokens. v118 predates 0064 (tessellation), so it still shows tessellationShader false.
- tools/godotcaps.c: guard on every limit/feature Godot's RenderingDevice checks (0034: 1<<20 sampled
  images, >=48), 19 checks; shim v143 pass, GPU run pending.
- MSAA 2x/8x: V3D rasterizes only 4x at fixed positions; standardSampleLocations=true (needed by
  VP_ANDROID_baseline_2022) requires standard 2x/8x positions that no subset of the 4x pattern gives,
  so a correct 2x/8x is not possible with standard locations; oversample modes 2/3 unprobed.

## 0072 RT pipelines cacheable: per-pipeline group handles (kits v144, v145)
- Shader group handles were device-unique counters compiled into the RT kernel as immediates, so every
  vkCreateRayTracingPipelinesKHR produced a different kernel and no cache (VkPipelineCache or disk) could
  hit. A pipeline that neither is a library nor links one now uses LOCAL_HANDLE | (group index + 1)
  (handles only need to be distinct within a pipeline: a binding table uses the bound pipeline's handles);
  libraries and pipelines linking them keep device-unique handles. Creation feedback reports the inner
  compute pipeline's cache hit.
- tools/rtcache (M5 shim, Q2RTX RT pipelines created twice through one VkPipelineCache): direct_lighting
  9.9 s -> 28 ms, reflect_refract 27.1 s -> 20 ms, primary_rays 28.7 s -> 24 ms, indirect_lighting 46.0 s
  -> 25 ms, every second create a cache hit. The SPIR-V->NIR + kernel build before the lookup is ~25 ms, so
  no pre-lookup is needed. rtpipe2's device-unique check became a determinism check (19/19).
- tools/spvreflect.h: SPIR-V binding reflection shared by spvcomp and rtcache.
- Pi scripts (R-0684/R-0686, runtime-dir rule): q2dbg runs the game in nested Gamescope (private
  XDG_RUNTIME_DIR, absolute WAYLAND_DISPLAY from plasmashell, limiter off; Gamescope keeps disable_tfu until
  the TFU fix); caps-deqp shows progress in a konsole; godot-fplus uses a private runtime dir. Not run yet.
- Pi compile profile (compile-prof v118): perf wrote empty files; the M5 phase timers are the profile.

## FFV1 hang and TFU review (2026-12-19, device-free)
- FFV1 1080p hang = kernel CSD timeout: v3d_csd_job_timedout (500 ms timer) only checks V3D_CSD_CURRENT_CFG4
  (batches left to dispatch); once all batches are dispatched, a workgroup still running at the next expiry is
  reset. FFV1 decodes a slice serially per workgroup, so 1080p slices trip it. Kernel fix (progress detection)
  handed to the hw lane. "Cannot allocate memory" in ffmpeg is a consequence of VK_ERROR_DEVICE_LOST.
- FFV1 shaders compiled like FFmpeg (VKT_NO_ROBUST=1, no robustness/nullDescriptor): 4.2k-11k inst, 2 threads,
  12-74 spills, 0.3-1.4 s compile each on the M5. The repro's 16 s/frame is likely compile (cache disabled,
  2-frame clips): GPU request queued (cache on + V3D_DEBUG=perf) for after the R-0687 run.
- TFU: disable_tfu comes from upstream Anatase gamescope e904bf8 (no symptom stated); never A/B-tested here.
  Paper review of meta_emit_tfu_job (7.1 IOC/IIS/ICFG packing matches gallium v3dx_tfu.c), copy_buffer_image_tfu,
  copy_image_tfu: no defect found. GPU A/B (test-present.sh with/without disable_tfu) queued for after the run.

## 0073-0077: ycbcr arrays, host memory, statistics in secondaries and tessellation, flrp fix (kits v147-v154, M5 shim only)

- 0073 VK_EXT_ycbcr_image_arrays, 0074 VK_EXT_external_memory_host on the
  V3D userptr ioctl (hidden until a kernel answers DRM_V3D_PARAM_SUPPORTS_USERPTR).
- 0075 pipeline statistics in secondaries that inherit them: a private
  one-query pool per secondary, added (STATS_ADD driver op) to the primary's
  active query where it is executed; tools/pstats2.c.
- 0076 tessellation statistics: binning TCS counts patches and, without a GS,
  the clipper primitives from its levels (ring layout B + 2I - 2, isolines,
  points, discards, inner-1 rule); binning TES counts evaluation invocations;
  patch lists count vertices / patchControlPoints. tools/pstess.c has hand
  computed counts for five level tables. The hardware primitive-count word
  (PRIMITIVE_COUNTS_FEEDBACK) is still to be probed; if exact it replaces the
  formula.
- 0077 fix: the fp64 lowering ran nir_lower_flrp(64), which sets
  shader_info.flrp_lowered, so the compiler's late 16/32-bit lowering was
  skipped and a 32-bit mix() in any shader with 64-bit ALU died in
  nir_to_vir ("Unknown NIR ALU inst: flrp"; Godot 4.8 Forward+ on v118 and
  v150). tools/flrp64.c reproduced it on v153 (rc=134, same message).
- Run: M5 shim (compile and record, gpu=0). Not run: any of these on the Pi
  GPU (R-0687 hold).

## 0078-0082: AS limit, primitives generated, mutable descriptors, nested command buffers, ASTC HDR (kits v155-v159, M5 shim only)

- 0078 maxPrimitiveCount raised to the spec minimum 2^29 - 1 (tools/rtlimits.c).
- 0079 VK_EXT_primitives_generated_query on the statistics counters (clipping
  invocations; rasterizer discard keeps binning, so it counts). Stream 0 only
  (primitivesGeneratedQueryWithNonZeroStreams = false). tools/pgquery.c.
  probes/primcount-probe.patch (off the series) + tools/primprobe.c dump the
  PRIMITIVE_COUNTS_FEEDBACK words per job for the GPU check of which word is
  "primitives generated" (gallium reads the "written" word).
- 0080 VK_EXT_mutable_descriptor_type (v3dv_descriptor_mutable.cpp): a binding's
  slot size (bo_size) is the largest of its type list; pool, layout support,
  variable counts, copies and the bindless stride use it. Shaders lower a mutable
  binding as the type they access; draw-time getters treat an element of another
  type as a null descriptor (v158 shim found the record-time crash this fixes:
  non-uniform texel-buffer indexing wrote uniforms for buffer elements).
  tools/mutdesc.c: four types in one array, plain and update-after-bind, copies.
- 0081 VK_EXT_nested_command_buffer (v3dv_cmd_buffer_nested.cpp): the CLE has one
  sub-list return address, so a render pass secondary executed in a secondary is
  copied in without its RETURN_FROM_SUB_LIST packets (any depth,
  maxCommandBufferNestingLevel = UINT32_MAX); outside a pass jobs are cloned as
  before. Sub-list BOs record their end; recycled BOs reset cl_branch_offset.
  tools/nested.c: depth 3 inside dynamic rendering (3000-draw inner BCL over
  several BOs), draws after a nested execute, and a nested fill outside.
- 0082 textureCompressionASTC_HDR (v3dv_astc.cpp): ASTC SFLOAT images keep their
  blocks (RGBA32UI texel per block) and an RGBA16F twin like the BC4-7
  emulation; each copy into them runs the hw lane's one-pass decoder
  (astc/astc_decoder_fast.comp from claude/pi5-hw fb9498a, COMMAND_ASTC_FAST,
  PACK 2, FP16) on the blocks the copy wrote, using vk_texcompress_astc's LUTs
  and layouts. tools/astchdr.c: HDR void-extent blocks via buffer and image
  copies. ASTC 3D blocks are not done (v3dv has no 3D block layout yet).
- Scoped, not done: VK_EXT_image_view_min_lod and shaderResourceMinLod need a
  shader LOD clamp (V3D has min LOD only in the sampler; d' = max(base +
  clamp(lambda, 0, q), minLod) per view): LOD query + bias, gated so ordinary
  shaders pay nothing. VK_EXT_non_seamless_cube_map needs shader emulation (V3D
  cube lookups are always seamless).
- Run: M5 shim (compile and record, gpu=0). Not run: any of these on the Pi GPU
  (R-0687 hold).

## Import cleanup on December 19

[0084](patches/0084-pipeline-import-ownership.patch) delays ownership of
decoded maps and variants until the shader assembly is ready, while
taking ownership of the buffer before mapping. The M5 [import tests](regressions/binary-tess/README.md)
checked simulated allocation, mapping and post-map failures twice,
with a successful retry of every pipeline. The diagnostic patch stays
outside the series. The development series now has 83 entries. The
historical 81-entry bundle stays pinned.
