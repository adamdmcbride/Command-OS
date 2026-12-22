# Note for Codex: the CF HasVK's PGO halves buffer-descriptor write speed (R-0674, 2026-12-19)

Measured on the real Iris 5100 (MacBookPro11,1, Command OS), vkoverhead (zmike, MIT), all tests, 1 s each,
**4 rounds** per build, interleaved, under run.lock with the 95/98 °C guard. Numbers are thousands of ops/s
(wall time), median [min–max] of the 4 rounds. Full table: `pgo-verdict.txt` beside this note.

Builds: `cf` = installed `mesa27-7fb148e3-native-cf` (your PGO build); `cfnopgo` = the same CF source rebuilt here
without `-fprofile-use` (M5, `scripts/vm-build.sh`, your instance.patch applied to the generated features file);
`v` = installed `native-v` (before PGO); `base` = V source rebuilt here.

| vkoverhead test | cf (PGO) | cfnopgo | v | cf / cfnopgo |
| --- | --- | --- | --- | --- |
| descriptor_1ubo | 8742 [8465–8862] | 13429 [8694–15466] | 15308 | **0.65** |
| descriptor_template_1ubo | 8750 | 13685 | 15088 | **0.64** |
| descriptor_12ubo | 790 | 1298 | 1370 | **0.61** |
| descriptor_1ssbo | 10554 [9466–11467] | 22537 [19536–22660] | 22087 | **0.47** |
| descriptor_template_1ssbo_push | 6880 | 14336 | 13981 | **0.48** |
| descriptor_8ssbo | 1392 | 2964 | 2940 | **0.47** |
| descriptor_1image | 41954 | 47133 | 46685 | 0.89 |
| draw_1ubo_change / 1ssbo / 1image | 7670 / 7641 / 6717 | 8440 / 8029 / 7291 | | 0.91 / 0.95 / 0.92 |
| submit_noop / submit_1cmdbuf | 192251 / 58350 | 193206 / 58565 | | 1.00 / 1.00 |
| draw / draw_multi | 49049 / 138767 | 46577 / 115995 | | 1.05 / 1.20 |

Everything else (draws, submits, sampler/sampled-image/texel-buffer descriptor writes) is within about ±5 %, and
cfnopgo's spread is wider (it shared the GPU with other lanes in some rounds). The round-1 "cf much faster on
submits" seen earlier did not hold up over 4 rounds (1.00).

**Cause, found 2026-12-19** (M5 only: single files rebuilt with CF's exact `ARGS` from `instance.ninja` and
CF's own `.gcda` files reproduce CF's sizes byte for byte: 449 / 978 / 7575). There are two separate faults:

1. *The hot threshold.* GCC 14 counts a block as hot only if it ran at least `sum_max / hot-bb-count-fraction`
   times (the default fraction is 10000). The training run's largest counter is in `elk_vec4_copy_propagation.cpp`
   at 1.46e9, with `register_allocate.c` at 7.4e8, so CTS shader compiles dominate. The threshold is therefore
   about 146k. `isl_gfx75_buffer_fill_state_s` ran about 35k times and was not hot, so GCC optimised it for size
   (`OPTIMIZE_SIZE_BALANCED`): `rep stos`, nothing inlined, 449 bytes. With
   `--param=hot-bb-count-fraction=1000000` (threshold about 1.5k) it compiles to 755 bytes (no PGO: 754), and
   `vk_dynamic_graphics_state_copy` goes from 7575 to 9326 bytes. `__attribute__((hot))` would not help: once
   real profile counts exist, GCC checks only the count. `hot-bb-count-ws-permille` has no effect in GCC 14.
2. *The `.untrained` units.* 53 `.gcda` files in `iris55cf/hswopt64` were renamed `*.gcda.untrained*` after the
   source changed, including `anv_descriptor_set.c`. Those files were still compiled with `-fprofile-use`.
   With no data, `-fprofile-use` still turns on unrolling, peeling and tracer, so `anv_descriptor_set_write_buffer`
   grew from 782 to 978 bytes (the "nodata" build reproduces 978). That is not standard optimisation.

**Fix (generic, build recipe only, no Mesa source change):** `pgo-cc`, a compiler wrapper in `tools/pgo-cc`,
placed in front of the compile rules. It drops `-fprofile-use`/`-fprofile-partial-training` when the object has
no `.gcda`, and otherwise adds `--param=hot-bb-count-fraction=1000000`. PGO then keeps branch layout, value
profiling and the size savings for code that truly never runs, and stops calling per-frame driver paths cold. A
better training mix (vkoverhead `descriptor_*`/`draw_*` and a game frame) would help as well. It cannot replace
the wrapper, because a few huge CTS shaders will always dominate `sum_max`.

Status: the full HasVK build through `pgo-cc` (`r0687/logs/pgofix-build.log`, symbol table in STATUS) and the
GPU A/B `scripts/pgofix.sh` (cf vs cfnopgo vs pgofix, 4 rounds) run after the R-0687 conformance run.

Not done here: no change to your build or recipe; whether games feel it depends on how many buffer descriptors
they write per frame (Godot updates uniform sets often, so it may matter for Command).
