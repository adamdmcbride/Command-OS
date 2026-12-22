# Haswell shader reach on Highwater

Private test of the vF tree on the Intel MacBookPro11,1, 2026-12-19.
The patch in `final/post/hasvk-hsw-highwater.patch` is separate from
`FINAL_SERIES`. Apply it once to the vF source state. The matching source
subset and both driver builds are retained with the private flight results.

| Item | SHA-256 |
| --- | --- |
| vF x86-64 | `56358ccfbef894085ca8cd5169fc2ceda161a02e3ecbdf36d2ffc9ef622ae9c4` |
| Patch | `c7e38906dd49a1396e2e869557fa80327156605f2f064cb7f05c5b1f8380831a` |
| flight9 x86-64 | `92b31d9862b16d37db4e1aad7c6f3bd6c411d39f959b0a157be96789c63395e4` |

The original failures were real branch overflows. The allocation error
reported by Studio came after HasVK rejected the shader. Merely limiting
loop unrolling left two compute failures and one fragment failure.

- For large compute conditionals, preserve a per-lane boolean across
  consecutive regions and combine it with nested predicates. Keep loop
  boundaries intact. The NIR instruction thresholds select the strategy.
  Final displacement checks are authoritative.
- For fragment programs, bound loop expansion, keep more values near their
  uses and retain the sample mask on demotion while avoiding the optional
  whole-quad skip on large programs. Termination still emits HALT.
- For long programs, keep control flow full width, compact the intervening
  instructions and resolve forward jumps using the resulting byte offsets.
  Keep the existing rejection and rollback for unencodable programs.
  The diagnostic build measured 19,196 full instructions shrinking to
  29,080 half-instruction units in the final failing fragment program.
  Register allocation retries also batch spills on HSW.

## Recheck

From this directory, generate the shader for the existing subgrp harness.
Use an isolated output directory. The probe preserves the subgroup checks
and turns any lane whose nested branch disagrees with the CPU model into
an impossible quad vote.

```sh
c++ -std=c++20 -O2 tools/hsw_regions.cpp -o "$OUT/regions"
"$OUT/regions" > "$OUT/subgrp.comp"
glslangValidator --target-env vulkan1.3 -V "$OUT/subgrp.comp" -o "$OUT/subgrp.comp.spv"
```

Under the hardware lock, cooling guard and Gamescope on KDE, run
`VKT_GPU=1 "$TOOLS/subgrp" "$ICD_SO" "$OUT"` inside the child session.
Require exit zero and `END subgrp checks=1281 fail=0 gpu=1`. The physical
flight9 run passed at subgroup size 16. For the scene use Studio 4.8
13c17c4d7, One full, COMMAND_GRAPH=off, 1920 × 1080 and --flight-bench.
Set the private ICD for both Gamescope and Studio. Inspect both mappings,
Studio exit, compiler messages, draw count, duration, scale and thermal
log separately. The clean run recorded 36 draws in 16.223 s at 600 MHz,
74 °C peak, no thermal pause and no compute or graphics pipeline failures.

This covers one scene and a focused compute probe. The scene requests raster
shadows. It does not validate ray tracing, every subgroup or the conformance
suite. Recheck other workloads and shader correctness before promotion.
