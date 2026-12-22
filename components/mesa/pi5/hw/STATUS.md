# Pi 5 hw lane (claude/pi5-hw): status

The owner's question was "Try to get the hardware to do it. Are we sure the hardware is emulated?" (R-0668).
`AUDIT.md` sets out, for each emulated feature, whether the V3D 7.1 hardware can do it itself. `LOG.md` records each
experiment.

## Files

| Path | What |
|---|---|
| `AUDIT.md` | 50-row table: feature, where it is emulated, the hardware evidence, and a verdict |
| `LOG.md` | GPU experiments on the Pi, in order |
| `hw-tess.patch` | Hardware tessellation, the handover patch (build h22): the whole stack from clean Mesa 5040b58efe, i.e. Pi5-next + MR !46863/!43506 + the hw lane fixes. No probe hooks or experiment knobs; keeps `V3D_HW_TESS`, `V3D_HW_TESS_STATS`, `V3D_TESS_VPM` |
| `hw-tess-delta.patch` | The same code as a delta on top of the Pi5-next tree (MRs + hw lane fixes) |
| `probes/tileprobe.cpp` | Scanout layout byte proof: renders x/y, exports a dma-buf, checks raw bytes against UIF/SAND/T/linear models (E15) |
| `probes/guardprobe.cpp`, `barprobe.cpp`, `patchprobe.cpp`, `restartprobe.cpp` | Tessellation probes for the KHR guarded per-patch case, barrier() with 17..32 vertices, per-patch stores and restart inside patches |
| `scripts/combine.sh`, `scripts/run-m5.sh` | The combined-lane build, in lane `gl27-claude-hw` (`R=claude-hw`) |
| `scripts/refsrc.sh` | Rebuilds the clean 5040b58efe tree and the Pi5-next tree from `parent.tar.zst` (M5 guest, tmpfs) |
| `scripts/pi-list.sh` | One CTS list under the GPU lock. Prints the pass/fail counts, the seconds, and the GPU resets inside its own lock window |
| `scripts/pi-probes.sh` | Runs a file of probe command lines under one lock (per-line timeout). Stops at the first GPU reset |
| `probes/texprobe.cpp` | TMU probe: draws a texture into RGBA32F and prints the pixels. Raw wrap codes, sampler bits and texture types come from `V3D_HW_PROBE` |
| `probes/gsprobe.cpp` | Vertex-stream probe: GS + TF capture with a raw TF stream number and GS header bits |
| `probes/tfuprobe.cpp` | TFU SAND128 to raster (NV12, P030 to P010): checks the output against the input, and times it against the CPU detile |

## Current result (chain M, kit-h22, 2026-12-19)

- dEQP-GLES31 tessellation 437/437 in 20 s (emulation on the same kit: 399 pass, 32 fail, 712 s).
- KHR-GLES32 tessellation 259/259; dEQP-VK tessellation 492 pass, 0 fail; all tessellation probes pass; 0 GPU resets.
- barrier() with more than 16 output vertices runs as one packed QPU thread (`v3d_tcs_pack.cpp`) on GL and v3dv.
  The no-TSY branch in `emit_tcs_barrier` remains only as an unreachable safety net, with a one-time warning.

## Learned from (best open source first)

- **MR !46863** "v3d: implement tessellation shaders" (Rusi Genev, draft, 37 commits). It holds the compiler stages
  (TCS and TES as QPU stages over VPM, using LDVPMP/STVPMP and IID), the VPM solver and the gallium state emission.
  Upstream reports 406/406 dEQP tessellation cases on a Pi 4.
- **MR !43506** "v3dv,broadcom: Wire tessellation" (JaeHoon Lee, Pi 5). It holds v3dv pipelines, the
  `tessellationShader` feature and limits. Its compiler half is the same API as !46863, so the compiler is taken from
  !46863.
- Igalia's v3d GS work (`v3d_nir_lower_io.c` GS VPM layout, `compute_vpm_config_gs`) is the model both MRs follow.
- freedreno/turnip and radeonsi, for the hybrid of hardware tessellation with a fallback path (they never need one).
  asahi, which emulates tessellation in compute for want of a hardware tessellator. Our patch route is the same
  design, kept here only as the fallback.

## Hardware tessellation (audit #1–#4)

The port is the two MRs, rebased onto Pi5-next (conflict resolutions listed in `LOG.md`), plus a hybrid router in
`patches/route.hpp`:
- Each TCS/TES object holds both a hardware object and the emulation NIR.
- A `GL_PATCHES` draw goes to the hardware tessellator when `hw_tess_ready()` accepts it: all variants compile and the
  VPM solver finds a configuration.
- Otherwise it takes the old compute route: with stream output bound, with indirect counts from stream output, or
  with `V3D_HW_TESS=false`.

- Stream output goes to hardware by default since build h6 (`V3D_HW_TESS_XFB`).

**Current state (2026-12-19), measured on the Pi** (LOG E8–E10):
- **Fix on top of the MRs (build h12 knob, h13+ default):** the TES reads its per-vertex inputs with `LDVPMG_OUT` on
  7.1 as well. The MR's `LDVPMG_IN` returns the VS segment. tessio: 0/72 patch shapes correct before, 72/72 after.
- **GLES31 tessellation:** 434 of the 436 non-barrier cases pass in 24 s, all on hardware (0 fallbacks).
  - The two point-size cases are fixed in h14 (variants compiled for the effective primitive), not yet re-run.
- **Vulkan tessellation:** parts 1 and 3 without barrier tests: 92/0 and 123/0.
- **Open:** the TCS barrier with more than 16 output vertices hangs (TSY quorum 2), so experiments are running. If no
  hardware form works, the fallback is emulation, used only for a TCS with a barrier and more than 16 output vertices.
- **Timing (E12):** on the same kit and the same 436 GLES31 cases, hardware takes 21 s with 436 pass; emulation takes
  720 s with 399 pass and 31 fail.
- **Restart (E12):** the driver trimmed the count of a restart-indexed GL_PATCHES draw, which dropped the last patch.
  Fixed in h16.
- **Barrier with more than 16 output vertices (E11–E13):** no hardware barrier orders QPU threads.
  - h18 compiles such a TCS to run in one thread: `v3d_tcs_pack.cpp` (C++, new). It splits the body into phases at
    the barriers, and each lane runs invocation i, then invocation i+16.
  - **Known correctness gap:** with a barrier inside control flow (Vulkan SPIR-V allows it), the phases cannot be
    split. The copies then run one after the other with a one-time warning: this can race, but it cannot hang.
- **Learned from:** llvmpipe/draw's serial TCS invocations per barrier phase, and `nir_cf_list_clone` as
  `nir_opt_loop_unroll` uses it.

## One-pass ASTC decoder, COMMAND_ASTC_FAST (row 12, R-0678; for 0065/0062 and v3dv)

Source: `probes/astc_decoder_fast.glsl`. It extends the Granite-based decoder that 0065 uses, and the old path
is unchanged when `COMMAND_ASTC_FAST` is not defined.
- **Why:** the old shader runs one invocation per texel in (bw, bh, 4) workgroups, and every invocation
  repeats the whole block decode: block mode, integer-sequence decode of every weight, and endpoints.
  - 12x12 gives 576-invocation groups. That is over V3D's 256, so the driver splits them in
    fixed_compute.cpp; the old 12x12 run timed out at 300 s (E18).
  - Measured at 2048², the old path is 2–5x slower than one A76 core.
- **Layout:** the host defines `COMMAND_ASTC_FAST`, `ASTC_BW`, `ASTC_BH` and `ASTC_BD`.
  - Each workgroup has 64 lanes. It decodes 64/texels whole blocks (4x4: 4 blocks), or one block whose lanes
    loop over its texels (12x12: 144 texels over 64 lanes).
  - Dispatch is (ceil(nbx / blocks_per_group), nby, nbz).
- **Phase 1:**
  - Every lane of a block decodes the block mode, which is cheap.
  - The block's weights (at most 64) are split over its lanes into `shared int s_w[BPW][64]`.
  - Lane p decodes partition p's endpoints and decode mode into shared memory.
  - Errors go into a shared flag (atomicOr). Then one barrier; nothing returns before it.
- **Phase 2:** each texel does only:
  - infill from shared weights (bilinear 2D, simplex 3D; the same integer math as the spec);
  - partition choice (2D through the partition LUT indexed with the block size, not gl_WorkGroupSize; 3D
    through the hash);
  - interpolation and the fp16/8-bit encode;
  - a store with a bounds check.
  - Void-extent and error blocks are handled once per texel without phase-1 work.
- **Proof so far:** bit-exact against astcenc 5.3 on M5 softpipe for all 14 2D and all 10 3D sizes, LDR and
  HDR, including void-extent and error blocks (E19). Softpipe gives no speed figure.
- **Pi speed run, prepared and not run** (the GPU belongs to the R-0687 full run):
  - Command: `PROBE_TIMEOUT=220 ~/claude-hw/pi-show.sh ~/claude-hw/kit-h23p ~/claude-hw/lists/o7.cmds ~/claude-hw/runs/o7`.
  - What it runs: fast vs old at 2048² for 4x4, 6x6, 8x8 and 12x12 (old: no 12x12), and 3D at 128³ for 3x3x3,
    4x4x4 and 6x6x6, each against one-core astcenc, plus a fifth line with `ASTC_PACK=2`. Five lines, at
    most 18.3 min.
  - Binaries: `bin/astchdrprobe5` sha256 f41115aa…, `bin/astc_decoder_fast.glsl` f5f563c2….
- **Two texels per lane (`ASTC_PACK=2`, E20):** blocks per group = clamp(64·PACK/texels, 1, 8), lanes per block
  = 64/BPW. At 4x4 that is 8 blocks of 8 lanes, so the block-mode decode and endpoint setup each lane repeats
  serve two texels. Shared memory is sized for 8 blocks (about 3.3 KB). Bit-exact on softpipe at PACK 1 and 2
  for all 2D and 3D sizes.
- **Vulkan / v3dv binding (E20):** the same file compiled with glslang `-V` (`VULKAN`) plus
  `-DCOMMAND_ASTC_FAST` (2D) or also `-DCOMMAND_ASTC_3D` (3D blocks).
  - Specialization constants: 0 BW, 1 BH, 2 DECODE_8BIT, 3 BD, 4 PACK.
  - Descriptor set 0 is upstream `vk_texcompress_astc`'s layout (dst storage image 0, src 1, LUTs 2–6,
    partition table 7), and the push constants are the same 20 bytes. v3dv can therefore reuse
    `vk_texcompress_astc_init` for the LUTs and layouts and create only its own pipelines. Dispatch math is in
    `probes/astc_fast_dispatch.h`.
  - Both modules pass `spirv-val` (vulkan1.1), and the header compiles as C99 and C++.
  - Not run on any Vulkan device: the M5 kit has no Vulkan software driver, and v3dv needs the Pi.
- **Where the decoder stores (TFU/UIF test design, E21):** prepared as o8, not run.
  - The decoder already writes the final layout: V3D's TMU imageStore writes UIF textures directly, and a
    4x4 block of RGBA16 texels is one contiguous 128 B piece of a UIF column. So the TFU could only help as
    "write linear (raster), then convert", which adds a pass.
  - `probes/tfustoreprobe.cpp` measures three things with a block-shaped kernel (64 lanes, four 4x4 blocks
    per group), for RGBA8 and RGBA16F at 1920x1080, 2048² and 4096²:
    - (a) imageStore into a UIF driver texture;
    - (b) imageStore into a LINEAR GBM dma-buf texture (EGL_EXT_image_dma_buf_import +
      GL_EXT_EGL_image_storage);
    - (c) (b) plus a full-size, same-format glBlitFramebuffer to UIF, which v3d_blit() sends to the TFU first.
  - Every mode checks every texel. The blit check clears its target first, so a blit that did nothing fails.
  - Expected: (a) wins. If so, the decoder stays as it is.
  - The real saving is elsewhere: decode straight into the final RGBA16F/RGBA8 texture through a UINT view
    of the same memory. That is the level/format alias of hw24 (`v3d_level_alias.cpp`), and it removes the
    temporary image and its copy that 0065's route may make. Tell the GL lane once o7 and o8 have numbers.
  - softpipe check: (a) passes for both formats, 0 bad texels. (b) and (c) need the Pi's GBM device.
  - Command: `~/claude-hw/pi-show.sh ~/claude-hw/kit-h23p ~/claude-hw/lists/o8.cmds ~/claude-hw/runs/o8`,
    3 lines, 10 s each. Binary `bin/tfustoreprobe` sha256 in LOG E21.
- **Next, after the Pi numbers:** pick PACK per block size from the o7 timings.

## Downloads (R-0673)

- CTS sources, Apache-2.0, all from raw.githubusercontent.com/KhronosGroup/VK-GL-CTS/main:
  - `modules/gles31/functional/es31fTessellationGeometryInteractionTests.cpp`: 3450 lines, sha256 789365da…e87f.
  - `external/openglcts/modules/glesext/tessellation_shader/esextcTessellationShaderTessellation.cpp`: 2903 lines,
    sha256 baff92a0….
  - `esextcTessellationShaderBarrier.cpp`: 991 lines, sha256 dfc31c84….
- Used for reading only; kept in `~/Developer/command-build/claude-hw-ref/cts/`.

## Tools

- `scripts/shimrun.sh KIT PROBE.cpp OUT -- args`: builds and runs a probe in the M5 guest against the no-device DRM
  shim. It compiles every stage (V3D_DEBUG=nir dumps them) but executes nothing, so it proves nothing about the
  hardware.
- `scripts/chain.sh STEPS OUT`: runs every Pi step under one GPU lock (19 min cap), following the queue rule.

## Owner rules applied in this lane

- R-0673, downloads: only official upstream sources. Fetched so far:
  - MR !46863 and !43506 as git refs from gitlab.freedesktop.org (`mesa/mesa`, MIT).
  - `es31fTessellationTests.cpp` from github.com/KhronosGroup/VK-GL-CTS `main` (Apache-2.0). Read only; not built in.
- R-0663, C++/Rust for new driver code:
  - The hybrid router (`patches/route.hpp`) is C++.
  - Still in C: the MR ports (upstream C files), and these small additions of mine:
    - `v3dX(hw_tess_ready)` in `v3dx_draw.c`
    - the `V3D_TESS_VPM` experiment knob in `vir.c`
    - the `V3D_HW_PROBE` hooks in `v3dx_state.c`, `v3d_program.c` and `v3d_nir_lower_io.c`
    - the stats line in `v3d_context.c`
  - The probe hooks and the knob are test-only and come out before the patch is handed over.
  - `v3d_hw_tess_ready` stays as about 35 lines of C glue in `v3d_program.c`. The port to C++ was tried
    (build h7a) and failed:
    - `v3d_context.h` is not C++-clean: `v3d_bufmgr.h` has a field named `private`, and `v3d_cl.h` relies on
      implicit `void *` conversions.
    - Wrapping it in `extern "C"` breaks the util templates.
    - Making it compile would mean editing upstream headers, against the rule to keep upstream C edits minimal.
  - The routing decision itself is C++ (`route.hpp`).
  - The probes are test programs, not driver code. `tfuprobe.cpp` was converted from C.
