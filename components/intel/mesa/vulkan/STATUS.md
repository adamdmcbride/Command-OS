# MacBookPro11,1 HasVK: Vulkan 1.4, every standard, natively (claude/intel-vk)

Target: Command OS MacBook, MacBookPro11,1, i5-4258U, Intel Iris 5100 (Haswell GT3, Gen7.5,
PCI 8086:0a2e), i915, HasVK. Owner: R-0667 (Vulkan 1.4, every feature of every standard,
natively), R-0668 (hardware first), R-0669 (the same on the Intel MacBook Linux). Pi equivalent:
`claude/pi5-vk14` (`components/mesa/pi5/vk14`), whose vkdump, gaps and reference-driver tools are
reused here unchanged (`tools/vkdump.c`, `tools/gen_vkdump.py`, `scripts/gaps.py`,
`scripts/refdrivers.py`, `profiles/` = KhronosGroup/Vulkan-Profiles c63d97f5).

## Base and build route

- Installed HasVK (the Iris session's): `~/.local/share/command-os/iris/mesa27-7fb148e3-native-v`
  on command-mbp, `libcommand_hasvk27.so`, Codex's: upstream Mesa 7fb148e3 + core27 +
  Command-HasVK-27 + iris19 On-N, `-O3 -march=haswell`.
- This lane's base: `/mnt/command-os/work/claude-elk/mesa` (M5 Lima guest) = native-v + the
  path-tracing session's `claude-hsw-l3-dc.patch`, copied with `cp -a` to
  `/mnt/command-os/work/claude-intel-vk/mesa` and committed there as git `9f8096d base-claude-elk`
  (lane patches are `git format-patch` on top, kept in `patches/`).
- Build: `scripts/build.sh` in the guest (cross x86_64 gcc 14.2 + Codex's Debian sysroot
  `/var/tmp/intel74/mbp/hardware/hasvk/sys`, Meson 1.7, native mesa_clc/vtn_bindgen2 from
  `hsw27/tool27`), same options as native-v, `ninja -j4` at nice 10.
- Runtime: private only. `~/claude-intel-vk/vN/` on command-mbp; `lib/libexpat.so.1` is the
  sysroot's expat 1.13 (the library needs `XML_GetCurrentByteIndex64`, which the system expat
  lacks). Every GPU run goes through `scripts/gpurun.sh` (Iris run.lock exclusive, cooling
  request shared, x86_pkg_temp guard: pause at 95 °C until 88 °C, kill own process group at 98 °C,
  timeout ≤ 1200 s).

## Builds

| Run | Stack | HasVK sha256 | On the Iris | Gaps (profiles / reference drivers) |
|---|---|---|---|---|
| v0 | base (native-v + L3) | 1723b683… | dump, all-features device OK; 1.4.370, 133 device exts (native-v identical: 133) | 149 / 396 (results/v0-gaps.txt, v0-refgaps.txt) |
| v1 | + patch 0001 (batch 1) | see results/v1 | subgrp 1281/0, b1img 19/0; 151 device exts; LunarG 1.4 0 gaps | results/v1-gaps.txt |
| v2–v8 | fp16, bindless samplers and descriptor-indexing work in progress | — | v3 fp16 374 fails (compare/f2i read raw half bits); v4–v8 fp16n 356 fails (narrowed fp compares read the widened result as W); v7 dix 64 fails (submit-time UAB relocs); fixed in turn | — |
| v9 | + 0002 + shared/elk-gfx7-hf-fallback.patch | 372e0ec7… | fp16 3074/0, fp16n 2561/0, dix 257/0, bsamp CS 200/0, subgrp 1281/0, b1img 19/0; bsamp VS 200 fails, vsamp8 VS 6/8 fails (vec4 sampler header bug, fix pending); max 55 °C | results/v9-gaps.txt: roadmap 2024 own gaps 0 (was 1), roadmap 2022 12 (was 18) |
| v11 | v9 + shared/elk-hsw-vec4-bindless-sampler.patch | 294b3aaa… | all pass: bsamp 400/0 (compute + vertex shader, 200 bindless samplers), vsamp8 16/0, fp16 3074/0, fp16n 2561/0, dix 257/0, subgrp 1281/0, b1img 19/0; max 65 °C | as v9 |
| v12 | v11 + 0003 (200 per stage, 1800 per set) | e0e1140e… | bt200 602/0 (200 sampled images, 199+1 SSBOs, 200 UBOs in one compute stage, each value checked), plus all v11 tests pass; max 51 °C | results/v12-gaps.txt: roadmap 2022 own gaps 10 (descriptorIndexing aggregate + its 500000 limits), roadmap 2026 16 own |
| v13–v20 | arena SSBO path, then the CTS-found fixes in turn | — | v13 bigssbo layout-support fail (fixed v14); v14 CTS: 10 storage_texel_buffer fails, ~50 vec4 fp16 crashes; v16–v17 vec4 waterfall crash then GPU hang (read_first_invocation missing, then a half-written broadcast); v18–v20 fixed in turn | — |
| v21 | v12 + 0004 + shared/elk-gfx7-vec4-16bit-and-waterfall.patch | d65bc98b… | all pass: stb 576/0, bigssbo 3049/0, fp16 3074/0, fp16n 2561/0, dix 257/0, bt200 602/0, bsamp 400/0, vsamp8 16/0, subgrp 1281/0, b1img 19/0; CTS rerun of every earlier fail/crash 67 pass / 4 fail (vec4 1d_array storage images), 0 crashes; max 73 °C | UAB storage buffers 1048576 per stage/set |
| v22–v23 | v21 + shared/elk-gfx7-simd32-quad-swizzle-and-vec4-1d-array.patch | b8cb4da6… (v23) | all probes pass (as v21); CTS list A 634/0, list B 1304 Pass / 496 NotSupported / 0 Fail; quad + clustered + small-type quad lists 121/0 (v22); vec4 1D storage-image cases 75/0 | as v21 |
| v24 | v23 + 0005 (UAB samplers 1<<20) | 2e6bb0fc… | bigsamp 2050/0 (524288 sampler descriptors, nonuniform picks over the whole array incl. the last, CS + VS), bsamp 400/0, vsamp8 16/0, dix 257/0; max 76 °C | results/v24-gaps.txt |
| v25 | v24 + 0006 (storage images / texel buffers past the binding table) | 0e27c810… | bigimg 28267/0, bigtb 9937/0, stb 576/0, b1img 19/0, bigssbo 3049/0, dix 257/0; CTS A 634/0, B 1304 Pass / 496 NS / 0 Fail; max 76 °C | — |

## Baseline (v0, real Iris 5100, 2026-12-18)

`VK_DRIVER: Intel(R) Iris(R) Graphics 5100 (HSW GT3)`, apiVersion 1.4.370, 133 device
extensions, two queue families (graphics+compute+transfer; compute+transfer), both on the render
ring. All reported features enable together in one VkDevice (VK_SUCCESS).

Profiles (scripts/gaps.py): LunarG minimum 1.0–1.3: 0 gaps. Minimum 1.4: 1 gap (subgroup
CLUSTERED operations not reported). Roadmap 2022: 18 (descriptor indexing and update-after-bind,
per-stage sampled-image limits). Roadmap 2024: 9 (+ shaderFloat16, KHR index_type_uint8,
load_store_op_none, maximal_reconvergence, quad_control, vertex_attribute_divisor,
line_rasterization). Roadmap 2026: 38 (+ maintenance7/8/9, compute_shader_derivatives,
cooperative_matrix, copy_memory_indirect, depth_clamp_zero_one, fragment_shading_rate,
pipeline_binary, untyped_pointers, swapchain/surface_maintenance1, fifo_latest_ready, hostImageCopy,
descriptor limits 1800/200, TCS output components 4096). Android Baseline 2022: 83 (ETC2/EAC and
ASTC formats, pointSizeRange 511, swapchain_colorspace, display_timing, Android-only platform
extensions).

Features reported false: depthBounds, ETC2, ASTC LDR/HDR, shaderStorageImageMultisample,
shaderStorageImageReadWithoutFormat, shaderResourceMinLod, sparse (all), formatA4B4G4R4,
descriptor indexing (all), extendedDynamicState2PatchControlPoints, hostImageCopy,
sampler2DViewOf3D, rectangular/stippled lines, protected memory, float atomics (add),
int64 atomics, shaderDeviceClock, shaderFloat16, samplerFilterMinmax.

Reference-driver list (union of radv/anv/nvk/turnip/hk/lavapipe at the same Mesa): 396 open
(160 extensions), including ray tracing (acceleration_structure, ray_query, ray_tracing_pipeline,
maintenance1, position_fetch), Vulkan Video (queue, decode_h264 and others), mesh shaders,
graphics_pipeline_library, descriptor_buffer, extended_dynamic_state3, cooperative matrix.

## Hardware audit (Gen7.5, from the Haswell PRMs, genxml gen75.xml, i965/crocus/anv history)

Hardware the driver already uses: tessellation (3DSTATE_HS/TE/DS, fixed-function TE), geometry
shader (3DSTATE_GS), fp64 (native DF on the EU; DF immediates via DIM on HSW), sample shading
(per-sample PS dispatch), transform feedback (SOL), conditional rendering (MI_PREDICATE),
pipeline statistics, multiview via instancing, wide/large points (SF point width U8.3).

| Capability | Gen7.5 hardware | Plan |
|---|---|---|
| fp16 ALU (shaderFloat16) | no HF execution type (Gen8+); F32TO16/F16TO32 conversion exists | lower fp16 ALU to fp32 + round to fp16 after every op in HasVK NIR (exact for + − × ÷ sqrt by the double-rounding bound 24 ≥ 2·11+2) |
| int64 ALU | no Q type (Gen8+) | already lowered (nir_lower_int64) |
| int64 atomics | data port atomics are 32-bit only | GPU emulation needs a lock; study |
| float atomic add | no float atomics on the data port | CAS loop (compare-exchange 32-bit is hardware) |
| custom border colour | SAMPLER_BORDER_COLOR_STATE with HSW per-format fields | hardware: implement (crocus does) |
| border colour swizzle | as above | hardware |
| ETC2/EAC | no (BYT and Gen8+ only) | GPU decode at copy time with Mesa's vk_texcompress_etc2 (radv's emulation) |
| ASTC LDR | no (Gen9+) | GPU decode with vk_texcompress_astc (radv's emulation) |
| depth bounds | no (Gen12+) | test uses the stored depth value; study |
| sampler min/max reduction | no Reduction Type field (Gen9+) | study gather-based emulation |
| min LOD per instruction | no `mlod` messages (Gen9+) | query LOD + explicit-LOD sample |
| storage image MSAA / without format | typed messages need format, no MSAA typed | untyped + shader unpack; study |
| ray tracing | no RT units (Gen12.5+) | BVH build in compute (vk runtime bvh), traversal on the EU in NIR, native in HasVK |
| Vulkan Video decode | MFX engine on VCS: H.264, MPEG-2, VC-1, JPEG decode (intel-vaapi-driver gen75_mfd.c) | VCS queue + MFX command emission in HasVK, after anv genX_cmd_video.c |
| Vulkan Video encode | MFC H.264 encode with VME kernels on the EU | after decode |
| mesh shaders | no (Gen12.5+) | study compute pre-pass |
| fragment shader interlock | to check (Haswell introduced PixelSync for DX11.2) | PRM check |
| shader stencil export | no (Gen9+) | likely a hardware gap |
| conservative raster | no (Gen9+) | hardware gap |
| sparse | i915 has no VM_BIND on Gen7 | kernel gap; study soft-pin |
| fragment shading rate | no coarse pixel shading (Gen11+) | study |
| binding tables | 256 entries per stage, 16 samplers per stage state table | bounds descriptor indexing and Roadmap limits; record exactly |

## shaderFloat16 on Gen7.5 (batch 2)

Gen7.5 has no HF execution type (PRM Vol 2a/7 register types: HF only from Gen8; elk
`gfx7_hw_type` marks HF invalid). Hardware does have F32TO16/F16TO32 (used for half packing).
So fp16 is computed in fp32 and rounded to binary16 with RNE after every operation: exact for
+ - * / sqrt (24 >= 2*11+2), FMA done unfused (allowed). HasVK pass `anv_hsw_fp16.cpp`
(learned from nir_lower_bit_size use in turnip/v3d and radv's 16-bit lowering), marks every
fp16 op and conversion `nir_fp_exact` so inexact conversion-chain rules cannot drop a rounding.
Exact NIR rules still narrow compares and f2i back to 16-bit sources, so the shared elk patch
`components/intel/mesa/shared/elk-gfx7-hf-fallback.patch` widens any remaining HF operand with
F16TO32 and rounds HF results with F32TO16 (gated on ver < 8). Probes: tools/fp16.c (12 ops vs
a host binary16 model), tools/fp16n.c (the narrowed compares/conversions).

## Descriptor indexing plan (binding table of 240 entries; Q2RTX needs 8192 combined samplers)

Hardware facts (HSW PRM Vol 2d/7 "Binding Table", message descriptors):
- Surfaces are reachable only through the 8-bit binding-table index (0-239 usable; 253-255
  are SLM/stateless). No bindless surface heap before Gen9. The index may come from a0
  (indirect SEND descriptor), so a dynamically uniform index is native; a non-uniform one is a
  waterfall loop (nir_lower_non_uniform_access, already in HasVK).
- Samplers: the message header's Sampler State Pointer (M0.3, relative to Dynamic State Base)
  can point at any 32-byte-aligned SAMPLER_STATE. elk already emits this for
  `nir_tex_src_sampler_handle` on scalar stages, so samplers can be truly bindless on HSW.

Plan, in order:
1. Within the table (arrays that fit the per-stage budget): non-uniform indexing for all types,
   runtimeDescriptorArray, partiallyBound (null surfaces), variable count. Update-after-bind:
   binding-table entries point at set-owned SURFACE_STATE slots, and a descriptor write copies
   the view's surface state into its slot, so updates after binding are seen at submit time.
2. Samplers beyond 16 or UAB: bindless sampler handles (set-owned SAMPLER_STATE, header pointer).
3. Arrays larger than the table (Q2RTX textures): an adaptive hot set. The set keeps an
   isl_image_param-style record per descriptor (the descriptor buffer already carries these for
   lowered storage images). Each draw or dispatch puts the recently used descriptors (up to the
   budget) in the binding table plus a remap buffer. The shader takes the hardware sampler when
   remap[i] hits, else a software sampler on the EU reading through the 32-bit global path
   (tiled addressing from elk_nir_lower_storage_image, filtering and mip choice learned from
   llvmpipe/gallivm). Misses set a bit in a used-bitmap that feeds the next hot set.
4. samplerFilterMinmax: no reduction mode in the HSW SAMPLER_STATE. Emulate with gather4 (native
   on HSW) plus min/max per footprint, and two LODs for trilinear.
5. Storage images ~70 per stage: storage images past the budget use the untyped-read path
   (elk_nir_lower_storage_image with runtime format records; this also gives
   shaderStorageImageReadWithoutFormat).
Remaining limit: the Vulkan 1.2 UAB minimums (500000 per stage) are met only through paths 3/5,
and those miss paths run in software on the EU.

## Large descriptor arrays past the binding table (design, 2026-12-19)

Proven limits: Gen7.5 reaches surfaces only through the 8-bit binding-table index (BTI) in the
message descriptor; there is no bindless surface heap before Gen9 (anv Gen9+ uses the
extended-descriptor surface offset). The binding table is fetched per stage per draw/walker, so
it can't change inside one dispatch. With nonuniform indices, which elements a shader touches
is known only on the GPU, so no host-side "hot set" is correct in general. The layer session
reached the same result for Q2RTX's 8,192 texture slots ("separate driver solution").

Route (native in HasVK, C++ units):
1. Memory: when the arena exists, every non-external VkDeviceMemory comes from the arena BO
   (Codex's arena already reserves the whole heap). Buffers and images then have arena offsets
   the shader can reach through the two 1 GB arena surfaces (ANV_DESCRIPTOR_SET_COMMAND_ARENA).
   WSI/external memory stays separate; it is never placed in an overflow array (it falls back
   to the binding table or is rejected by the layout support query).
2. Buffers (SSBO/UBO arrays bigger than the table room): ADDRESS_RANGE descriptors (arena
   address + range) and lowering to global access (nir_lower_explicit_io global), then Codex's
   anv_command_lower_addresses turns that into arena SSBO messages. Bounds come from the range
   (robustness).
3. Sampled/storage images in overflow arrays: hybrid. The first W elements stay in the binding
   table (hardware sampler, nonuniform loop), elements >= W use a software sampler in C++
   (anv_hsw_sw_tex.cpp): a descriptor holds arena offset, extent, levels/layers, row pitch,
   qpitch, tiling + bit-6 swizzle mode, ISL format and level offsets; the sampler descriptor
   gets the filter/wrap/border/compare/LOD fields beside its SAMPLER_STATE. Lowering covers
   tex/txl/txd/txb/txf/txs/query_levels/tg4/shadow: LOD from explicit value or derivatives (FS),
   wrap modes, nearest/linear/mip filtering, Y/X/linear tiling address math with the
   kernel-reported bit-6 swizzle, format decode via util_format-style unpack, BC1-7 decode.
   Learned from: dxil_nir_lower_sample_to_txf_for_integer_tex (shader-side wrap and filtering),
   vk_texcompress_etc2/astc, lavapipe/gallivm sampling (lp_bld_sample_soa: LOD and filter
   order), isl tiling (isl_tiled_memcpy: Y-tile layout and bit-6 swizzle).
4. Then the update-after-bind limits become memory-bound (>= 500000) and descriptorIndexing is
   reported true.

## Batch 3: large SSBO arrays, nonuniform storage images, vec4 fp16 (v13–v21, 2026-12-19)

- Arena storage buffers: on HSW all ordinary device memory sits in Codex's arena (one BO, offsets
  from 64 KB). Storage-buffer descriptors carry an arena ADDRESS_RANGE. A storage-buffer binding
  that does not fit the binding table gets no table entries. Its accesses use 64-bit global
  addresses, and anv_command_lower_addresses turns them into SSBO accesses on the two arena
  surfaces. Update-after-bind storage-buffer limits are now 1<<20 per stage and per set.
  Variable-count layout support reports 1<<20 for storage buffers.
- Probe bigssbo: 1000 SSBOs in a variable-count, update-after-bind, partially bound array, read
  with nonuniform indices, atomics, and a length() check on each one: 3049/0.
- Nonuniform storage images and texel buffers: HSW has no typed reads for RGBA32F, so
  elk_nir_lower_storage_image turns those loads into raw loads plus image-param loads, which
  nir_lower_non_uniform_access cannot loop over. HasVK now builds the nonuniform loop first,
  while the accesses are still image_deref intrinsics.
- vec4 stages (VS/TCS/TES/GS) have no subgroup operations. The loop needs
  read_first_invocation. New in vec4: FIND_LIVE_CHANNEL plus a BROADCAST that copies the chosen
  vertex's vec4 into both SIMD4x2 halves.
- Existing vec4 bug fixed along the way: emit_uniformize's BROADCAST wrote only the first half.
  When a uniformized value was uniformized again (an indirect surface index) while only the
  second vertex was live, the second broadcast read an unwritten half. On the Iris this gave
  wrong-buffer reads, and a GPU hang inside the loop (v17).
- Probe stb covers: storage texel buffers from compute (nonuniform and a uniform loop), fragment
  writes, fragment and vertex nonuniform imageLoad, and a vertex constant-index imageLoad:
  576/0.
- vec4 fp16. Gfx7 has no HF ALU and vec4 has no 16-bit fallback. Fixes:
  - elk_compiler.c: support_16bit_alu is false for vec4 stages when ver < 8. nir_opt_algebraic
    narrowed f2f16(fmin/fmax/bcsel) and comparisons back to 16 bits after HasVK had widened
    them: wrong tanh/atan2, crashes in nir_emit_alu.
  - HasVK, anv_hsw_fp16.cpp, anv_hsw_widen_16bit_temps (C++): 16-bit local variables in vec4
    stages are stored as 32-bit lanes, so vtn's OpPhi locals and arrays never reach vec4 as
    16-bit registers. Loads narrow with u2u16 and stores widen with u2u32, both
    bit-preserving.
  - elk_nir.c (Codex's hsw_vec4_word): b2f16, b2i16/b2i8, 16-bit undef, and f2i32/f2u32 of an
    f16 value, all of which nir_opt_algebraic folds back.
  - fp16 dot products are split, so every product and sum is rounded like native fp16 (CTS
    compute float16 distance).
- CTS (read-only, ~/claude-intel-vk/cts, under the GPU lock, the cooling lock and the
  temperature guard; bin/cts.sh resumes after a crash):
  - v14 list A (749): 624 Pass, 115 NotSupported, 10 Fail.
  - v14 list B (1800): 1129 Pass, 10 Fail, 50 crashes.
  - v19 graphics.float16 part of B (400): 398/2. The 2 were ldexp, fixed in v21.
  - v21 rerun of every v14 fail and crash (71): 67 pass, 4 fail.
  - v21 full list A (749): 634 Pass, 115 NotSupported, 0 Fail. v21 full list B (1800): 1299
    Pass, 496 NotSupported, 5 Fail, 0 crashes.
  - The B fails: 4 storage_image 1d_array(_base_mip) cases in vec4 stages (the same views pass
    in fragment and compute; under investigation), and
    subgroups.quad.compute.subgroupquadswaphorizontal_uint8_t_requiredsubgroupsize at subgroup
    size 32 (SIMD32 8-bit quad swap in elk). In v14 that case never ran, because a crash restart
    dropped it, so it predates this batch.
  - Gaps on v21 (results/v21-gaps.txt): roadmap 2022 has 7 of its own left, down from 10 (the UAB
    storage-buffer limits are met). What remains: the descriptorIndexing aggregate and the
    500000 UAB limits for samplers, sampled images and storage images, and
    maxPerStageUpdateAfterBindResources.
- Learned from: nir_lower_non_uniform_access (the loop), elk FS FIND_LIVE_CHANNEL/BROADCAST
  (align1), the align16 elk_broadcast SEL form, radv/aco and turnip 16-bit phi handling
  (widen-to-32 in registers).

## Batch 4a: storage images and texel buffers past the binding table (v25, 2026-12-19)

New C++ unit `anv_command_images.cpp` (with the plain-C header `anv_command_images.h`). The new
C is limited to a small shim in anv_pipeline.c, the descriptor write in anv_descriptor_set.c,
and surface-use counting in anv_nir_apply_pipeline_layout.c.

- On Haswell, storage-image and storage-texel-buffer descriptors also carry the arena address
  of the image plane or buffer range (ANV_DESCRIPTOR_COMMAND_IMAGE_ADDRESS, 16 bytes after
  the isl_image_param).
- Per shader, before any image lowering:
  - While every surface the shader uses fits the binding table (240, less the room for
    render targets, descriptor buffers, constants and the arena), nothing changes; this is the
    hardware fast path.
  - Otherwise the largest storage-image / texel-buffer arrays move to memory access, until the
    rest fit.
  - Each access becomes a bounds check plus a global load/store/atomic at the tiled address.
    The address walk is the X/Y tiling and Haswell bit-6 swizzle, rewritten from elk's
    image_address(). The format conversion uses nir_format_pack/unpack_rgba.
  - The global ops then go to the arena surfaces, so it all runs on the GPU.
  - No waterfall loop is needed for nonuniform indices: the parameters are descriptor-buffer
    loads.
- anv_nir_apply_pipeline_layout gives no surfaces to bindings used only through image
  parameters.
- Limits: UAB storage images per stage and per set are 1<<20, with layout support and
  variable count to match.
- Not yet on this path: formatless loads and stores (shaderStorageImageReadWithoutFormat is
  off; formatless writes keep their binding in the table). These need a runtime format switch,
  to be done with the sampled-image work.
- Learned from: elk_nir_lower_storage_image.c / i965 brw_fs_surface_builder (tiling walk) and
  nir_format_convert.c.
- Verified on the Iris:
  - bigimg: 4 × 300 descriptors over 6 mip/layer views of optimal-tiled images; rgba8 loads
    against copy-uploaded data, r8 and rgba16f stores checked by image-to-buffer copies,
    r32ui atomic sums, imageSize. Result 28267/0.
  - bigtb: texel buffers, 9937/0.
  - The shader dump has no typed surface messages (results/v25/bigimg-messages.txt).

## Batch 3b: the last two CTS fails (v22–v23, 2026-12-19)

- SIMD32 quad swizzle of 8/16-bit values (CTS subgroupQuadSwapHorizontal int8/int16 at
  subgroup size 32; vertical swap and broadcast passed). elk_fs_generator emitted one 8-wide
  MOV per component, spanning two registers on both sides, and Haswell gets that wrong. On
  Gfx7 the swizzle is now split so each MOV stays within one register (at most 32 bytes of
  quads per step). Result: quad + clustered lists 121/0.
- vec4 1D array storage images (CTS binding_model storage_image 1d_array in VS/TCS/GS; FS and
  CS passed). Measured on the Iris: SIMD4x2 typed surface messages take a 1D array's layer from
  R, while SIMD8 messages take it from V. The vec4 path now writes the layer to both V and R; a
  1D surface ignores V. All 75 vec4 1D storage-image cases pass.
- cts.sh drops duplicate case names: dEQP aborts on a duplicate, then hangs until the timeout,
  and it held the GPU lock for 800 s once.

## Proof: at most 250 surfaces per shader stage per draw on Gen7.5 (2026-12-19)

The question was whether Haswell can reach more images in hardware, without the shader-side
path. Checked against the PRM fields as genxml encodes them (gen75.xml, with gen90.xml for
contrast):
- Surface choice in a message: every sampler and data-port message names its surface by an
  8-bit Binding Table Index, message descriptor bits 7:0 (Haswell PRM Vol 2d, the message
  descriptors; elk_eu_emit.c encodes it that way). On Haswell the top values are reserved
  (elk_eu_defines.h): 255 stateless locally coherent, 254 SLM, 253 stateless non-coherent,
  252 globally coherent, 251 LLC coherent, 250 L3 uncached. That leaves at most 0–249 for
  surfaces; HasVK uses MAX_BINDING_TABLE_SIZE 240 (229 per stage after render targets and
  the reserved slots).
- Binding table size: `Binding Table Entry Count` is 8 bits (bits 25:18 of 3DSTATE_VS/HS/DS/GS/
  PS and MEDIA_INTERFACE_DESCRIPTOR_DATA). The Gen7.5 hardware binding tables (Resource
  Streamer: 3DSTATE_BINDING_TABLE_POOL_ALLOC, 3DSTATE_BINDING_TABLE_EDIT_xS) also use an 8-bit
  `Binding Table Index` (BINDING_TABLE_EDIT_ENTRY bits 23:16). They move where the table lives,
  not how many entries it has.
- No bindless surfaces: Gen7.5 STATE_BASE_ADDRESS has General, Surface, Dynamic, Indirect
  Object and Instruction bases only. `Bindless Surface State Base Address`/`Size` arrive in
  Gen9 (gen90.xml STATE_BASE_ADDRESS dword 16–18).
- The sampler message header on Gen7.5 has only a Sampler State Pointer (M0.3, used here for
  bindless samplers). It has no surface-state pointer.
- Swapping binding tables per draw is possible (3DSTATE_BINDING_TABLE_POINTERS_xS), and HasVK
  already rewrites entries at submit for update-after-bind. But one draw sees one table per
  stage, and a single invocation may index any descriptor of a 500000-entry array, so per-draw
  swapping cannot cover it.
- Array surfaces: one SURFTYPE_2D array entry covers up to 2048 layers of the same size and
  format (Depth, 11 bits). Descriptor arrays are arbitrary images, so this is no general
  answer. It is kept in mind as an optimisation for uniform sets.
- Samplers are not limited: the Sampler State Pointer is a 32-byte-aligned offset from Dynamic
  State Base Address (bits 31:5). So 500000 samplers (16 MB of SAMPLER_STATE plus border
  colours) are a pool-size question, not a hardware one.

Conclusion: beyond 250 surfaces per stage (229 in HasVK's layout), images need shader-side access on the GPU.
- Storage images and texel buffers: raw arena loads/stores with tiling and format conversion.
- Sampled images: a shader-side fetch and filter.
The first surfaces keep the hardware fast path, so ordinary apps pay nothing. The cost of the
slow path will be measured and recorded here.

## BDA on Haswell: aliasing PPGTT, fixed addresses, capture-replay (analysis, not yet run)

- The kernel gives Haswell an aliasing PPGTT: every context and process shares one 2 GB address
  space laid out like the GGTT (full PPGTT is off on Gen7). So a softpinned (fixed) GPU address
  can be taken by another client's object. The kernel then evicts that object, which costs
  time, or fails the execbuf if the object is pinned, such as the compositor's scanout. HasVK
  on Gen7 also still runs with relocations (`use_relocations = ver < 8`).
- So BDA values must not be raw GTT addresses. Codex's arena already avoids this: an address is
  `tag 1 << 32 | arena offset`, and the shader turns it into an SSBO access on two 1 GB arena
  surfaces. Arena offsets do not depend on where the kernel places the arena BO, so
  capture-replay works if the arena heap can hand out a requested offset again (util_vma_heap
  alloc_addr). Codex's arena already does this (anv_AllocateMemory: a requested opaque capture
  address is reserved again with util_vma_heap_alloc_addr), so capture-replay is in place.
- GL lane note (2026-12-19): crocus keeps GSBA = 0 and uses BTI 252 with a relocation on every
  stored address (absolute GTT addresses, scratch unaffected). With GSBA at the arena, HasVK
  must keep scratch and every stateless address inside the arena; the final elk-ver7-global
  diff comes through the coordinator before it is committed.
- GL lane update (2026-12-19): on the real Iris, every A32 stateless untyped read/write through
  BTI 252 returns 0, even with the A32 header. The GL lane is checking whether HSW DC1 untyped
  messages accept stateless BTIs at all. If they don't, the fallback is one RAW buffer surface
  spanning the GTT (1 GiB, ISL's HSW raw-buffer limit) or scattered DC0 messages. HasVK keeps
  its arena path (two arena SSBO surfaces) until that decision comes through the coordinator.
- GL lane result (2026-12-19, measured on the Iris): A32 stateless untyped read/write/atomics and
  byte-scattered access work only through BTI 255 with a message header. 252 and 253 read 0 and
  drop writes. elk-ver7-global tags global access with 252 internally, and
  elk_lower_logical_sends turns it into BTI 255 with an all-zero header (M0.5 = 0). Scratch
  keeps 255 with its own header. Without the zero header, the scratch offset corrupted
  8/16-bit global access. With GSBA = 0 these are absolute GTT addresses, unsafe for HasVK under
  the aliasing PPGTT, so HasVK keeps the arena. The 255 + zero-header detail is kept here for
  any later stateless, scratch-like use.
- For the GL lane's elk-ver7-global (A32 stateless, BTI 255): on Gen7, stateless addresses are
  offsets from General State Base Address. HasVK can point GSBA at the arena BO (a relocation in
  STATE_BASE_ADDRESS) and pass arena offsets as the 32-bit addresses, with no softpin. The
  catch: scratch (ScratchSpaceBasePointer) is also GSBA-relative, so scratch must then be
  allocated inside the arena. This is the route to take when that patch lands.

## Batch 4b: formatless reads, atomics, cooperative matrix, sampled images past the table (v26w–v29, 2026-12-19)

Real Iris runs, under run.lock plus the cooling request (max 85 °C).

- **shaderStorageImageReadWithoutFormat** (on for HSW). Haswell's typed reads only do R32 formats,
  so formatless loads go through the arena. The texel is decoded with the format that the
  storage-image and texel-buffer descriptors now carry: 16 more bytes after the address. Images
  outside the arena keep the typed read.
  - Hardware finding (fmtless probe, v26w–v27): a typed write is *not* seen by a later untyped
    read of the same thread, even after a committed and stalled fence. I tested that with a
    temporary elk change and reverted it, so shared compiler files are untouched. A second
    dispatch after a pipeline barrier reads correctly.
  - Fix: on bindings that have formatless loads, formatless stores go through the arena as well,
    using a shader-side encoder (`anv_command_encode_texel`). Formatless stores are therefore no
    longer pinned to the binding table.
  - CTS `image.load_store.without_format`, `image.store.without_format` and `image.image_size`:
    v26x gave 1774 Pass / 536 NotSupported / 0 Fail.
- **Descriptor sizes**: dumps from v25 and v26x show no change to any limit or descriptor size
  (maxPerSetDescriptors is the same). The only changes are the feature bit and the
  STORAGE_READ_WITHOUT_FORMAT format bits.
- **int64 and float atomics** (KHR_shader_atomic_int64, EXT_shader_atomic_float, float2): GPU emulation in
  `anv_command_atomics.cpp`. v26y/v26z hung the GPU: a spin lock taken per lane deadlocks under SIMD (the
  lanes that lose the lock spin, and the winner in the same thread can't leave the loop to release it;
  Gen7.5 has no independent forward progress). v28 rebuilds it per thread:
  - FS/CS: one lane is elected per round. It takes the lock for every active lane hashed to it, those lanes
    apply their operations serially, and then it releases.
  - Float add/min/max on one address are combined in the thread first, so a single CAS loop serves the whole
    thread.
  - 64-bit add/and/or/xor with an unused result become two 32-bit atomics (add with carry).
  - Spins are bounded (2^22).
  - Vec4 stages have no ballot and keep the per-lane form.
  - Image 64-bit and image float atomics are still unsupported and fail cleanly.
  - **v28 on the Iris: atom64 18/18 pass** (add/min/max/xor/or/and/tickets/compswap/xchg 64, f32/f64 add,
    fmin32/fmax64, shared add64/f32/f64), with all workgroups contending, and no hang.
- **VK_KHR_cooperative_matrix**: built from lavapipe's lowering (C++, `anv_command_cmat.cpp`), 16x16x16 on
  SIMD16 subgroups, 5 type combinations.
  - lavapipe's MulAdd does 256 subgroup reductions. On Gen7.5 that compiled to over 3000 shuffles and failed
    with "Shader too large to encode its jumps" (found on the noop drm-shim, CPU only).
  - Rewritten: B is kept in the same lane layout as A and C (no transpose), so lane j computes
    D[i][j] = C[i][j] + sum_k A[i][k]*B[k][j], broadcasting A[i][k] from lane k (a constant-lane read).
    That is 256 FMAs per MulAdd.
  - A transpose is now the only conversion that moves data.
  - Sizes: cmat probe 400 instructions, cmath 2482 (SIMD16, some spills).
  - **v28 on the Iris: cmat 393217/393217 pass** (fp32, fp16×fp16+fp32, u8×u8+u32, against the CPU).
- **Sampled images past the table**: past the first table entries, the shader-side sampler
  (`anv_command_texture.cpp`) does the sampling. UAB sampled-image limits are raised to 2^20.
  - Fixed: a limited binding filled the whole array into the surface and sampler maps, an overflow
    (SIGSEGV in bind-map hashing).
  - bigtex on v28 compares 642 sampled images and 324 combined samplers, each against the hardware path:
    - textureLod/Grad/Gather/offsets/size/levels within 0.002 of the hardware;
    - FS implicit LOD within 0.0025;
    - texelFetch differs by ≤ 0.0004, from sRGB/10-bit decode rounding (both within Vulkan's conversion
      precision; the probe tolerance is now 1e-3);
    - real bug fixed in v29: the border colour skipped the format's channel mask (R8 border read 1,1,1,1;
      the hardware reads 1,0,0,1).
  - **Cost per sample** (256 textureLod per invocation, timestamps): hardware 0.292 ns, far path 17.66 ns,
    which is **60.5x**. Only entries past the table pay it.
  - descriptorIndexing stays off until bigtex (v29) and the descriptor_indexing CTS group pass.
- **Noop drm-shim compile checks** (`bin/shim-compile.sh`, CPU only, 8086:0a2e faked): every probe and
  Slang-crash shader is compiled without touching the GPU. Mesa's libintel_noop_drm_shim is built in b64.
  The Slang list on v28: no crash and no hang. neural mma-helper now ends in a clean layout error in about
  1 s, where it used to hit the 120 s compile timeout.
- Shared ELK patch stacked from the GL lane: elk-fs-scratch-write-simd32 (claude/intel-gl af1edb3), in v29.
- v28 on the Iris, the other probes: fmtless 865/865 (formatless store via the arena now passes
  load-after-store), bsamp, dix, bt200, bigsamp, bigimg, bigtb, stb, subgrp, vsamp8, b1img, bigssbo, fp16
  and fp16n all pass. Max 68 °C.
- Slang crash list: all clean (OK or a clean failure), except `neural mma-helper`, which hits the
  120 s compile timeout (open).
- Learned from: lavapipe (cooperative matrix, CAS loops), the Pi lane's patch 0020 (read only),
  Mesa's nir_format helpers, i965/elk's image_address for tiling and swizzle, and the Intel GL
  lane's float cmpxchg loops (prior art).

## Vulkan Video: H.264 decode on Haswell's MFX (video worker, 2026-12-19)

**Learned from**
- anv's Gen9+ Vulkan Video (`src/intel/vulkan/genX_cmd_video.c`, `anv_video.c`): the Vulkan-to-MFX
  mapping, AVC short format, zigzag-to-raster QM, DPB slot to PICID mapping, and the 3-byte start-code skip.
- intel-vaapi-driver `gen75_mfd.c` (commit fd727a4e, MIT): Haswell B+ packet layouts. These are
  PIPE_BUF_ADDR 61 dw, BSP_BUF 10 dw, DIRECTMODE 71 dw, DPB 27 dw and IMG_STATE 17 dw, plus row-store
  sizes and opcodes.
- Haswell PRM vol 8 (VDBOX) and vol 2b (instructions): field-by-field checks. Checksums are under
  Downloads. Our device is rev 0x09, so the B+ packet forms apply.
- `gen75.xml` packet lengths are wrong for B+ (stepping A), so the packets are packed as raw dwords.

**Design** (`anv_hsw_video.cpp` C++ plus C glue in `anv_cmd_buffer.c`)
- **Queue family:** a VIDEO_DECODE family appears when the kernel exposes a VCS engine. It runs on
  INTEL_ENGINE_CLASS_VIDEO through context engines. `HASVK_VIDEO_DECODE=0` hides it.
- **Extensions:** VK_KHR_video_queue, video_decode_queue, video_decode_h264, video_maintenance1 and
  video_maintenance2.
- **Profiles:** Baseline, Main and High; 4:2:0 8-bit; progressive or interlaced-interleaved layout
  (MBAFF and PAFF).
  - Coded extent 16x16 to 4096x2304; level 5.1; 17 DPB slots; 16 active references.
  - DPB and output coincide.
- **Format:** NV12 OPTIMAL (Y-tiled) for DECODE_DST and DPB. Each video image carries a per-layer
  direct-MV buffer in its private binding, so references keep their DMV across frames.
- **Session memory:** four binds for the intra, deblock, BSD/MPC and MPR row stores.
- **Per frame:** MI_FLUSH_DW, then PIPE_MODE_SELECT (AVC VLD, short format, post-deblock), SURFACE,
  PIPE_BUF_ADDR, IND_OBJ, BSP_BUF, DPB, PICID, IMG, QM (4x4, plus 8x8 when transform_8x8) and DIRECTMODE.
  Each slice then gets a SLICEADDR (for the next slice) and a BSD_OBJECT. A final MI_FLUSH_DW follows.
- **Events on the video ring:** MI_FLUSH_DW with a QWord immediate post-sync write. PIPE_CONTROL is
  render-only and hung VCS.
- **Shared code touched:**
  - `src/vulkan/runtime/vk_video.h`: the `extern "C"` block closed early, leaving the H.264/H.265 helpers
    with C++ linkage. It now closes at the end of the file.
  - `src/intel/tools/intel_noop_drm_shim.c`: `INTEL_STUB_GPU_VIDEO=1` adds a VCS engine, so CPU-only
    checks can see the video family.
  - No `src/intel/compiler` changes.
- **Bug found on the Iris:** this tree sub-allocates small VkDeviceMemory from a shared heap BO
  (`command_offset`). The first session-memory bind ignored that offset, so all four row stores aliased
  one address.
  - Symptom: MB row 0 decoded exactly, and every later row decoded to garbage. A clip with one slice per
    MB row decoded exactly, which pointed at the row stores.
  - Fix: add `command_offset` in vkBindVideoSessionMemoryKHR.
- Patch (video files only): `patches/hasvk-video-h264.patch`.
  - 10 changed files: anv_private.h, anv_device.c, anv_cmd_buffer.c, anv_image.c, anv_formats.c,
    genX_cmd_buffer.c, genX_state.c, hasvk meson.build, src/vulkan/runtime/vk_video.h, and
    src/intel/tools/intel_noop_drm_shim.c.
  - 2 new files: anv_hsw_video.h and anv_hsw_video.cpp.

**What ran**
- **CPU only (noop drm-shim, 8086:0a2e plus a fake VCS):**
  - vulkaninfo lists the 5 extensions, the QUEUE_VIDEO_DECODE family and videoMaintenance1/2.
  - ffmpeg Vulkan decode runs end to end with rc 0.
  - CTS query groups (646 cases): 35 pass, 7 fail, 604 not supported. The 7 fails are
    synchronization/event and fence cases that need a GPU that executes (the shim does not).
  - CTS `video.profiles.decode` (810 cases): 5 pass, 805 not supported. The 5 passes are every 8-bit
    4:2:0 H.264 profile; the rest are 10/12-bit, 4:2:2/4:4:4, monochrome, separate-planes and other codecs.
- **Real Iris, vid6 (build b90fdc28…) and again on vid7 (build 9a3a75d2…); ffmpeg n8.1.2 `-hwaccel vulkan`, framemd5 against libavcodec software decode:**
  every stream matches bit-exactly.

  | Clip (libx264 on the Mac) | Frames matching |
  |---|---|
  | i16_nodb, i4_nodb, i16_cabac_nodb, rows_nodb (intra, 352x288) | 3/3 each |
  | base_cavlc (Baseline, P) | 30/30 |
  | base_slices (multi-slice) | 30/30 |
  | main_cabac_b (CABAC, B frames) | 30/30 |
  | high_8x8 (8x8 transform) | 30/30 |
  | high_slices | 30/30 |
  | high_cqm (custom JVT matrices) | 30/30 |
  | high_720p_wp (weighted prediction) | 30/30 |
  | high_1080p | 12/12 |
  | high_mbaff (720x576 interlaced MBAFF, TFF) | 20/20 |

- **CTS on the Iris:** query, sync and profile groups. On vid7 (build 9a3a75d2…, with the video-ring events): **1456 cases, 47 pass, 0 fail, 1409 not supported**.
  - The passes: 8 capabilities, 2 formats, 5 profiles, 19 synchronization and 12 synchronization2.
  - Not supported: other codecs, encode, and bit depths and chroma formats other than 8-bit 4:2:0.
  - Before the event fix, vid6 lost the device on `synchronization.decode_h264.basic.event.device_set_reset`
    (PIPE_CONTROL on VCS).
  - vid7 also reran every decode clip above: all match.
- Every GPU run went through bin/gpurun.sh (lock, timeout, temperature guard). Max 72 °C (vid6), 71 °C (vid7).

**Not done, with reasons**
- **CTS decode.h264 bitstream tests:** they need the Khronos sample clips (vulkan/video), which this
  CTS archive does not include. Downloading them needs coordinator approval; I did not ask yet.
- **Query result status** (`queryResultStatusSupport = false`): MFX status comes back through MMIO
  registers (MFD error and status). Reporting it needs MI_STORE_REGISTER_MEM on VCS into a query pool.
  Not written yet.
- **Timestamps on VCS:** reported as 0 valid bits. Not wired.
- **PAFF (field pictures):** the code path exists (img_struct, field DPB flags) but is untested, because
  libx264 cannot encode PAFF. The test needs a PAFF sample clip.
- **Separate-planes picture layout:** not exposed. It is unclear whether MFX can write the two fields
  to separate planes.
- **Layered DPB images:** the Cb offset is computed per plane (layer 0). This is the same limit anv
  has; ffmpeg uses separate images.
- **No Vulkan extension exists:** Haswell's MFX also decodes MPEG-2, VC-1 and JPEG, and Vulkan has
  no decode extension for any of them.
- **H.264 encode** (VK_KHR_video_encode_h264, on MFC plus VME): a later item. VME motion search runs
  as EU media kernels on Haswell, which is a separate project.
- H.265, VP9 and AV1 are not in Haswell's hardware.

## Ray tracing natively in HasVK (RT fork, 2026-12-19)

Gen7.5 has no ray tracing hardware, so all of it runs as compute on the EUs inside the driver. No layer is used.
Patch: `patches/hasvk-ray-tracing.patch` (git diff of `~/claude-intel-vk/mesa-rt` against 14e705d, 19 files).
Builds: M5 b64r. rt5 5ecaf2b4 (Iris), rt6 5a71f002 (+ position fetch), rt7 40761f5f (+ any-hit attribute and depth-limit fixes).

**Learned from / taken from**
- Mesa's common GPU BVH builder (`vk_acceleration_structure`, LBVH/PLOC, used by radv, anv and lavapipe) builds the IR. HasVK supplies `cmd_dispatch_unaligned`, `cmd_fill_buffer_addr`, its own encode/copy/fill shaders, and lavapipe's node layout (MIT).
- Lavapipe `lvp_nir_ray_tracing.c` / `lvp_nir_lower_ray_queries.c` (traversal, watertight triangle test, query state machine) were ported to C++ in `anv_hsw_rt_query.cpp`.
- Lavapipe `lvp_ray_tracing_pipeline.c` (stage preprocessing, any-hit/intersection inlined into traversal) and radv (`nir_lower_shader_calls` resume shaders, shader record as `nir_var_mem_constant` → 64-bit global) shaped `anv_hsw_rt_pipeline.cpp`.
- The Pi lane (claude/pi5-vk14, patches 0039–0054, read only):
  - 0042 LBVH-only: PLOC workgroups spin on each other, so HasVK now forces LBVH too;
  - the scheduler-kernel design of 0051 (resume ids plus a 16-byte link per frame; the stack sized at build, so `vkCmdSetRayTracingPipelineStackSizeKHR` is a no-op);
  - capture/replay handles = the device-unique handle, with the allocator moved past replayed ones;
  - the probes `tools/rtpipe.c` and `tools/rtpipe2.c` plus 12 shaders, copied unchanged except the env gate.
- Codex's ray-query layer patches were read earlier for the branchless box test.

**Design**
- AS (`anv_hsw_rt_as.cpp`, `bvh/*.comp`):
  - BVH header 40 B (compacted/serialization size, instance count, leaf offset); box 56, triangle 48, AABB 32, instance 120 B.
  - Copy, compact, serialize and deserialize run as compute.
  - The four AS property queries are written on the command streamer from the header (`genX_query.c`).
  - AS descriptors are address+range descriptors.
  - `ACCELERATION_STRUCTURE_*` and `SHADER_BINDING_TABLE_READ` access flags now map to data-port flushes and invalidates.
- Ray query: a software traversal in every stage that has ray queries (FS/CS scalar, VS/TCS/TES/GS vec4), with the stack in a function-temp array.
- RT pipeline (`anv_hsw_rt_pipeline.cpp` + C hooks in anv_pipeline.c / genX_cmd_buffer.c):
  - Structure:
    - All stages (own and libraries') become one compute kernel with 8×8 workgroups.
    - raygen/chit/miss/callable are split at traceRay/executeCallable into resume parts. A dispatcher loop runs one part or the traversal per iteration.
    - Frames, spills, payloads and hit attributes live in scratch. The stack size is max_frame × (depth + 1 + 8) + intersection + any-hit + 32.
    - maxRayRecursionDepth is 31.
  - Group handles: 32 B, with dword0 a device-unique id.
  - Launch:
    - Direct traces dispatch ceil(w/8)×ceil(h/8)×d workgroups.
    - Indirect traces compute those counts with MI math on Haswell and use the GPGPU indirect walker.
    - Indirect2 reads the binding tables from memory.
  - Pipeline libraries keep their stages' NIR.
  - Exposed only with `HASVK_RT_PIPELINE=1` until it passes on the Iris: ray_tracing_pipeline, maintenance1, pipeline_library, capture/replay (not mixed).
- Position fetch (`VK_KHR_ray_tracing_position_fetch`) is on by default: triangle leaves keep their vertices.

**Bugs found and fixed this pass**
- `anv_hsw_lower_unaligned_dispatch` emitted `load_global_invocation_id` after elk had lowered the compute system values. Release builds silently drop it, so every leaf invocation exited and the BVHs came out empty. That was rt1 on the Iris: header bounds inf, every ray missed, TLAS pointers 0. It now uses workgroup_id × size + local_id.
- RT kernel fixes, found with a debug (validating) build under the shim:
  - continue constructs before nir_lower_returns;
  - sysval variables lowered in the stages;
  - phi placement in the binding table load;
  - `rt_resume` removed;
  - shader record derefs lowered.
- rtq CPU reference: the AABB edge-margin test lacked fabs, so every ray read as ambiguous.

**What ran**
- Iris rt1 (before the fixes): ran, 7/16 checks failed with empty BVHs, max 76 °C, no hang from our process.
- Shim (noop drm-shim, CPU only) with rt5/rt6: rtq 8/8, rtpipe 9/9, rtpipe2 19/19. The RT kernel compiles through ELK: 1303–1577 instructions, 22–30 spills.
- **Iris rt5 (build 5ecaf2b4, one lock hold via the lane lead, max 66 °C, rc 0):**
  - **rtq 16/16 passed.** GPU-built triangle and AABB BLASes plus a 5-instance TLAS; ray queries in CS and FS against a CPU reference: 12288 rays, 1864 triangle hits, 141 AABB hits, 0 wrong (351 edge-ambiguous rays skipped). Terminate-on-first-hit, compaction, clone, serialize/deserialize (5 BLAS pointers patched) and the four AS queries all correct.
  - **Speed:** 131072-triangle heightfield, BLAS build 60.8 ms; 786432 primary rays in 26.4 ms = **29.8 Mrays/s** (ray query CS).
  - **rtpipe 9/12:** the direct, indirect and indirect2 traces were right except 40 pixels each, where any-hit's ignoreIntersection on boxes was missed. Cause: the hit attributes copied into the any-hit frame were rebased twice. Fixed in rt7.
  - **rtpipe2 22/23:** recursion depth 3, linked pipeline libraries and capture/replay all correct. Failed: a trace at maxPipelineRayRecursionDepth must do nothing. Fixed in rt7: ray depth and callable count kept in the frame link.
- rt7 (build 40761f5f, both fixes): shim rtq 8/8, rtpipe 9/9, rtpipe2 19/19. Iris run queued.
- CTS on rt6 (rq-core 1168, position fetch 240 + rq-as 672) and RT pipeline CTS (rtp-core 888, rtp-as 207): queued through the lane lead.

**Not done / later**
- Quake II RTX on native HasVK RT: a later check through the coordinator.
- Not done: host AS commands, indirect AS build, AS update builds (not exposed); opacity micromap, linear swept spheres and SER (no extension).

## Batch 5: Roadmap 2026 (v31–v36, 2026-12-19)

GPU state: none of v31–v36 has a result on the real Iris yet. The Mac lock was busy for hours (Iris perf lane, fixed by
the coordinator). Results below are CPU drm-shim runs only (noop shim, 8086:0a2e), which check
compiles, API paths and crashes, not GPU output. Queued: v32c (bc64 backtrace first, then video,
probes, vdec/video/m8/tl/ut/pb/a/b/sgc2), v34 (nirc A/B against v29, hic, pb), then v29c
(di/cm1/cm2/wf, rt5), then rt6.

Profile gaps on v35 (shim vkdump, results/v35-gaps-shim.txt): Roadmap 2026 is down from 14 to 4 open
(fragment_shading_rate and its feature, now implemented in v36; copy_memory_indirect and its
feature). Roadmap 2022: only descriptorIndexing, waiting on the di list. LunarG 1.0–1.4: 0.

| Build | Adds |
|---|---|
| v31 | v29 + H.264 decode + VK_QUERY_TYPE_RESULT_STATUS_ONLY_KHR (status COMPLETE written by MI_FLUSH_DW at end/inline query; the MFD error registers are not read, as in anv) |
| v32 | + maintenance8 (runtime texel offsets in the sampler header, depth/stencil<->colour copies), shaderUntypedPointers, maxTessellationControlTotalOutputComponents 4096, VK_KHR_pipeline_binary |
| v33 | + hostImageCopy (VK_EXT_host_image_copy, core 1.4), devices with no queues |
| v34 | + shared NIR conversion patches (claude/intel-gl 8283c2a: fp16-split-fp64-round-to-odd, round-float-rtz-sign, round-f64-to-f32-directed) |
| v35 | + present_mode_fifo_latest_ready (KHR and EXT) |
| v36 | + fragment_shading_rate (pipeline and dynamic rates) |
| v37 | + copy_memory_indirect (memory), swapchain_colorspace, display_timing |
| v38 | + copy_memory_to_image_indirect, sampler2DViewOf3D |
| v39 | + ELK vec4 TES payload fix |

maintenance8. Gen7.5 samplers take one texel offset per message, in header DW2 (U 11:8, V 7:4,
R 3:0, signed 4-bit). The new shared ELK patch `../shared/elk-runtime-texel-offset.patch` packs a
uniform runtime offset into that DW2 (FS and vec4). HasVK's waterfall pass
(`anv_command_texel_offset.cpp`, after nir_lower_non_uniform_access) loops a divergent offset
until each value has had its own message, so non-constant offsets stay exact on every mip level and
with trilinear filtering. Shifting the coordinate in NIR would only be right at level 0. The probe
`tools/toff.c` covers CS/VS/FS, mips 0–3, txf and depth<->colour copies; it passes on the shim.
The ELK patch is handed to the GL lane for its crocus A/B before that lane commits it.

pipeline_binary (`anv_command_pipeline_binary.cpp`). A binary is one stage's anv_shader_bin, the
same object the pipeline cache stores. Its key is the BLAKE3 of the cache key; its data is the cache
key followed by the cache's own serialization, so it loads through the same deserialize path.
Creating a pipeline from binaries takes the cache-hit path (no modules, no hashing).
vkGetPipelineKeyKHR runs pipeline creation up to the hash and stops there with
VK_PIPELINE_COMPILE_REQUIRED; a NULL create info gives the key of shaderBinaryUUID. No internal
cache (pipelineBinaryInternalCache false), so those CTS cases report NotSupported. Shim CTS:
monolithic cases pass. The no_queues cases compare dispatch output, so they need the GPU. They also
found a HasVK crash in vkCreateDevice with zero queues (it read pQueueCreateInfos[0] and created
a 0-engine context); that is fixed.

hostImageCopy (`anv_command_host_copy.cpp`, glue in anv_image.c). The CPU copies through isl's
tiled memcpy, which handles X, Y and W tiling and Gen7 bit-6 swizzling (has_bit6_swizzle, as crocus
does). Host-transfer images get no aux surface, so transitions do nothing. Haswell's sampled
shadow copies are written along with the main surface: separate stencil (W tiling cannot be sampled),
and compressed images created block-texel-view compatible. Optimal RGB is stored as RGBX and
converted row by row. Memcpy mode copies raw tiles when the subresource owns whole tiles, otherwise
linear data at the surface's block size (the VkSubresourceHostMemcpySize it reports). Every memory
type is CPU-mappable on Haswell's LLC, so identicalMemoryTypeRequirements is true. Shim CTS query
cases: pass.

present_mode_fifo_latest_ready (common WSI, `src/vulkan/wsi`). X11 and Wayland present it on the
MAILBOX path. Each image reaches the server or compositor only once its rendering is done, the
target is the next refresh, and the newest applied image is shown, older ones dropped: that is
"latest ready", and it never tears. No GPU or display run yet: the Mac's only display belongs to the
owner's Hyprland session, which this lane does not touch. A test needs a private headless
compositor (kwin_wayland --virtual or gamescope headless are installed) under the GPU lock.

fragment_shading_rate (`anv_command_fsr.cpp`, hardware proof: Gen7.5 has no coarse pixel shading;
CPS first appears in Gfx11 3DSTATE_CPS). Coarse fragments of at most 2x2 are aligned like the
2x2 subspans the hardware dispatches as one quad, so the shader does the coarse shading itself:
- The first covered lane of each group is the owner. It interpolates at the coarse centre
  (interpolateAtOffset through the pixel interpolator); FragCoord, z and 1/w move there too.
- The other quad lanes evaluate the neighbouring coarse fragments (2 pixels away), so
  derivatives and texture LOD have coarse spacing.
- Every pixel writes the owner's outputs (quad swaps). Stores, atomics and demotes run only in
  the owner; a demoted owner discards the whole coarse fragment.
- The rate is a push constant set per draw (pipeline or vkCmdSetFragmentShadingRateKHR), so one
  shader serves all rates. Rates: 2x2, 2x1, 1x2 at 1 and 4 samples, 1x1 at 1/4/8.
- The spec sets the rate to 1x1 for sample shading, SampleMask, FragDepth/stencil export,
  interlock and a pipeline sample mask with zero bits; those limits are false here, so the shader
  is not changed in those cases.
- Primitive and attachment rates are not exposed (Roadmap 2026 needs pipelineFragmentShadingRate
  only).
Shim: the pipeline-rate CTS cases compile (a phi bug in the owner-only wrapping was found and fixed
there); results need the GPU.

copy_memory_indirect (`anv_command_copy_indirect.cpp`, v37/v38). The copy parameters are in GPU
memory. Gen7.5's command streamer cannot take addresses from memory: there is no
MI_COPY_MEM_MEM, no MI_BATCH_BUFFER_START from a register, and patching the batch is unsafe with
prefetch. So the EUs do the copies.
- Memory to memory (indirectMemoryCopy): a vk_meta compute kernel built from NIR. One 64-lane
  workgroup per command; dwords when everything is 4-byte aligned, bytes otherwise.
- Memory to image (indirectMemoryToImageCopy): every image write stays on blorp, which already
  handles X/Y/W tiling, bit-6 swizzling, HiZ/CCS state and Haswell's sampled shadow copies. Each
  destination subresource (known at record time) is copied whole to a staging buffer. A kernel
  writes the GPU-side regions into it, and blorp copies it back. The staging memory is a BDA
  allocation tracked by the command buffer and freed on reset or destroy. The per-command table
  is written through the CPU map (LLC).
- COPY_IMAGE_INDIRECT_DST is set for every single-plane and depth/stencil transfer destination.
  supportedQueues is graphics, compute and transfer (HasVK's one queue family).
- Shim: 1575 CTS cases, no crashes. The fails are pixel compares, which need the GPU. The
  compute-only and transfer-only cases are NotSupported: there is no such queue family.

sampler2DViewOf3D (v38). Gen7 samples a 3D surface at r = 0 for a 2D message, and Minimum Array
Element does not apply to sampled 3D surfaces. A sampled 2D view of a 3D slice is therefore a 2D
surface at that slice: isl_surf_get_image_surf puts the tile into the base address and the rest
into RENDER_SURFACE_STATE X/Y Offset (4-pixel and 2-row units on Gen7). Storage views are
unchanged.

EXT_swapchain_colorspace and GOOGLE_display_timing: common WSI, as anv. display_timing uses the
runtime's gate (on for KHR_display-only instances).

ELK vec4 TES payload (shared patch `../shared/elk-vec4-tes-payload.patch`, approved by the
coordinator; the GL lane A/Bs it on crocus). vec4 TES reserved `8 * urb_read_length` GRFs for
pushed patch data. That is the SIMD8 formula. vec4 maps two slots per GRF, and 3DSTATE_DS
"Patch URB Entry Read Length" counts 256-bit (one-GRF) units. With 24 pushed slots it held 96 GRFs
instead of 12, and tess_io.max_in_out...tcs_patch_writes_reads_tes_reads failed with "no register
to spill" (ResourceError, already on v29). Shim: the case compiles now. GPU run queued (v39).
Compile failures in graphics stages now log the compiler's message (mesa_loge).

Learned from (this batch): nir_lower_non_uniform_access (waterfall loop), crocus (TCS 4096 total
outputs, bit-6 swizzled tiled maps), anv anv_image_host_copy.c and anv_physical_device.c host
copy properties, the runtime's vk_pipeline.c binary key/data layout, the Khronos proposals for
maintenance8, shader_untyped_pointers, pipeline_binary, copy_memory_indirect and
present_mode_fifo_latest_ready, the Vulkan spec primsrast.adoc (coarse fragments, clamp-to-1x1
rules, required rates), anv's Gfx11+ CPS handling and radv's VRS FS lowering.

## Batch 6: GPU findings fixed (v40–v41, 2026-12-19)

Real Iris results from the v32/v34 chains, and the fixes. v40/v41 are shim-checked; their GPU chain
(claude-intel-vk-v41: toff, m8, ut, hic, nirc) is queued after tc.

| Finding (real Iris) | Cause | Fix | Status |
|---|---|---|---|
| untyped_pointers ...load.push_constant.{float64,int64,uint64}: DeviceLost; v34 nirc cut short by the same hang | ELK emitted a 64-bit MOV_INDIRECT as one UQ move; HSW has no Q/UQ (has_64bit_int false), the encoding is invalid ("destination cannot span more than 2 GRFs") | Take the IVB/CHV two-dword split when !has_64bit_int, in both paths: shared/elk-hsw-64bit-mov-indirect.patch (sha c659b0bb…347d, identical to the GL lane's copy) | approved; commit after the GPU ut run |
| toff: 908/1683 CS lod/grad divergent-offset checks, 29 VS | nir_opt_gcm (run every ELK optimisation pass) moved the waterfall's txl below the loop; it pins tex only for non-uniform handles | Mesa's nir_lower_non_uniform_texture_offset_access (as anv before Xe2, callback limits it to header-offset ops) + shared/nir-gcm-pin-tex-offset.patch (pin tex with a non-uniform offset) | asked the coordinator; shim asm has the sample inside the loop in CS SIMD16 and VS vec4 |
| toff: 195 "fetch divergent" zeros | probe bug: texelFetch outside the level is undefined | probe checks in-bounds texels only | tool fixed |
| hic identical_memory_layout x3 | normal colour images can get CCS_D, depth HiZ | identicalMemoryLayout/optimalDeviceAccess only for compressed and stencil-only | v40 |
| hic depth_stencil.s8_uint wrong values | isl's W-tile copy ignores bit-6 swizzling (Gen7 swizzles stencil) | swizzled W path after i965 intel_offset_S8() | v40 |
| hic g8b8g8r8_422 linear: abort (heap overflow) | API block size 4 bytes per 2x1 block vs isl's 2-byte 1x1 element | scale the API block size to isl's element | v40 |

Also on the real Iris (v32): H.264 decode framemd5 matches software decode on all 13 clips frame
for frame; a 634, b 1304, m8 342, video 47 Pass, 0 fail. Peak 67 °C.

pointSizeRange: 1.0–255.875 is the hardware limit (3DSTATE_SF Point Width is u8.3). The spec minimum is
64, so 511 (a profile wish) can't be reached on Gen7.5.

Learned from: i965 intel_offset_S8 (W-tile swizzle), anv_shader_compile.c (offset waterfall before
Xe2), brw_nir.c (LICM rather than GCM by default), Mesa nir_lower_non_uniform_access.

## Ray tracing: lane takeover (v42–v44, 2026-12-19)

The RT fork agent hit its turn limit. Its work (fork `~/claude-intel-vk/mesa-rt` on the M3, 19 files; the
patch was byte-identical to the fork) is committed as f922d08 and merged into the main tree as v42.

Real Iris CTS on the fork builds (before the fixes below):
- rt7 rtp-core: 550 Pass, 42 Fail, 296 NS.
- rt7 rtp-as: 1 Pass, 132 Fail, 74 NS.
- rt6 pf + rq-as: 0 Pass, 307 Fail, 605 NS.
- rt6 rq-core stopped after 19 cases (compile blowup).

| Cause | Fix | Build |
|---|---|---|
| Ray queries inside loops with constant trip counts were fully unrolled: two nested 8-iteration loops inlined 64 BVH traversals (TCS NIR 50k lines, ~390 s of compile, then "Shader too large to encode its jumps") | Loops containing rq_initialize/rq_proceed are marked dont_unroll before elk_preprocess_nir (anv_hsw_keep_ray_query_loops): that TCS is 915 instructions, compiled in <1 s; shim rq-core 1168 cases with no crash and no timeout | v43 |
| 477 of 481 Fails: no format had VK_FORMAT_FEATURE_2_ACCELERATION_STRUCTURE_VERTEX_BUFFER_BIT_KHR | Set from Mesa's vk_acceleration_struct_vtx_format_supported (the common leaf shader fetches vertices), as radv/lavapipe do | v44 |

Open:
- shaderRecordExplicitScalarOffset_{2,6}: the RT uber-kernel is 20,595 SIMD8 instructions and its
  jumps exceed Gen7.5's 16-bit JIP/UIP. Options: split the kernel, or long jumps.
- NO_DUPLICATE_ANY_HIT x2: needs the GPU run.

GPU plan (v44 chain, after v41):
- RT probes and toff, then the full groups: ray_query (49,359, of which 14,416 are opacity_micromap
  NS) and ray_tracing_pipeline (22,707).
- Runs through scripts/cts-parts.sh: lock holds <20 min, CTS_RESUME across holds, and CTS_CASE_TIMEOUT=60
  in cts.sh (kills only our deqp PID and records "timeout").

Approved RT additions, after rq/rtp pass:
- VK_EXT/KHR_opacity_micromap: micromap objects plus a lookup at triangle hits in the traversal; Mesa
  has no common micromap code.
- VK_EXT(/NV)_ray_tracing_invocation_reorder: Mesa's SPIR-V front end has none of the 33 EXT
  hit-object opcodes, so this needs new spirv_to_nir/NIR intrinsics (shared code, ask first), then
  hit objects in the RT kernel with a no-op reorder.
- VK_EXT_pipeline_library_group_handles.

## Batch 7: v39 GPU findings fixed, extension sweep (v45–v46, 2026-12-19)

v39 on the real Iris (lists: tl, vdec, fsr, cmig, cmi, v2d3, sgc):
- tl: 658 Pass. cmig: 43 Pass. v2d3: 24 Pass, 24 NS.
- vdec: 17 Pass, 11 Fail, 28 NS. fsr: 134 Pass, 66 Fail. cmi: 43 Pass, 368 Fail.
- sgc: clustered bool cases still fail; the cb repeat chain will decide.

| Finding (v39, Iris) | Cause | Fix (v45) |
|---|---|---|
| vdec: all 11 `layered_dpb` cases fail (1–18 of N frames right) | MFX has one Cb row offset for every picture. With a layered NV12 DPB, Y and UV are separate arrays with different array pitches, so the chroma of layer n > 0 was read from the wrong place | Layered NV12 video images give both planes one surface height P = align(H,32) + align(H/2,32): Y of layer n at n*P, UV at n*P + align(H,32). anv's Gfx8+ answer (isl_surf_init_interleaved_arrays) needs QPitch, which Gen7 does not have; on Gen7 QPitch follows the surface height. Single-layer views get the real plane height |
| vdec: 28 `general_layout` cases NS | VK_KHR_unified_image_layouts not exposed | v45 exposes it for one correctness run only. Held back from v46 on (coordinator): apps that see it use GENERAL everywhere, and HasVK drops HiZ/MCS in GENERAL. It ships once GENERAL keeps them where the hardware allows (resolve at the real use changes), with an A/B timing showing no loss |
| fsr: every `basic.dynamic` case rate 0 | A fully dynamic FSR group leaves state->fsr NULL, so the pipeline never enabled the coarse path | fsr_enabled also when the FSR dynamic bit alone is set |
| fsr: `basic.static` cases, wrong FragCoord derivatives at partly covered quads | Lanes evaluated positions relative to their group's owner (first covered lane). Groups in one quad with different owners were then off grid, so d/dx of y was not 0 | Positions no longer depend on coverage: the group's first lane is at the coarse centre and makes the outputs, the next lane is one coarse step on. Side effects still run in the first covered lane, and atomic results go to the whole group. A coarse helper is a group with no covered pixel |
| cmi: 404 + 182 NS ("exclusive compute/transfer queue", "only transfer") | One queue family | Compute-only and transfer-only families on the render ring, as anv/radv expose. blorp keeps the render path there (hw_flags) |
| cmi: 368 `use_after_copy` Fail (1 ULP to full mismatch) | Not yet known | New probe `tools/m2i.c`: bit-exact indirect memory-to-image copies for rgba8/rgba8 2-layer/a1r5g5b5/srgb/rgb32f/rgba32f/d16 on the Iris (in the v45 chain) |

VK_EXT_pipeline_library_group_handles (v46): library groups already keep their handles when linked.

Extension sweep (shim vkdump v45 compared with anv, radv and lavapipe). Not exposed yet, each to be
checked against Gen7.5 hardware and then implemented or given a reason:
- Likely driver or software work: custom_border_color, border_color_swizzle, depth_bias_control,
  depth_range_unrestricted, attachment_feedback_loop_layout and its dynamic_state,
  memory_priority, map_memory_placed, external_memory_host (i915 userptr), zero_initialize_device_memory,
  legacy_dithering, legacy_vertex_attributes, shader_uniform_buffer_unsized_array,
  image_sliced_view_of_3d, ycbcr_2plane_444_formats, nested_command_buffer,
  multisampled_render_to_single_sampled, extended_dynamic_state3 (rest), graphics_pipeline_library,
  discard_rectangles, fragment_shader_barycentric, shader_fma, maintenance10/11/12,
  KHR_device_address_commands (also needed by KHR_opacity_micromap), internally_synchronized_queues,
  device_fault, shader_abort, shader_constant_data, shader_float8, shader_bfloat16,
  performance_query (i915 OA on HSW), descriptor_buffer, descriptor_heap, device_generated_commands,
  cooperative_matrix_maintenance1, custom_resolve, image_compression_control,
  pipeline_protected_access, hdr_metadata (WSI).
- Gen9+ hardware in anv; emulate or record why not: sampler_filter_minmax, shader_stencil_export,
  fragment_shader_interlock, post_depth_coverage, conservative_rasterization,
  rasterization_order_attachment_access, shader_image_atomic_int64, blend_operation_advanced,
  mesh_shader, shader_early_and_late_fragment_tests.
- RT, approved, after rq/rtp pass: opacity_micromap (EXT, KHR), ray_tracing_invocation_reorder.
- RT kernel size: shaderRecordExplicitScalarOffset_{2,6} build a 20,595-instruction SIMD8 kernel
  from 5 stages of about 340 NIR instructions each (58 64-bit ALU ops each). Gen7 JIP/UIP are
  16-bit in 8-byte units (±256 KiB), so the dispatcher loop's back edge does not fit. Fix options:
  smaller int64/fp64 lowering in RT kernels, or an ELK trampoline for far WHILE (shared code).

## R-0687 final series (2026-12-19)

`FINAL_SERIES` (with `final/`) contains the v48 lane tree rebased onto the shared base, tree d8ea3a6… (= intel-perf 8246fd2 = intel-gl
3ec3217; claude-elk with hsw-l3-dc reversed). Layout: 17 shared NIR/ELK patches, one per file, then hasvk-v48.patch, then
hasvk-v49-rt-64bit.patch as optional. The series builds on the M5 (lib b19acdf8…, no expat-2.9 symbols) and loads on
command-mbp's own libraries under the noop shim (Vulkan 1.4.370). Iris evidence: the v48 targeted lists and the v49 t-rt2 list.
Left out: unsized UBO arrays, ray queries inside RT stages lowered per stage (AS crash fix), Batch 7 items not yet run on the Iris.
Full dEQP-VK: scripts/full-cts.sh (for the bundle owner).
Expat: the v47–v49 libs were built against expat 2.9 headers and needed XML_GetCurrentByteIndex64, which the MacBook's
expat 2.8.2 doesn't have, so the probes couldn't load them. CTS still ran, because its library path carries a newer expat.
Builds now use expat 2.8.2 headers (tools-copy/target-include).

#### Pending after the full run: v51 far loops (shim-checked only; not in FINAL_SERIES)

The two large RT cases (shaderRecordExplicitSTD430Offset_1/_3, SIMD8 programs of 19,475 and 20,013 instructions) went over Gen7's 16-bit jumps; the limit is 16K instructions. A debug build showed which jumps: the dispatcher loop's WHILE, an IF that covered the whole dispatcher, and, before that, the IF/ELSE between traversal and bodies.
- `shared/elk-gfx7-far-loop-pads.patch` (ELK, approved by the coordinator; GL lane told). Once a loop body has grown 15,872 instructions past its start (or past its last pad), the FS generator emits a landing pad: `else JIP=+2` followed by an unpredicated `while` back to the previous landing point, and the loop's WHILE jumps to the newest pad instead.
  - Why this rather than a JMPI trampoline: only the WHILE-looping channels ever reach the pad, and both pad instructions are structured jumps, so the per-channel IP rules hold. JMPI moves the whole thread, and its effect on disabled channels isn't documented. IGC uses JMPI only for uniform branches.
  - BREAK/CONTINUE/ENDIF/HALT resolution skips pads, and finds a loop's start by following its pads.
  - Forward IF/BREAK jumps can't be padded: channels wait at their target, and a skipped pad would strand them. Those are handled in HasVK instead (next item).
- `final/post/hasvk-v51-dispatcher-short-jumps.patch`: the traversal and the shader bodies become sibling IFs on the state read at the loop top, the loop exits at the bottom next to its WHILE, and the out-of-range early return is removed. nir_lower_returns had put the whole dispatcher in its ELSE; out-of-range lanes now start with next = DONE instead. The behaviour is otherwise the same.
- Shim: the 7 shaderRecord cases all compile now. Both big programs report "jumps fit".
- Asm A/B (INTEL_DEBUG=vs,tcs,tes,gs,fs,cs, final compacted code, 258-case sample covering graphicsfuzz, loops, compute, subgroups, tessellation, geometry, UBO/SSBO layouts, textures, draws, descriptor buffers and the RT lists):
  - pads only vs v50: 446 programs, byte-identical
  - v51 vs v50: every dumped program identical in all 257 common cases; the only differences are the two RT cases that now compile
  - RT dispatcher kernels are internal and not dumped
  - the crocus GL probes were not run for this A/B
- `final/post/hasvk-use-shared-elk-fp16.patch`: HasVK now calls elk_nir_lower_fp16_gfx7 / elk_nir_widen_16bit_temps_gfx7 from the GL lane's shared patch (b82d16cc…), and anv_hsw_fp16.cpp is removed. The moved code matches mine except for the names. Asm A/B with 40 extra float16 cases added: 471 programs, 1,121,820 lines, byte-identical.
- Iris job: `~/claude-intel-vk/v51/chain.sh` (the v50 lists plus the far-loop cases in t-rt2). It starts after the full run.

### Pending after the full run: v50 (shim-checked only; not in FINAL_SERIES)

`final/post/hasvk-v50-pending.patch` applies on top of hasvk-v49-rt-64bit.patch. Iris job: `~/claude-intel-vk/v50/chain.sh` on command-mbp. Start it by hand once the bundle run has freed the GPU. It runs the probes m2i/toff/rtq/rtpipe/rtpipe2, then t-rqrt, t-uba, t-rt2 and cb, 114 cases in all.
- Ray queries inside RT stages are now lowered per stage, before function temporaries become scratch offsets; the dispatcher pass skips queries it can't find instead of dereferencing a null hash entry. Shim: the SIGSEGV in ray_query.acceleration_structures.flags...chit_shader...0_update_compaction_0_bottomgeneric is gone; the run now ends with results, no crash.
- Clustered and/or on bools: ELK lowers boolean reductions on HSW, and for cluster size 4 that emits quad_vote_all/any, which ELK has no code for. That explains the 6 deterministic cb failures, while xor, which has no quad shortcut, passed. HasVK now lowers boolean reductions itself, before its existing quad-vote lowering. The fix is HasVK-only, with no shared change. Shim INTEL_DEBUG=cs over the cb list: 316 quad_vote in the final NIR with v48, 0 with v50.
- VK_EXT_shader_uniform_buffer_unsized_array: exposed. Shim: 37 cases compile and run without a crash; pixel results need the GPU.
- Expat: v50 is built with the expat 2.8.2 headers, and the probes load it on command-mbp's system libraries.

## Batch 7, v46–v47: extensions added (shim-checked; Iris runs queued)

| Extension | How on Gen7.5 | Learned from | Not exposed, with reason |
|---|---|---|---|
| VK_EXT_custom_border_color, VK_EXT_border_color_swizzle (v46) | 512-byte SAMPLER_BORDER_COLOR_STATE per sampler from a reserved pool (1024). Float formats use DW0-3; integer formats use DW16-19, packed by channel width (8/16/32, RG32 green in DW18), with missing channels 0 and alpha 1. New C++ unit anv_command_border.cpp | crocus_upload_border_color (GFX_VERx10 == 75), i965 gen7.5 | customBorderColorWithoutFormat: the integer layout depends on the format's channel width (PRM SAMPLER_BORDER_COLOR_STATE) |
| VK_EXT_legacy_dithering (v47) | BLEND_STATE_ENTRY Color Dither Enable (gen6/7 DW1 bit 12). Set from the pipeline flag or the subpass flag, which the runtime drops from state->pipeline_flags | anv genX_gfx_state.c (Gfx8+ BLEND_STATE field) | none |
| VK_EXT_depth_bias_control (v47) | depthBiasControl and depthBiasExact (3DSTATE_SF applies the formula with no extra scaling) | anv | floatRepresentation and leastRepresentableValueForceUnormRepresentation: Gen7.5 has no Legacy Global Depth Bias Enable (added in Gfx8). The constant is always scaled by r, and for D32_SFLOAT r depends on each primitive's exponent, so no fixed rescale gives either representation for every format |
| VK_EXT_attachment_feedback_loop_layout (v47) | The layout maps to attachment, input and sampled usage. anv_layout_to_aux_state then selects pass-through CCS_D and no HiZ (Gen7.5 can't sample HiZ). The depth/stencil self-dependency forces PixelShaderKillsPixel | anv | none |
| VK_EXT_attachment_feedback_loop_dynamic_state (v47) | PixelShaderKillsPixel merged into 3DSTATE_WM at draw time when the pipeline has the state dynamic | anv | none |

Build note: since 2026-12-19, M5 builds use only this lane's own copies of the host tools, mesa_clc, vtn_bindgen2, glslang and the x86_64 sysroot. They live in /mnt/command-os/work/claude-intel-vk/tools-copy, copied read-only from the other session's /var/tmp/intel74 and command-mesa-toolchain, with checksums in tools-copy/SOURCES.sha256. The cross file is cross64-own.ini.

## Adaptive render graph capability files (R-0681/R-0683)

`tools/caps.py KIT vkdump-device.json cts-summary.txt [costs.json]` writes `results/KIT/caps-KIT.json`.
The file holds the API version, extensions, true features, renderer limits, RT properties, queues,
heaps, per-list CTS outcome on the Iris, measured costs, and `graph_fallbacks`: every missing feature
or extension that would make the graph drop a pass. Everything in it is what the driver reports
on the Iris (the vkdump is taken inside the GPU lock); nothing is filled in by hand. Each newer kit
that runs on the Iris gets a file.

First file: `results/v32/caps-v32.json` (v32, the newest kit with an Iris vkdump).
- Clean lists: a, b, bc64, m8, video.
- Lists with failures (fixed in later kits, waiting on GPU runs): pb, sgc2, tl, ut, vdec.

v32 graph fallbacks, each a driver limit to remove:
- RT pipeline, ray query, AS: merged in v42+, Iris CTS pending.
- pipelineFragmentShadingRate: v36+.
- descriptorIndexing: di39 pending.
- samplerFilterMinmax, mesh/task shaders, attachment VRS, pixel interlock.
- descriptor_buffer, graphics_pipeline_library, conservative raster, stencil export.
- fragment_shader_barycentric, image int64 atomics, unified_image_layouts.
All of these are on the Batch 7 list. Measured costs: none yet from this lane (RT pass times come
with the v45 RT runs).

## On the screen (R-0684, R-0685, R-0686)

- `scripts/session-env.sh` reads WAYLAND_DISPLAY, XDG_RUNTIME_DIR and DISPLAY from the live compositor's own
  environment (plasmashell/kwin under KDE; Hyprland's Xwayland/shell children until the switch).
- `scripts/show.sh TITLE FILE...` opens a terminal on the MacBook screen (konsole, else foot) that follows a job's
  logs. Every dEQP chain from v46 on gets one; the viewer is stopped by its recorded PID.
- `scripts/game.sh W H CMD...` runs any game nested in Gamescope on the live session, uncapped (`--framerate-limit 0
  --immediate-flips`), inside bin/gpurun.sh as usual.

## Downloads (R-0673: official upstream only; URL, size, licence, checksum)

| What | Source | Size | Licence | Checksum / commit |
|---|---|---|---|---|
| Haswell PRM vol 8 Media VDBOX, vol 2b Instructions (Intel official) | https://cdrdv2.intel.com/v1/dl/getcontent/690978 and /690808 | 1552008 B, 10021885 B | Intel PRM (open-source documentation) | sha256 3857e1c570d5ef7f4fd8bf12cd2a26f88c139798bede989fdaee31da14694663, b40fa73d271c51fba5a4c75b479cfdfe34fd78dede0d49c4c7da352b61367e66 |
| intel-vaapi-driver source (git) | git clone --depth 1 https://github.com/intel/intel-vaapi-driver.git | 39 MB | MIT | commit fd727a4e9cb8b2878a1e93d4dddc8dd1c1a4e0ea |
| Khronos CTS video samples, H.264 only (avc/clip-a.h264, avc/clip-c.h264, avc/4k_26_ibp_main.h264), listed by VK-GL-CTS external/fetch_video_decode_samples.py | https://storage.googleapis.com/vulkan-video-samples/avc/<name> (Khronos GCS bucket) | 1860 B, 1996 B, 176375 B | Khronos CTS test data (the script and CTS are Apache-2.0; the bucket states no separate licence) | sha256 b119d5d6…333c, fab2665b…6388, 1b6c2fa6…042f (match the CTS script) |
| glslang (host tool on the M5 guest, for Mesa's build-time GLSL->SPIR-V: ASTC/ETC2 emulation, BVH) | git clone --depth 1 https://github.com/KhronosGroup/glslang.git | 5.8 MB .git, 216 MB with build | BSD-3-Clause / Apache-2.0 / MIT mix (upstream LICENSE.txt) | commit 3bd74a3775e0a65710cbc2d40e9e5e1fc9046342; inst/bin/glslang sha256 81034110ab2c… |

## Language (R-0663: new driver code in C++ or Rust)

New driver logic goes in C++ units; existing C files get minimal call-site edits only.
- `src/intel/vulkan_hasvk/anv_hsw_fp16.cpp` (C++; was written as C first, ported before commit).
- elk changes are in C++ files (elk_fs_nir.cpp, elk_vec4_nir.cpp, elk_vec4_generator.cpp).
- Edits to existing HasVK C files (anv_device.c, anv_descriptor_set.c, genX_cmd_buffer.c,
  anv_batch_chain.c, anv_pipeline.c, anv_private.h): feature flags, call sites and the
  update-after-bind refresh, which sits inside existing genX C code (it shares
  emit_binding_table's static helpers). That refresh is listed for a move to C++ when genX gains
  a C++ unit.
- No whole new C files in the driver patches. The test tools in tools/*.c are host test
  programs, not driver code.

## Learned from

fp16: nir_lower_bit_size use in turnip/v3d, radv 16-bit lowering, elk's own F16TO32/F32TO16
packing. Bindless samplers: elk FS sampler_handle (anv Gen9 route) and the HSW PRM sampler
message header (M0.3 Sampler State Pointer, Vol 2a/7 "Message Header"). Update-after-bind
refresh: radv/turnip patch descriptors at submit; here the binding-table entries are rewritten at
vkQueueSubmit from a per-command-buffer fixup list. Pi lane claude/pi5-vk14 (tools, method), Codex's mesa27 recipe (read only), anv (same tree) for
the extension ports, radv for compressed-format emulation and RT.

## Next

Batch 1: cheap promotions and ports from anv (KHR index_type_uint8, load_store_op_none,
vertex_attribute_divisor, line_rasterization, depth_clamp_zero_one, maintenance7–9,
maximal_reconvergence, quad_control, compute_shader_derivatives, subgroup clustered and extended
types, swapchain_maintenance1, mutable_descriptor_type, dynamic_rendering_unused_attachments,
attachment feedback loop, legacy_vertex_attributes, image_sliced_view_of_3d, custom border
colour), then shaderFloat16, descriptor indexing within the binding-table limit, ETC2/ASTC,
ray tracing, video.
