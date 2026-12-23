# Vulkan zero-divisor preflight

This experiment applies after [the address planner](../coverage/vk/zero.patch)
and [the GPU record patcher](../wide-interface/vk/gpu.patch) on the
zero2/fix source. `inputs.sha` pins the five files used for the fixture.
No extension flag or default selection changes.

The binding check could reject a secondary indirect draw when an instance
binding had a nonzero stride and zero divisor but its location was unused.
It could also reject an attribute with a null buffer or an insufficient
bound range. For example, 15 bytes rounded down to a 16-byte stride permit
no valid fetch, even at firstInstance 0.

The new second check uses the current mapped shader inputs and emitter's
address plan. A temporary dynamic pack avoids reading stale locations or
consuming dirty state before the real draw. The existing binding prefilter
avoids this extra work for ordinary pipelines. A single live zero-divisor
attribute still requires the resolver. For indirect-count draws the count
resolver writes branches independently. Retain prior scope and count-address
checks for every previously guarded candidate.

## Fixture

Run only in a private writable copy of the pinned driver source. Set
`T` to this directory, `V` to the absolute path of src/broadcom/vulkan,
and `W` to an empty scratch directory. For each of baseline, fixed and
reversed, regenerate the include and binary. Apply preflight.patch with
`git apply` at the source root between the first two runs and reverse with
`git apply -R` before the last. Verify `(cd "$V" && sha256sum -c "$T/inputs.sha")`
at both ends. Set `arm=baseline` for both unchanged runs and `arm=fixed`
for the patched run.

```sh
sed -n '665,/^}/p' "$V/v3dvx_pipeline.c" > "$W/driver.inc"
sed -n '3375,/^}/p;3391,/^}/p;/^#define V3DV_MAX_INDIRECT_COUNT_PACKETS /,/^prepare_zero_draws(/p' "$V/v3dv_cmd_buffer.c" >> "$W/driver.inc"
sed -n '/^prepare_zero_draws(/,/^}/p' "$V/v3dv_cmd_buffer.c" | tail -n +2 >> "$W/driver.inc"
c++ -std=gnu++17 -O2 -Wall -Wextra -Werror -I"$W" -I"$V" \
    "$T/fixture.cpp" "$V/v3dv_zero_divisor.cpp" -o "$W/preflight"
"$W/preflight" "$arm"
```

Observed results for 588 decisions per arm across 28 layouts, seven scopes
and three count modes follow.

| Metric | Baseline | Fixed | Reversed |
|---|---:|---:|---:|
| Unneeded attribute patch flags | 210 | 0 | 210 |
| Spurious ordinary indirect refusals | 50 | 0 | 50 |
| Retained refusals for actual resolver inputs | 170 | 170 | 170 |

The test extracts Mesa's dynamic mapping, per-attribute planner call, draw
reset and preflight code. Fixture objects, format sizes and no-op binary
packing isolate those decisions. Independent device execution, count and
branch lifetime in shared command buffers, large split counts and full
conformance remain open. Keep zero divisor disabled.

## ARM64 replay

The M5 Linux guest had no DRM device. The five runs in [results](results)
matched the table above. Both implementations had identical results for
the earlier [address planner](results/fixed.zero) and
[record patch model](results/fixed.gpu). These include 165,375 boundary
checks and 8,640 modeled patches. The 588 decisions per run exercise
extracted functions in the test fixture. They are independent of the
shared library build.

The [library hashes](results/binaries) repeat exactly. The changed
V3DV library starts with 89aac68f. Both reversals returned 60a7f190.
Removing both experimental patches rebuilt 8bb810b7, after which
the earlier patch series was reversed to a clean Mesa tree. No public
feature, hardware execution or speed result follows from these tests.

The applied v3dv_cmd_buffer.c has SHA-256
64af8fae297d26106463be2933b80eaa1c40a88a6a80ba7132051a1121a4fdf6.
Patch context blank lines were normalized for storage. Reapplying the
stored patch produced the same file, and reversing it restored the input.
