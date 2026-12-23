# Filling 12-QPU waves in V3DV

Private experiment for the Command Pi 5. The installed driver remains A.
The same long two-chain FP32 shader from [the sweep](../README.md) ran
in all four processes. The physical operator used an isolated ICD and
a matching UUID check for B, then returned to A.

| Invocations per group | Installed A | Private B | Change |
|---:|---:|---:|---:|
| 16 | 71.01 | 105.40 | +48.42% |
| 32 | 94.13 | 105.53 | +12.11% |
| 64 | 94.37 | 105.76 | +12.08% |
| 192, unchanged control | 105.51 | 105.40 | −0.10% |

Values are GFLOPS, the mean of two submit-to-fence medians per arm.
[All eight widths](paired.csv) include both repeats. The five unchanged
controls moved by less than 0.1% in either direction. Treat such small
differences as unresolved. Across all eight widths, including warmups
and queries, observed aggregate CSD time was 665.71, 610.39, 610.62 and
665.67 ms in order. These short arithmetic results do not qualify B for
general installation or predict a game frame rate.

## Hypothesis and scope

A dispatch of 16 groups of 16 invocations amounts to 16 SIMD batches.
If scheduled in waves of 12, a second wave can leave eight slots unused.
Packing 12 groups gives a whole wave. For widths 32 and 64 the corresponding
schedules change from 32 and 64 batches to 24 and 48. This model predicts
the observed ordering. No per-QPU occupancy counter was measured.

Apply full.patch to the exact private A source after the grouping and
draw-counter fixes. The only data-plane change is the packing decision
before the existing batch and register calculations. Use the direct
dispatch path, V3D 7.1, 12 QPUs, zero base, one-dimensional grid and local
shape, grouping already allowed at 16, no control barrier, no shared or
spill storage, two compiler threads, at least 128 eight-byte instructions,
and whole multiples of 48 workgroups. Widths 16, 32 and 64 alone switch.
The 128-instruction cutoff is a screening heuristic. This check does
not prove an arithmetic loop is present. Indirect and explicitly
size-limited jobs keep the old policy. A whole-block direct dispatch
from an unaligned RT path can still reach the selection logic. Before
a default change, exercise that route, bandwidth-dominated and mixed
kernels, subgroup operations, descriptor access, wide grids and real
frame times. Twelve groups have more packet overhead than sixteen.

## Build and proof

M5 root relative to ~/Developer/command-build/command-os/work is
sweep21.w9zcldS7. The replay recipe is in in/display and wave.sha.
The Mesa base is 5040b58efe, private de4ef023 export with discard,
active lanes, schedule and counter changes. The original was reproduced,
full.patch was applied, the candidate built and checked with ldd -r,
then the patch reversed and the original library rebuilt byte-for-byte.
The full source stack was subsequently reversed. No provider selection
was edited. The original no-device model reports four slices of four
QPUs. Its unchanged dispatches are the negative control.

model.cpp is only for the M5 namespace with no /dev/dri and the noop
DRM shim. It changes the shim's four-slice report to three slices while
keeping four QPUs per slice. Never preload this observer on a real device.
The original run saw IDENT1 81001441. The first 12-QPU run stopped on
a missing restore copy. The corrected m2.model2 repeated A, B, B and
the A control with matching QPU instruction dumps and no spill changes.
Compile check.cpp with the patched common/v3d_csd_sg.cpp using C++17,
then pass the m2.model2 directory. It checked 11,799,360 policy inputs
and 2,304 records including query helper jobs. id.cpp checks the pipeline
cache ID in the device-free guest. The shim logs an unknown parameter
4096 during enumeration for both arms. The hardware evidence is independent.

| Arm | Vulkan ELF SHA-256 | Pipeline cache UUID |
|---|---|---|
| A | 8bb810b789f5e76a95b8e142392beab5c00316cb9fe2f5bf70da1c64f21e9a37 | fd4802aac834d7f0876b8607e48f6479 |
| B | 1bbf0af377ca4b0a491d6acad3ab61561473041ca1938dbc2dd5802a31e75e6d | 8d0b8f19aaf6be17c89eb208bd3e41f2 |

B is wave1.display/wave.so. Its guarded client is b4.out/sweep under
the parent test's M5 build root. SHA-256 is
d4e9f4e4356cd887261296ee327c9b59ebe992658edfd3e8c25a2320fc984dfb.
Apply id.patch after long.patch on a separate copy of the b3 source.
The UUID is the only change. SPIR-V and the no-device executable
compared byte-identically. The ARM64 software replay and reversal passed.

Operator evidence is in pi-updates/ocwavea1, ocwaveb1, ocwaveb2 and
ocwavea2, in that order. Verify ../physical.sha256 then verified.sha and
actual.sha in each directory. Replay read.rs with command-long 3 stdout
stderr. Each run matched results.csv and 96 client/global CSD jobs,
with 83 reset observations, 35,554,560 checked words, no kernel fault
and clear closure. Sampled V3D reached 1,150 MHz and temperatures
reached 48.5 °C. All four used the existing boot and settings.
