# Pi Phong arithmetic experiment

This is an isolated compiler experiment against the 8bb810b7 installation's
Gallium c6068867. It is separate from the DRI3 patch. Do not substitute
it into the current graphics stack.

## Motivation

In the [ES kit](../RESULTS-1221.md#private-es-buffer-trial), Phong remains
at 250 FPS after the buffer fix versus 652 on stock. The [upstream scene
generator](https://github.com/glmark2/glmark2/blob/2023.01/src/scene-shading.cpp#L85-L123)
uses one light by default. The fragment shader normalizes three vectors,
divides the interpolated position by w and evaluates specular lighting.
The private V3D driver expands division and reciprocal square root to
integer operations for accuracy.

compile.cpp reads the original light-phong.vert and light-phong.frag
assets from the checked window kit. It constructs a one-light diagnostic
for both highp and mediump and invokes the actual V3D compiler under
the Mesa no-device shim. This reproduces the arithmetic for inspection.
It does not capture the application's actual binaries or draw the
scene. The flat, nodiv and nonorm cases deliberately change the
calculation for attribution. Never include these in a benchmark.

| Fragment variant | Baseline | Buffer patch only | Arithmetic patch only |
|---|---:|---:|---:|
| One light | 297 | 297 | 293 |
| No position division | 178 | 178 | 173 |
| No normalization | 165 | 165 | 165 |
| Flat color | 6 | 6 | 6 |

The full variant still uses 34 maximum temporaries and two threads
in the compiler report. The vertex shader drops from 127 to 124
instructions. The division-free probe uses four threads. These are
compiler statistics, with no speed inference. Neither stock Pi OS
compiler output nor performance of the arithmetic experiment was measured.

## Checks

arith.patch changes the fixed-point products for reciprocal seeds,
division and roots to 24-bit signed or unsigned operands with low
32-bit products. The template retains a host implementation of those
same operand truncations. It leaves the general 32-bit operator alone.

The seed takes the top 16 significand bits, 32768 through 65535.
Subtracting that from 73728 gives 8193 through 40960. The square
shifted right 15 fits in 16 bits. The corrected seed stays below
2 to the power 17 across all divisors. The conditional numerator
shift followed by a right shift of 9 fits in 16 bits. The signed
division residual shifted right 11 fits in 21 signed bits. Keep the
full final quotient product. The root path depends on the mantissa
and one exponent bit for the changed products. Test both exponent
parities for every mantissa, including residual and rounding paths.

Save the two original headers under prev and the patched copies
under patch. The comparison builds both templates in one translation
unit. Compile without fast math. From that directory run

```sh
clang++ -std=c++20 -O2 -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=all equivalence.cpp -o eq
./eq
```

Expected output is `same 100663376`. Per mantissa this includes seed,
square root and reciprocal square root at each parity, reciprocal and
six division samples. Another 80 checks cover exceptional inputs and
scale endpoints. The division samples do not exhaust the input pairs.
Equality with the parent cannot prove correct physical QPU output.

The M5 private directory is command-os/work/narrow21.axIJrW7s. See
incoming.sha for exact sources, SDK recipe and shader hashes. The
`n1` job rebuilds the base from export.patch, applies only arith.patch,
checks both headers, builds the trial, reverses the change, verifies
the original libraries and restores the clean source tree. It then
compiles the isolated probes. Each shaderdb invocation on the shim
also logged unknown DRM parameter 4096. No live hardware path was used.
Retain the earlier phong21.eBE82j51/t1 comparison as incomplete. It
stopped when the unrelated older 006215b5 library crashed against
the newer loader. No results for that combination are used here.

The M5 and M3 host comparisons both passed all 100,663,376 checks with
undefined behavior instrumentation, using O2 and O3 respectively. The M5
result.sha digest is 9ec0567ff2c7c966b2d897376459952875da1972d40e114dd0e848f6e34678a8.
The two precision settings gave identical shaderdb results for all
12 variant and library pairs. The trial 2302f683 remains offline.
