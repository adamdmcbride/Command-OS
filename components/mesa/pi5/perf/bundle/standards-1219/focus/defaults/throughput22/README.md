# Pi graphics performance follow-up

Two independent experiments are ready for a Linux ARM64 build. Neither
has run on the Pi. Keep the active drivers and the five-API package
unchanged. The [host replay](REPLAY.md) passed from a fresh directory
on the M3 with Apple clang 21.0.0. The M5 was unavailable.

## Physical target

The last recorded boardup3 comparison had 392 vs 217 in vkmark
and 546.90 vs 511.63 FPS in the regular Studio demo. The later r23
ES comparison had 335 vs 428 in glmark2-es2 and every scene trailed.
Phong had the largest FPS gap at 299 vs 652. Terrain had the largest
frame-time gap at 21 vs 29 FPS. Command ran through Gamescope and KDE,
while Pi OS ran labwc. This is a platform comparison. The driver, CPU
and compositor contributions remain unresolved.

The physical records are pi-updates/benchmark/AF-RESULTS.md and
pi-updates/refine21/joint/RESULTS.md under the builder root. The separate
fps-suite/lift/PAIRED.md and fps-suite/vertex/README.md on OS main cover
measured D and the later offline I build. No extrapolation from these
results to the current board, other scenes, or the five API defaults.

## ARM64 register allocation

[allocate.patch](allocator/allocate.patch) changes the initial V3D 7.1
interference graph build at 160 or more temporaries. The 1 KiB index
tracks the minimum start for each consecutive block. A block can be
skipped only if every start is at least the current end. Otherwise eight
signed interval comparisons run at once on ARM64 NEON, followed by
increasing-order insertion and a scalar tail. Fully overlapping ranges
take the original loop. Existing spill updates, register classes and
shader arithmetic are untouched. The intended effect is faster shader
compilation. Warm rendering may see no benefit.

Three optimized processes used real Mesa graph allocation, edge insertion
and release. Each number is the median of three within-process medians
in microseconds. Each process alternated arm order for ten rounds,
discarding the first two. No timing is taken from the sanitizers.

| Interval fixture | Before | Candidate |
|---|---:|---:|
| Archived compute, 41 temps | 1.338 | 1.341 |
| Archived compute, 195 temps | 19.864 | 10.182 |
| Archived compute, 325 temps | 54.620 | 29.211 |
| Ordered, 512 temps | 123.380 | 63.610 |
| Dense, 512 temps | 652.517 | 666.569 |
| Ordered, 4096 temps | 5043.209 | 790.146 |
| Late payload, 4096 temps | 5078.021 | 819.583 |
| Shuffled, 4096 temps | 5880.938 | 2364.917 |

The dense case costs about 2% more including the initial scan. Small
cases also show some overhead. Source data are in allocator/graph1.tsv
through graph3.tsv. The modeled inputs use first and last printed VIR
occurrences. They omit CFG liveness and device-specific register classes.
The three listings are from forty-third/evidence/receipts/debug/fixture-es-six-basic.err
(SHA-256 96aacf1241ed1dd7f45adc94d4949de47cbfa5e7f71c9f6697376cf460a0e855)
with pre-optimization listings, trailing spaces and QPU bodies removed.

Across 2,369 cases, all 6,268,271 ordered edges and all unused flags matched.
Coloring with one 64-register class matched 2,367 assignments and the same
two allocation refusals. Tests include all 256 lane masks, partial blocks,
reversed ranges, equal endpoints, signed extremes and 4.2 controls.
The scalar count excludes vector lanes. It cannot be used to compute a
speedup. The pass*.tsv and san.tsv files use a digest sink in place of Mesa.
Earlier alternatives in history/ include a suffix scan defeated by a
late payload and a dense outlier with a digest sink. They are diagnostic
records only. Do not apply their loop bodies.

## Fragment shader arithmetic

[square.patch](shader/square.patch) specializes square root and reciprocal
square root of a sum of squares. It checks SSA identity and swizzles per
component. It rejects direct undef operands, unrelated products, unproved
addends, non-32-bit results and excessive depth. A square of either signed
zero is positive zero. Negative zero alone cannot take this path. Infinity
and signed NaNs still use the original special-result behavior. The finite
range proof retains priority. No compiler flags, quality settings, seed
estimates, public features or application-specific paths change.

Optimized and sanitized runs each passed 84,142,110 integer-oracle
comparisons, two signed-zero controls and 3,454 classification decisions
on constructed Mesa NIR definitions. The tests exhaust normalized
significands for both exponent parities, positive zero and subnormals,
positive infinity, both NaN signs, and sample every exponent with every
permitted scale. The model counts reachable scalar expressions, 35 to 32
for sqrt and 49 to 45 for reciprocal sqrt. The QPU may schedule these
differently. Neither real shader matching rates nor register pressure have
been measured for this change.

## Build and measurement order

1. On the M5 use the regular quiet and gl27-joined queues and distinct
   scratch. Reconstruct private I, Mesa 5040b58efe plus the existing
   de4ef023 export, tile, arith, lift, delta, parity-only, compact-only,
   rawfrac-only and mixroot-only. Require I Gallium
   526fcecd1078c59ef6dac1bbe4aea8bc507bc78c9cbf2be58c5cc5c86bff75ec.
   Compare both shader/base files to that tree. The M3 tests used
   34ca3df8 Mesa headers and allocator utilities. Check the actual target
   inputs independently before using either patch.
2. Apply one patch at a time with zero fuzz and strip level one. Rebuild,
   reverse and check the original digest. For the shared allocator check
   the original source digest in REPLAY.md. Require identical shader words,
   spills, register choices and outputs. Compare cold compile distributions
   separately from cached rendering. Test V3DV and Rusticl separately
   before using this shared compiler change in any other package.
3. For the shader patch inspect actual matching in Phong and Terrain.
   Compare the same 42 stages at both precisions with I. Reject new
   spills, lost threads or arithmetic differences. Preserve the signed
   zero and unrelated-vector controls. Keep the other independent
   reciprocal experiments out of this comparison.
4. The Pi coordinator controls all physical work. Establish I first with
   the existing isolated provider, maps, reset and cooling checks, exact
   RGB/RGBA frames, scalar sweeps and vertex readbacks. Only after those
   pass compare the shader trial under the same guards. Alternate the
   order across three pairs. Measure the same 11 scenes at 1920×1080.
   Compare elapsed times per scene, not just the overall score. Separate
   the nested presentation cost with an otherwise identical offscreen
   control when available. Keep Adaptive Graph off on stock Raspberry Pi
   OS and on for the Command Studio comparison. Preserve defaults and
   rollback throughout.
