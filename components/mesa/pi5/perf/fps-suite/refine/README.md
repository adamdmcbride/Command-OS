# Pi 5 ES shader and host performance review

The last [physical comparison](../RESULTS-1221.md) put glmark2-es2 at
428 on stock, 186 installed and 320 with the isolated tiled back buffer.
All eleven scenes still trailed stock. No new FPS is assigned to this
build. The [worker and memory trials](host/README.md) are separate.

## What changed

Use a clean 5040b58efe Mesa tree with the de4ef023 export. Apply
[dri3/tile.patch](../dri3/tile.patch), [roots/arith.patch](../roots/arith.patch)
and [field.patch](field.patch) in order. Unapply in reverse order.
Do not add the earlier phong arithmetic patch. No version changes,
flags to relax precision, benchmark-specific branches or new dependencies.

The updated square-root calculation adds the exponent bias to the
packed word before shifting and masking. For a positive normal with
exponent e and 23 fraction bits the resulting field equals
floor((e + 127) / 2) shifted left 23 bits. The fraction contributes
less than half a unit at that scale. Existing exceptional handling,
two rounding steps and the vertex exponent path remain intact.

Two reciprocal residuals use the low 32 bits of an unsigned 24-bit
multiply. The normalized divisor and seed fit. The pre-correction
quotient reaches 2^24 at a power of two, where the full product also
vanishes mod 2^32. [verify.cpp](verify.cpp) compares that product at
every normalized mantissa, checks both signs and exercises scales
from −62 through 62 at every normal exponent.

## Results

[Generated instructions for all 33 stages](programs.tsv) use the same
representative templates, uniforms and no-device V3D 7.1.10.2 compiler
probe. These are individual stage examples, not captures of timed draws.
Stock is the Raspberry Pi Mesa 26.2.8-1~bpo13+0~rpt1 Gallium
38db2ce4. Both precisions agreed for every provider.

| Fragment stage | Stock | Installed c6068867 and tiled 4c6351b5 | 94323c63 | 8701144a |
|---|---:|---:|---:|---:|
| Phong | 54 | 297 | 286 | 285 |
| Terrain | 135 | 386 | 381 | 373 |
| Refraction | 107 | 507 | 495 | 490 |
| Ideas logo | 76 | 484 | 481 | 477 |

The new step reduces four scene programs over 94323c63. The combined
patches reduce 13 of 33 compared to installed, leaving 20 unchanged.
All 33 and nine extra control stages passed the instruction, instruction
plus stall, thread, loop and spill/fill checks. The division-free
attribution control uses one more temporary and four more uniforms
versus 94323c63. Terrain uses three more temporaries versus installed.
Ideas still spills seven times. Fourteen scene stages are longer than
stock, including the jellyfish vertex shader at 660 against 147.
Desktop, pulsar and effect2d have the same lengths on all three stages.
Instruction count alone cannot explain their physical losses. Keep the
per-process KWin and client render and TFU observations in the ES test.

The candidate is the strongest integer-only reduction among the fifteen
variants replayed that passed every comparison against 94323c63.
Approximate hardware seeds remain excluded. Several helped 12 stages
but lengthened the ideas shader and would require a separate error bound
for the physical hardware. Other variants regressed terrain or the
division-free control. The first hardware seed experiment failed to
compile on an unavailable NIR helper and does not count as a replay.

## Reproduction and acceptance

M5 directory under command-build is command-os/work/improve21.JS9JNtYM.
m1 holds the stock and previous probes. The k2 control comes from
check21.nzWWGXEv/review/k2. Its root outputs match m1 byte for byte.
p1 through p4 are separate builds and reversals. The selected label
is before in p4, referring to the order of bias and shift. The driver
p4/before/libgallium-27.0.0-devel.so is 22,428,200 bytes, SHA-256
`8701144ab7352bc25b7209a1effa8bd10be53e82de1149d7f32e56f1107d498c`.
All 16 dynamic dependencies matched the control. The EGL and GBM
objects stayed identical. The reversal reproduced 94323c63 and c6068867
and ended with clean sources. The private namespace closed.

Use a new working directory with prev and patch holding the 94323c63
and 8701144a binary32.hpp headers. Set SRC to this folder and JOB to
the M5 directory above or a local copy of the compiler records.

```bash
for check in "$SRC"/../roots/oracle.cpp "$SRC"/verify.cpp "$SRC"/../phong/equivalence.cpp; do
    c++ -std=c++17 -O2 -Wall -Wextra -Werror -ffp-contract=off -I. -Ipatch -I"$SRC/../roots" "$check" -o verify && ./verify || exit 1
done
rustc --edition 2021 -Dwarnings "$SRC/../roots/report.rs" -o compare
./compare "$JOB/m1" "$JOB/p4" before root
./compare "$JOB/../check21.nzWWGXEv/review/k2" "$JOB/p4" before
./compare "$JOB/m1" "$JOB/p4" before stock
```

The last command should report 18 rows for review including the extra
controls, status 2. Do not count it as stock parity. The comparison
against the parent passed 100,663,376 checks. The independent oracle
passed 117,441,536 checks plus 16,777,216 reciprocal and 381,000 scaled
inverse-root checks. Division samples numerators. This does not exhaust
all binary32 pairs or constitute a conformance result.

## Physical review pending

Retain the original three-frame RGB and RGBA probe, the 16,384-pixel
arithmetic probe and the original es.argv. The additional diagnostic
uses its own copy of the client. Build in a fresh Linux ARM64 directory.

```bash
cp "$SRC"/../dri3/compare.cpp "$SRC"/../roots/{reference.hpp,inspect.cpp} "$SRC"/sweep.hpp .
patch -p1 < "$SRC/sweep.patch"
mv compare.cpp check.cpp
g++ -std=c++20 -O3 -Wall -Wextra -Werror check.cpp -lX11 -lEGL -lGLESv2 -o sweep
./sweep --selftest
```

The M5 t1/sweep SHA-256 is
`a7d38a0917bff22f6e0882a54a6a5a29ec252103dbcd453bb3b025e51c8f8650`.
The inspection-only separate build uses inspect.cpp with
COMPILER_INSPECTION_ONLY and the shim. It must never supply live evidence.
For the real diagnostic use only sweep --nested under the Pi owner's
independent mapping, display, health, timeout and READY/G controls.
After the three frames the new code checks 64 disjoint 512-square
integer renders with a one-second fence limit per draw and the original
external wall stop. It covers both exponent parities for every normalized
mantissa. Four words check square root, reciprocal of rounded square root,
reciprocal and division by a varying denominator. Check every word and
both guards. Require SWEEP_PASS draws=64 pixels=16777216 words=67108864
and PIXELS_OK. A mismatch stops progression. Keep the client, controls,
providers and caches separate from scored runs. No global installation.

## Verification record

In t1 and t2 the hardware client was byte-identical. It passed three
synthetic frames, 21 original and nine new corruption or range checks
and five invalid display cases. The separate no-device run compiled
the sweep fragment shader to 117 instructions and four threads with
no spills on 8701144a. M5 also repeated the independent arithmetic
checks on ARM64 and verified exact source reversal. The same tiled-buffer
policy passed 7,680 policy and 25,600 simulated allocation cases with 20
forced allocation failures. None of these checks read a physical pixel.

M5 final.sha covers 1,108 records including the compiler probes,
binaries and CPU trials. Its SHA-256 is
`69a92e4fb1db2db2c05177edb0162a2328fc05755be0941cadd44b5c0e9f0db1`.
The M5 temporary directories and overlay were empty at handback.
