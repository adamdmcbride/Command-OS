# Intel MacBook driver performance lane (R-0674)

Target: Command OS MacBookPro11,1 (i5-4258U, Iris 5100 GT3 Gen7.5, 40 EU, no eDRAM), Crocus (GL/ES),
HasVK (Vulkan), elk, i915 on kernel 7.4.0-rc7-command-hsw13. Branch `claude/intel-perf`.
Codex's earlier work is mapped in [CODEX_PERF_MAP.md](CODEX_PERF_MAP.md); nothing here repeats an item
that map lists as done or rejected.

## Where things are

| What | Where |
| --- | --- |
| Source (M5 guest) | `/mnt/command-os/work/claude-intel-perf/base`: `cp -a` of `claude-elk/mesa` (upstream 7fb148e3 + Codex core27 + On-N = native-v source) with `claude-hsw-l3-dc.patch` reversed. Local git: `8246fd2` = base, one branch per experiment. |
| Builds | `scripts/vm-build.sh` (Crocus -O2 like the installed Crocus, HasVK -O3 -march=haswell like native-v; Codex's `avx64.ini` and tools, a private copy of the intel-gl lane's `sys64` sysroot). Kits: `kit-<tag>/` laid out like the Mac's `native-cf`. |
| Mac | `~/claude-intel-perf/{scripts,kits,runs,sdb,dl}`; drivers only through env vars (`scripts/drv-env.sh`). |
| Benchmarks | `scripts/bench.sh` (one pass, GPU lock + cooling request + 95/98 °C guard + 10 Hz sampler of gt_cur/gt_act/RC6/temperature), `scripts/campaign.sh` (rounds with rotated driver order, cooled to 55 °C before each pass), `scripts/summarize.py`. |
| Shader statistics | shader-db (official repo, MIT, `6ec45089`, 4,263 tests incl. godot3.4, 0ad, supertuxkart) with its `run.c` cross-built on the M5; `scripts/sdb.sh` compiles on the Mac under the lock. |

## Baseline facts checked

- **The app default is HasVK CF, not native-v.** `~/.config/environment.d` points every new app at
  `mesa27-7fb148e3-native-cf` (HasVK 1.4.371, built 17 Dec). CF and native-v share the same Crocus
  (`libgallium-27.0.0-devel.so` sha256 `5dce3ba1…`, identical in both). So for GL the native-v source is
  the shipped source; for Vulkan, CF adds Codex's AH/AI/AY/BZ/CC/CF patches and profile-guided
  optimisation on top of V. A/B tests here compare two of this lane's own builds with identical options,
  and each campaign also runs installed CF as a reference.
- The compositor (Hyprland) still uses system Mesa 26.3.2 (Codex's note, still true). **For the owner;
  not changed.**
- No root is used. GPU clocks follow i915's default RPS (200–1,100 MHz), so every run records the
  actual frequency and the results include FPS per 100 MHz.

## Step 1: upstream gap (done 2026-12-19)

**Mesa since the pin.** `7fb148e3` (16 Dec) to origin/main `977b002d` (19 Dec): 298 commits.
Zero touch elk, Crocus, HasVK, isl, blorp, intel/common or intel/dev. Shared paths: NIR 33, spirv 7,
util 5, vulkan 3, gallium aux 17. Performance-relevant ones for Haswell, all small:

| Commit | What | Effect on Haswell |
| --- | --- | --- |
| `c702d5c5081` nir/lower_wpos_ytransform: optimize abs(ddy) | fewer ALU ops in GL shaders that read gl_FragCoord with a flipped Y | Crocus FS, tiny |
| `15d52443446`, `34b98ec3ac8` opt_algebraic shift/isub patterns | algebraic cleanup | tiny |
| `49bd480da27`, `9410e002446` find_msb lowering | only for hardware without find_msb; Gen7 has it | none |
| `4e40e798cfb`…`26da62405b9` nir/range_analysis (7 commits) | faster range analysis | compile time only (less stutter) |
| `8482b687272`, `0ba2a2a31d5`, `0ff08b6e2c4` NIR block list | faster CFG walks | compile time only |
| `4fee582ed15` vulkan/frame_pacer | common Vulkan runtime pacer | not used by HasVK today |

Conclusion: **getting current with Mesa gives Haswell nothing measurable**; the pin is three days old.
The gap that matters is what brw (Gfx9+) and iris/ANV gained after elk/Crocus/HasVK forked off.

**brw → elk since the fork** (`e6022281f27`, 19 Jan 2024; 2,600+ brw commits, 152 perf-looking).
Ranked, not already in elk at the pin (stats are brw's, on Skylake or later; none measured on Gen7):

| # | brw commit | Change | brw stats | elk place | Size | Gen7.5 note |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | `be26012f1d9` | copy prop + DCE + **register coalesce after lower_regioning** | SKL −0.45% instr (12,290 helped), TGL −1.1% spills | `elk_fs.cpp` optimize() | S | Confirmed missing at the pin (5686–5692). Gen7 regioning is stricter, so likely bigger. **First experiment.** |
| 2 | `7a460c0e4d3` (+`dfc2a89d960`) | scheduling mode chosen per block | DG2 traces +1–3.6% fps | `elk_fs.cpp`, `elk_schedule_instructions.cpp` | M–L | same 128-GRF budget |
| 3 | `67f0fc62fdd` | logical ops → predication | SKL −0.64% affected instr | new pass | M | f0/f1 exist |
| 4 | `08d71730caa`, `c6a8b382fd0`, `09450faf6a1`/`b967942b642`, `08fe7988d7f` | cmod propagation: same-source, partial-write relax, rerun after scheduling, NOT→MOV | −0.02…−0.07% instr each | `elk_fs_cmod_propagation.cpp`, vec4 twin | S | also fits vec4 |
| 5 | `d0a7792b03f`, `1a5aecdcaa3`, `a9b67ad0954`, `f30ebdf012b` | spill code: no repeated unspill per instruction, shared spill regs, scratch slot reuse, skip dead unspill | ICL/SKL −1.04% fills; scratch −3.4% | `elk_fs_reg_allocate.cpp` | S–M | scratch bandwidth matters most on a 25.6 GB/s shared bus |
| 6 | `3f151c03af3`… | fsign in NIR | −0.05% | NIR | S–M | helps vec4 too |
| 7 | `6da4649191d` | dead flag writes | SKL −0.21% affected cycles | `elk_fs_dead_code_eliminate.cpp` | S | |
| 8 | `3c285242ec3` & co | accumulator (MAD→MAC) | mixed | new pass | L | Gen7 3-src accumulator limits; research only |
| — | compile time: `198472ac3c6`, `e12333d3d2b`, `75ede9d9bcd` | skip hopeless RA, skip pre-LIFO, NIR loop early exit | −1…−8% compile time | | S | less shader stutter |

NIR passes brw runs and elk does not: `max_gcm_loop_pressure` (TGL −0.23% cycles), `nir_opt_reassociate_matrix_mul`
(−0.09% cycles; helps vec4), `nir_opt_algebraic_before_lower_int64`, `nir_opt_uniform_subgroup`,
`brw_nir_opt_fsat`, `nir_split_array_vars` in the loop. Do not port `shrink_vectors(true)` (`d5ff8ed7980`:
+10% spills on TGL). Not applicable to Gen7.5: CSEL, BFN/ADD3, split sends, LSC fills, 16-bit tex.

**iris → Crocus / ANV → HasVK** (blorp and isl are shared, so already current):

| # | Source | Change | Size | Note |
| --- | --- | --- | --- | --- |
| 1 | ANV `50f6903bd9c` series | low-level 3DSTATE dirty tracking (skip unchanged packets) | L | biggest CPU-side Vulkan item |
| 2 | ANV `4fa1eddb4cf` | binding-table flush split (blorp ↔ app reprograms pointers only) | M | |
| 3 | iris `42c34e1ac8d` series | threaded shader compiles | M–L | GL stutter |
| 4 | iris `fc221875cf1`… | cache-coherency matrix instead of broad flushes | L | Gen7 PIPE_CONTROL rules differ |
| 5 | iris `ce2e2296ab6` | pb_slab suballocation | M | fewer GEM objects = shorter relocation lists (submit is 95% kernel, Codex I13) |
| 6 | iris `d85d6ad2a55`, `9265b85e200`, `55e75d89e31` | BO cache buckets, fewer madvise, no duplicate validation entries | S | |
| 7 | iris `64d861b700e`, `d693027a00f` | skip redundant fast clears / blorp state | S | |
| 8 | ANV `d1eed2239d4`, `6541c057a93` | batched render-pass init, deferred batch BO | S–M | |

**i915 kernel past 7.4-rc7** (linux-next `next-20261218`, read-only): 274 i915 commits, 232 display.
The Haswell GPU paths (`intel_ring_submission.c`, `intel_rps.c`, `intel_rc6.c`, `gen6_ppgtt.c`,
`i915_gem_execbuffer.c`, `i915_gem_shrinker.c`, `i915_scheduler.c`) are identical to rc7. Nothing to
backport for speed; the shmem folio refcount fix `6cf5245f39` is worth having for stability.
Settings without a rebuild, for the owner and coordinator (none applied):

- `i915.mitigations=auto,noresiduals` (boot): drops the Gen7 "clear residuals" batch that legacy ring
  submission runs on every context switch (`intel_ring_submission.c:960`; game ↔ compositor every
  frame). Only real throughput knob, but it re-opens CVE-2019-14615 (cross-client EU/L3 data leak).
  **Security decision for the owner.**
- `rps_up/down_threshold_pct`, `gt_boost_freq_mhz`: faster up-clocking vs heat; root.
- `i915.enable_fbc=1`: off by default on Haswell; would cut scanout traffic on the shared bus; old
  flicker/underrun bugs.
- OA counters: Haswell metric sets (RenderBasic, ComputeBasic/Extended, MemoryReads/Writes,
  SamplerBalance) are in the kernel and Mesa; loading a set needs `perf_stream_paranoid=0` (root).

## Step 2: baseline benchmarks (partial, 2026-12-19; all on the real Iris 5100)

Drivers: `cf` = the installed default, `base` = my rebuild of Codex's V source (upstream
7fb148e3 + core27 + On-N; the Crocus in CF is byte-identical to V's), `stock` = /usr Mesa.
1280x720, 6 s per scene, GPU lock + cooling request held, 95/98 °C guard, temperature,
clock and RC6 sampled every 0.1 s. Campaign rounds rotate the driver order.

- **/usr Mesa (26.1.2) has no crocus_dri.so, so plain GL there is llvmpipe** (GPU 2% busy,
  terrain 4.5 fps vs 134). Apps get Crocus only through the Command profile. The compositor
  runs /opt/command-os/graphics Mesa 26.3.2 (has crocus_dri.so and libLLVM mapped); measuring it
  as `optg` is queued. Not changed (owner note).
- **The GPU clock sits at 200-280 MHz in light scenes while the GPU is 99% out of RC6**
  (glmark2 build/texture/shading/bump), and reaches 900-1100 MHz only in heavy ones (terrain,
  refract). RPS is in its low-power mode: up threshold 95%, down 85% (sysfs), RP1 reads 200 MHz.
  This is the "stuck at 200 MHz" thread; the 60 Hz paced runs that show whether it costs frames
  are queued.
- GL, 2 of 3 rounds so far (median fps, base vs cf): build 2422/1957, texture 1867/1759,
  shading 1563/1226, ideas 687/985, shadow 332/390, refract 103/58, loop 996/1136. The spread
  between rounds is large (refract 60-146, shadow 227-436), so there is no CF-vs-V verdict yet.
- CPU cost per GL draw on Crocus (tools/drawcost, GPU idle, ns per draw, median of 5):
  same state 102-117, uniform 364, vertex buffer 319, texture 1039-1167, blend 1470-1557,
  program 2126-2422, material switch 753-855. The threaded-context worker is the bottleneck:
  the app thread waits on it (`tc_batch_flush` → `cnd_wait`).
- Vulkan CPU cost (vkoverhead, HasVK, thousands of ops/s, one run each, cf / base):
  draw 49311/48181, vbo change 17844/16566, 1 UBO descriptor 8486/14159 (CF 40% slower),
  1 vertex-attribute pipeline change 807/1740 (CF 54% slower), submit 1 cmdbuf 55659/31836 (CF
  better), 50 cmdbufs 1104/473. Graphics-pipeline-library and descriptor-buffer tests crash in
  vkoverhead on both (not yet looked at). Profile of the pipeline change: 22%
  `vk_dynamic_graphics_state_copy`, 12% memcpy, 11% `flush_dynamic_state`.
- shader-db (13,609 programs, my kit-base): 274 spills / 326 fills in 14 programs; 130 FS have
  SIMD8 only (61 of them Godot 3.4).

Tools written for this (all root-free): `tools/drawcost.cpp` (GL CPU cost per draw),
`tools/sprof.cpp` + `sprof-report.py` (sampling profiler: per-thread CPU timers, wraps
pthread_create/thrd_create and unblocks SIGPROF in Mesa's workers, because perf_event_open is
blocked for users here), `tools/framelog.cpp` (per-present timestamps, GL and Vulkan layer),
`scripts/vko.sh` (vkoverhead one test at a time), `scripts/qpa-compare.py` (CTS diff).

## Step 3: optimisations

### 1. Crocus per-batch surface-state cache (`patches/crocus-ss-cache.patch`, src/crocus_ss_cache.*)

Gen4-7 surface states live in the batch, so Crocus re-encodes every texture, render-target,
UBO and null surface (plus its relocation) whenever a binding table is rebuilt. Iris keeps
surface states in a persistent pool; this is the batch-local form of that: a key of everything
the surface is built from (view + serial, BO, offset, aux usage, aux BO, clear colour), looked up
in a 1,024-slot table reset with the batch. New logic is C++ (`crocus_ss_cache.cpp`); the C edits
are the lookups and two serial fields. Also: on gen6+ a blend change no longer rebuilds the FS
binding table (only gen4/5 keep blend bits in the RT surface).

- Same output: Khronos CTS on the Iris, 16,248 cases (KHR-GLES32 mustpass 1,405 + KHR-GL46
  14,843): 0 regressions; 3 `tessellation_shader_tc_barriers` cases went Fail → Pass (being
  re-run 5× on both builds to see whether they are flaky).
- Speed (drawcost, 3 profiled runs × 5 trials, ns per draw, base → cache): texture
  1167 → 752 (−36%), blend 1557 → 772 (−50%), program 2127 → 2015 (−5%), material switch
  753 → 743, same state unchanged. The 3-round timed campaign is queued.

### 2. Crocus 60 KB batches / 48 KB state (`patches/crocus-big-batches.patch`, on top of 1)

Crocus flushes at 20 KB of commands or 16 KB of state (i965's numbers); every flush is an
execbuffer, and on this kernel each costs hundreds of µs (Codex I13). The state limit stays
under the 64 KB binding-table reach.
- drawcost (one profiled run × 5 trials, ns per draw, base → cache+big): same 117 → 81, texture
  1167 → 663 (−43%), blend 1557 → 558 (−64%), program 2127 → 1798 (−15%), material 753 → 677.
- Pending: CTS, timed campaign, GPU-bound glmark2 and 60 Hz paced frame times (bigger batches
  start the GPU later in a frame; must not cost frames).

### GPU clock under 60 Hz presented frames (root-free, 2026-12-19)

`bench.sh clk`: glmark2 on screen through Hyprland at 1280x720, FIFO (60 Hz), 10 s per run, CF, with
gt_cur/gt_act and RC6 residency sampled every 0.1 s. Each scene runs alone, beside a light offscreen load
(effect2d 64x64) and beside a heavy one (terrain 320x180), with the loads inside the 95/98 °C guard.
2 of 3 rounds so far (round 3 running), results per round:

| scene | alone fps / act MHz / non-RC6 | light | heavy |
| --- | --- | --- | --- |
| build | 60.0 / 950-1000 / 91% | 60.0 / 1000 / 100% | 57-58 / 1000 / 100% |
| shading | 60.0 / 1000 / 90-92% | 57-60 / 1000 / 95-100% | 43-49 / 950-1000 / 79-87% |
| jellyfish | 60.0 / 1000 / 90-92% | 51 / 1000 / 87% | 40-43 / 950-1000 / 74-83% |

- **With presented frames the GPU already sits at its top clock (gt_act 950-1000 MHz, requested 1100)**,
  even for `build`, which needs about 0.4 ms of GPU time per frame. A busier GPU does not raise the clock any
  further, so the RPS thresholds are not what limits paced frames. The 200-280 MHz seen earlier only happens
  offscreen when the GPU has little to do (CPU-bound runs), and costs nothing there.
- **Heat is the real limit.** Alone, the light 60 Hz scenes reach 91-94 °C in 10 s at full clock, and with a
  second load the 95 °C guard pauses the run within seconds (the 500 ms p99 values are those pauses).
- Lead (not yet tested): keeping the clock at maximum for a frame that needs 0.4 ms looks like i915's
  wait-boost (a client or the compositor waiting on a request that has not started yet) rather than
  load-driven RPS. Lowering the clock for light frames would leave heat headroom for heavy ones. To test:
  the per-frame waits in Crocus/HasVK and in the compositor, and the hsw_limit_boost boot setting.

### HasVK CPU cost: CF against Codex's earlier builds (vkoverhead, 1 s per test)

One round across all 13 installed Codex builds (the unpatched pin through CF; the bisect stopped after
round 1 to give the lock to the A/B below), thousands of ops/s:

| build | 1-UBO write | 1-SSBO write | copy 1 UBO | copy 1 SSBO | 1-vattrib pipeline | 16-vattrib pipeline |
| --- | --- | --- | --- | --- | --- | --- |
| pin 7fb148e3 | 16829 | 25057 | 15292 | 21796 | 805 | 861 |
| g / h / k / b / d / e / j / m / n | 13275-15810 | 18264-22675 | 12053-14578 | 17007-20323 | 567-1836 | 582-2024 |
| V | 15620 | 22433 | 14247 | 20104 | 818 | 827 |
| **CF** | **8877** | **11524** | **9028** | **10984** | 797 | 1986 |

- **Buffer descriptor writes regress only in CF** (−43% UBO, −49% SSBO against V). Every earlier build is fast.
- **The vertex-attribute pipeline-change "regression" is noise.** The same test reads about 800 or about 2000
  on any build, including the unpatched pin. It is not a CF change.
- **Cause: CF is a profile-guided (PGO) build.** Codex's runbook (iris21/Runbook.md, build AI onward):
  GCC 14 `-fprofile-use -fprofile-partial-training`, trained on 64 Vulkan CTS cases per group. CF's tree
  (`iris21-profile/iris55cf`, 441 .gcda files) has profiles for isl_surface_state and the Vulkan runtime.
  None of the CF patches touch isl or descriptor code. In CF `isl_gfx75_buffer_fill_state_s` is 449 bytes,
  not 754, and uses size-style code (imul in place of lea chains); `vk_dynamic_graphics_state_copy` is 7575
  bytes, not 10190. **I rebuilt the same CF source without PGO (kit-cfnopgo)**: those functions come out
  byte-for-byte the same size as V (754 / 10190 / 782). The timed A/B (cf, cfnopgo, V, my V rebuild, all 120
  tests, 4 rounds) is running.

### elk compile-side candidates (need coordination before any src/intel/compiler change)

- `patches/elk-coalesce-after-regioning.patch` (brw be26012f1d9): 1 of 13,609 programs helped.
  Not worth carrying.
- `patches/elk-gcm-loop-pressure.patch` (brw 74b3b6c7606 + nir_opt_gcm pressure model): with
  brw's numbers (134, scale 1) cycles −0.43% but two FS lose SIMD16; tuned to 96 with scale 2:
  estimated cycles −0.67% (blender −14% in 5 shaders, gtk4 −65% in 3), no SIMD16 lost. Static
  estimate only; no GPU A/B yet because none of the benchmark shaders change.

### Command on the Mac: gl_compatibility (Crocus) against Mobile (HasVK)

Staging (read-only on the Pi, nothing traced or run there; game files never modified):
- `~/claude-intel-perf/command` on the Mac, 1.9 GB: the static closure of `sim_native/pi_bench4.gd`
  (preload/load/ext_resource/.import remaps/referenced dirs, 13,655 files), `sim/data.nosync` without
  variants and other maps, the Pi's imported files for that subset (plain ctex/scn, no re-import), and the
  battle's own unit models only (24 unit kinds of `BATTLE_KINDS` + gates + commanders, with wreck chains:
  62 models from the piece/upgraded/enhanced/gltf21 catalogs, 97 MB with imports; all 2,000 models
  would have been 1.9 GB more). Lists: `game/` (kept in the Pi's /tmp only for the copy).
- x86_64 GDExtensions (barsim, barplanet, commandnet, commandrtc) cross-built on the M5 under build-lock.sh
  from the Pi's 12-09 source copy: `game/build-ext-m5.sh`, `game/x86_64-gcc-cross.cmake`. godot-cpp
  973a98f (the Pi's 7d69bf2 copy still needs `Math_PI`, removed upstream on 2026-07-07).
- Godot: the official 4.8-stable Linux x86_64 build (the existing claude-godot binary is Vulkan-only).

**Note for the game owner (not changed here):** building barsim with `-DBARSIM_CPU=haswell` makes GCC 14
use 32-byte aligned AVX stores (`vmovdqa %ymm1,0x1be0(%rbx)`) while zero-initialising members in the
`BarSimNative` constructor (`barsim::SpawnDropStandIn`'s vectors, `command_spawn_drop.h:19`). Godot
allocates GDExtension objects with 16-byte alignment, so `ClassDB::_create_instance_func<BarSimNative>`
crashes with SIGSEGV on the first instance. Built for the default x86-64 target it runs. Any class with
over-aligned members, or `-march` levels with AVX, can hit this; an `alignas`-aware allocation or keeping
the extension at 16-byte alignment avoids it.

Method (`scripts/game-campaign.sh`, `scripts/gs.py`): 1280x720, warmup 60, 150 measured frames, battle 60,
distance 6000, the deck client, throwaway HOME; GL and VK alternate, 3 rounds; each run holds the cooling
(fan-max) request from the start, cools to 60 °C, holds run.lock, keeps the 95 °C pause / 98 °C abort guard;
guard events and output lines are timestamped, and a run with a pause inside its measured frames is rejected.

### Profiling settings (owner-approved 2026-12-19, via the coordinator)

`kernel.perf_event_paranoid` 2→1 and `dev.i915.perf_stream_paranoid` 1→0, only around measurements that
need them (in-kernel submit cost, i915 OA counters), through `scripts/prof-sysctl.sh <cmd>`. That script
refuses unless the before-values are 2/1, restores them from an EXIT/INT/TERM trap, and checks that they
read 2/1 again; those two `sudo -n sysctl -w` lines are the only sudo use. Every change and restore is
logged with UTC times in `~/claude-intel-perf/runs/prof-sysctl.log` on the Mac and copied here:

| Changed (UTC) | Restored (UTC) | Measurement | Check |
| --- | --- | --- | --- |
| (none yet) | | | |

## Learned from (open source)

Mesa brw/iris/ANV history (MIT) for the port list; shader-db (MIT) for compile statistics;
glmark2 2023.01 (GPL-3, SteamOS package, signature checked) and vkmark 2025.01 (system package).
vkoverhead (Mike Blumenkrantz, MIT) for Vulkan CPU cost per draw/submit; tools/drawcost.cpp follows
piglit's drawoverhead (Marek Olšák) for the GL side.

## Downloads (R-0673)

| File | From | Size | Licence | sha256 |
| --- | --- | --- | --- | --- |
| glmark2-2023.01-2-x86_64.pkg.tar.zst | steamdeck-packages.steamos.cloud extra-3.9 (good signature, SteamOS CI key) | 7,580,909 | GPL-3, SGI | `1dbc66a0…a305a` |
| libepoxy-1.5.10-3-x86_64.pkg.tar.zst (headers + .so for cross-linking shader-db) | same mirror (good signature) | 312,656 | MIT | `6e3f4e02…0aa33` |
| mesa (blobless git clone) | gitlab.freedesktop.org/mesa/mesa | 241 MB .git | MIT | head `977b002d` |
| shader-db (depth 1) | gitlab.freedesktop.org/mesa/shader-db | 126 MB | MIT + per-directory shader licences | `6ec45089` |
| Godot_v4.8-stable_linux.x86_64.zip (unpacked; zip removed) | github.com/godotengine/godot/releases/tag/4.8-stable (official) | 66,987,858 | MIT | zip SHA-512 matches the release SHA512-SUMS; binary `282e94c6…1942a` |
| vkoverhead (depth 1; built against my own Mesa tree, no wrap download) | github.com/zmike/vkoverhead (the author's repository) | 1.2 MB .git | MIT | `c61ea2a1` |

## PGO regression: root cause and fix (2026-12-19, M5 only, no device)

The cause is in the build recipe, not in Mesa. This was checked by rebuilding single files with CF's exact
`ARGS` (`instance.ninja`) and CF's `.gcda` files; the sizes reproduce CF byte for byte. Details are in
`CODEX_PGO_NOTE.md`.
- **The hot threshold.** GCC 14 counts a block as hot only if it ran at least `sum_max/hot-bb-count-fraction`
  times (default fraction 10000). The training's largest counter is `elk_vec4_copy_propagation` at 1.46e9
  (found with `tools/gcda-maxcount.py`). Per-frame driver paths that ran about 35k times were therefore
  size-optimised. `__attribute__((hot))` cannot override real counts, and `hot-bb-count-ws-permille` does nothing
  in GCC 14.
- **53 `.untrained` units.** These were compiled with `-fprofile-use` but no data, so they got unrolling,
  peeling and tracer with no profile behind them (`anv_descriptor_set_write_buffer` 782 → 978 bytes).
- **The fix: `tools/pgo-cc` wrapper.** It drops the profile-use flags when a file has no `.gcda`, and otherwise
  adds `--param=hot-bb-count-fraction=1000000`. It is generic: it applies to every Mesa PGO build with this recipe.
- **Full HasVK build** (`scripts/pgofix-build.sh`, under the build lock, 741 steps, rc 0). Symbol sizes in bytes:

| function | CF (PGO) | pgofix | no PGO |
| --- | --- | --- | --- |
| isl_gfx75_buffer_fill_state_s | 449 (`rep stos`, helpers not inlined) | 625 (no `rep stos`, helpers inlined) | 754 |
| anv_descriptor_set_write_buffer | 978 | 782 | 782 |
| vk_dynamic_graphics_state_copy | 7575 | 9326 | 10190 |

  One oddity: the same compile writing its object to an absolute `-o` path gives 755 bytes instead of 625. GCC
  must be reading the profile slightly differently. The ninja build (relative paths, as CF was built) is the one
  shipped.
- **Kit** `~/claude-intel-perf/kits/kit-pgofix` on the Mac (lib sha256 e6b6de26…bbfa3).
- **GPU A/B queued:** user unit `claude-intel-perf-after-conf` waits for `claude-intel-perf-conf` to finish, then
  runs `scripts/pgofix.sh` (cf vs cfnopgo vs pgofix, all vkoverhead tests, 4 rounds). The verdict goes to
  `runs/pgofix.verdict`. Pass condition: pgofix matches or beats cfnopgo on the descriptor rows and keeps CF's
  gains (draw_multi 1.20×).
- **Not run yet:** any GPU timing of pgofix, and CTS on pgofix. The code is the same source, so only codegen
  differs, but a targeted CTS list should be added before shipping.
- **Learned from:** GCC 14 `predict.cc` (`get_hot_bb_threshold`, `optimize_bb_for_size_p`) and the GCC manual
  entries for `-fprofile-use` and `-fprofile-partial-training`.

## Crocus GL: -O3 and PGO (2026-12-19, built on the M5; GPU runs queued)

- The bundle's GL (and earlier Crocus kits) is built with `-Doptimization=2`. HasVK (CF) is `-O3
  -fno-semantic-interposition` plus PGO.
- `scripts/glvar-build.sh` builds two kits from the exact R-0687 bundle source (6ae7ceb), with the bundle's GL
  options otherwise unchanged: `o3` (-O3 -fno-semantic-interposition) and `pgogen` (-O3 plus -fprofile-generate
  -fprofile-update=atomic). Both built under the build lock, rc 0. `pgouse` is wired up and waits for profile data;
  it uses the same build dir as `pgogen` and compiles through `tools/pgo-cc`.
- Staged on the Mac with `scripts/glvar-stage.sh` (checksums verified): `kits/kit-glb` (the bundle GL itself),
  `kit-glo3`, `kit-glpgogen`, each with the bundle's libexpat.
- Queued after the pgofix A/B in `claude-intel-perf-after-conf`: `scripts/glvar-chain.sh`. It runs CTS es32 and
  gl46p00 on glb and glo3 (must be identical), then the 3-round drawcost CPU A/B (glb vs glo3), then PGO training
  on kit-glpgogen. Training is the Command battle on Crocus under gamescope (300 frames) plus glmark2, with profiles
  written under runs/glvar/pgo-data. After that: copy the data to pgo-gl/data on the M5, build `pgouse`, and A/B
  it the same way.
- Not run yet: any GPU timing or CTS for these kits.
