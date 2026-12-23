# Headless Pi ES diagnosis

[The live-w control](livew/README.md) supersedes this first fixture
for review. It keeps the varying in both shaders, requires explicit
operator admission and checks sample colors. The separate
[shared divisor experiment](shared/README.md) now has [M5 compiler results](matrix/README.md)
as well as CPU checks. Neither change selects a driver.

The Pi has no new score from this work. The last relevant windowed
runs scored 428 on stock Raspberry Pi OS and 335 on isolated Command
driver D. The 186 score used the earlier installed path on that boot.
The latest kernel, clock profile and current default drivers need their
own measurements. Keep the board headless for the isolated shader test.

## A fixed penalty falls short

[The calculation](overhead.rs) reads the six published score logs by
digest. For each scene take its printed frame time on Command minus its
time on stock. Suppose the difference equals one common added delay
and a nonnegative residual per scene. The smallest difference bounds
that delay. For the median inputs it is 154 microseconds. Removing it
would close 31.4% of the gap in mean reciprocal scene times. Across the
nine combinations of the three stock and three Command runs the range
is 30.0% to 34.5%. The nine combinations share runs. This sensitivity
check is neither a confidence interval nor a recreation of glmark2's
integer scoring. See [measured inputs and calculated range](overhead.tsv).

Phong's added frame time exceeded texture's by 1.535 to 1.583 ms in
every pairing. A common additive delay cancels in that subtraction.
A path whose presentation cost varies by scene could still explain
some of the difference. The data alone cannot isolate the shader,
KWin, framebuffer conversion or synchronization effects. The stock
and Command desktops differ.

## Isolate the fragment workload

The earlier compiler probe called glDrawArrays without setting position
attributes. The default positions coincide and generate no fragment
coverage. Its compile statistics are useful. Timing that draw would
give a misleading result.

[render.cpp](render.cpp) uses the pinned glmark2 2023.01 light-phong
sources with a single light. The fixture supplies a real vertex buffer,
a full-screen triangle, highp arithmetic, constant +Z normals and an
affine model-view translation by −0.75 in Z. It renders into a
1920×1080 RGBA8 texture with no window, swap, graph, depth, stencil
or MSAA. It measures a deliberately isolated fragment workload. It
does not reproduce the benchmark's mesh, depth traffic or frame pacing.

| Mode | Diagnostic change | Required relationship on this fixture |
|---|---|---|
| full | Original lighting calculation | Reference |
| nodiv | Omit position division by w | Full image agrees with full since w is one |
| unit | Omit normalization of the varying normal | Agrees with full for this constant normal |
| nonorm | Omit three fragment normalizations | Intentionally different lighting |
| both | Omit position division and the three normalizations | Agrees with nonorm |
| flat | White fragment | Different from both lighting groups |

The altered shaders are controls for attribution only. Do not substitute
them into game or benchmark shaders. Each draw clears to magenta with
zero alpha. The first draw, first round and final round use full image
readback, a 16×9 grid check against a double precision equation at ±1
byte per component and a whole-frame 64-bit checksum. Other draws read
the central pixel and require alpha 255. The full checksums must agree
within the groups above. They are a regression check, not a substitute
for pixel-by-pixel conformance testing.

One initial draw plus 20 rounds of six variants gives 121 draws.
Exclude draw 1, seven initial rounds and the last full-readback round.
The twelve remaining rounds put every mode in every position twice,
once in each direction. Report within-round
differences. Compare full minus nodiv against nonorm minus both to
detect an interaction. Compare full minus unit separately. A drop in
render time only when the operations coexist could indicate register
pressure. Check per-variant compiler reports before assigning a cause.
Wall time covers clear, draw and finish. Client render-engine time is
read just outside that interval. The surrounding readback, grid checks
and reset queries are excluded. Serialized draws measure latency,
not throughput with multiple frames in flight.

## Evidence boundary

Two M3 ANGLE SwiftShader runs produced identical rows after times were
removed. In [software.txt](software.txt) wall is set to 1 as a parsing
fixture and render is zero. Never use those values as timings. Full,
nodiv and unit produced f261314c7bcade05. Nonorm and both produced
a98aaf41c1d33b25. Flat produced 5c07136a185c7325. An intentionally
damaged readback stopped at the grid comparison. Compare equalities
within each device, not across different graphics implementations.

The M3 built a 701,880-byte AArch64 Linux PIE named client. Its SHA-256
is b12f2d7ef4291fecf18818469d26f98ba662068d024dc8e9a11d6d8c127b7460.
The directory under command-build is gfx-defaults-1220/pressure22/render22.
[offline.sha](offline.sha) pins the private archive. No device trial
or installation has occurred in this work. The M5 was unreachable.
The archived reader accepted impossible timing values. Its source stays
pinned for reproduction. The revised [reader](read.rs) passed offline
checks in both modes. See [what changed](livew/README.md).

## Division change for separate review

[gate.patch](gate.patch) applies over the final [esfollow22](../esfollow22/README.md)
trial. Its binary32.hpp output starts 2b187d1e. The compact fragment
path already computes z and hi for exceptional numerators. It can reuse
them to handle exceptional denominators for general numerators.

| Absolute divisor | z | hi | Cap | Unsigned minimum of (magnitude OR z) and cap |
|---|---|---|---|---|
| Flushed zero | NaN bits | Infinity | Infinity | Infinity |
| Normal | Zero | Infinity | Infinity | Saturated quotient |
| Infinity | Zero | NaN bits | Zero | Zero |
| NaN | NaN bits | NaN bits | NaN bits | Canonical NaN |

The canonical NaN word is greater than infinity. Bitwise OR with it
cannot decrease its unsigned magnitude. Preserve sign and numerator
handling and the prior path for bounded numerators and other stages.
Optimized and sanitizer checks matched 56,885,248 general divisions,
67,108,864 special operand comparisons and 33,874,432 paired roots.
The shared-denominator three-component model went from 145 to 141
operations and 15 to 14 peak live expressions. [Results](arithmetic.txt)
are from the CPU template and do not measure V3D registers. The patch
is independent of the client. It still needs physical output checks
before timing or deployment.

The [ARM64 comparison](matrix/README.md) now covers gate.patch, the
shared-divisor trial and six alternatives for applying the square-root
correction. Physical readback and timing remain pending.
