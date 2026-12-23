# V3D fragment division with a normalized reciprocal estimate

H is a private ARM64 candidate. Apply [rawfrac-only.patch](rawfrac-only.patch)
to [F](../compact/README.md) without G's tile policy. Reverse just this patch
to recover F. No relaxed math, extensions, application or display changes.
The [last measured ES result](../lift/PAIRED.md) remains D at 335 against
stock at 428. Compiler results cannot establish a frame rate.

## Decision

The M5 built four variants on F. Both variants that used a 16-bit
reciprocal seed increased the refraction probe from 372 to 374
instructions. The automatic three-lane vector branch in a separate
d30 test restored four Phong threads at a cost of 288 instructions
and 70 uniforms versus F's 219 and 27. These are held back.
Scaling the numerator before the multiply shortened refraction to
356 but left two more instructions in shadow and one more in Phong
than H. H scales after multiplication, saving the most instructions
across the 11 unweighted scene programs. No speed ranking follows.

| Fragment program | F | H | Temporaries F to H |
|---|---:|---:|---:|
| Phong | 219 | 210 | 32 to 33 |
| Terrain | 298 | 292 | 48 to 47 |
| Refraction | 372 | 358 | 60 to 56 |
| Shadow | 117 | 108 | 26 to 25 |
| Ideas logo | 376 | 361 | 56 to 55 |

[All 42 stages](rawfrac.tsv) matched across mediump and highp.
No shader gained instructions, lost threads or added spills. The sixth
shorter program is the control with normalization removed, excluded
from scoring. These are one-triangle compiler probes. For comparison
the [stock compiler](../refine/programs.tsv) still emits a much
shorter Phong fragment program.

## Arithmetic contract

Let U = 2^23, and let a and b be the normalized input significands
in [U, 2U). Take n = a when a >= b and 2a otherwise. The exact
quotient significand Q = nU/b lies in [U, 2U−1]. Normalize b to
[1, 2) before requesting a reciprocal s, then multiply a/U by s.
Adding U to the encoded product when a < b doubles it exactly.
Subtract 126U and a 40-unit offset from that word to get the
initial estimate h.

The proof below assumes the hardware returns an encoded reciprocal
within 31 integer steps of correctly rounded and a single, normally
rounded FP32 product. The shader requests separate operations.
The M5 tests cannot establish that hardware premise.

1. [span.cpp](span.cpp) checks both ends of this monotone estimate
   interval for every b. It verifies |s b/U − 1| <= 32/U using
   integer arithmetic. Thus the exact scaled product before rounding
   differs from Q by at most 32Q/U, strictly below 64.
2. Interpreting the word in significand units has slope one in
   [U, 2U), one half above and two just below U. In the last case
   Q < U/(1−32/U), so even the doubled error is below 65. Rounding
   the word adds at most half a step. Including the offset gives
   |h − Q| < 106. The test checks the maximum h separately on both
   sides of the a < b branch, using monotonicity within each side.
   The largest was 16,777,207, below 2^24.
3. Hence the exact signed residual E = nU − hb fits in 32 bits.
   Only its low word is needed. With k = (bits(s)−125U) >> 10,
   the test bounds the signed product and the error before the
   correction is floored. In units of 2^−37 the error bound is
   106 |bk − 2^37| + k 2^15. The maximum was 2,098,921,472,
   less than 2^36. Thus the floored estimate is either the nearest
   integer or one below it. The final exact residual comparison
   selects between them. Half ties are impossible because b < 2^24.
   F retains control of exponent, signed zero and exceptional cases.

## Replay and review

M5 command-os/work/improve21.JS9JNtYM/d32/rawfrac/libgallium-27.0.0-devel.so
is 22,428,088 bytes with SHA-256
`efbbf789d2f1e50b5a18cc0da0eb3928800f3239bcc03c1e6922c0fd6ecde29f`.
The 149-entry ratio32.sha has SHA-256
`7f4eb222ec62c071268e26c5bb29b4c5d339eae8e12687043d44ebb57f386d52`.
The first four-worker preflight stopped before a build due to low
guest memory. The two-worker build verified F, all 16 dependencies,
identical EGL and GBM, and reversal to 94323c63 then c6068867.
Temporary mounts closed and the M5 guest remained running.

The d34 checks covered the 528,482,304 possible encoded reciprocal
inputs through interval endpoints. The independent stress loop compared
100,663,292 forced endpoint calculations to integer division. The
template ran 100,663,296 fragment checks, 107,216,896 exceptional
and boundary checks and 117,441,536 oracle cases. The reciprocal
and scaled inverse checks passed as well.

In a fresh directory use SRC for this folder, HDR for the patched
V3D headers, and D32 for the original logs.

```bash
set -eu
for f in "$SRC"/{span,perturb,quotest}.cpp "$SRC"/../{refine/verify,lift/edges,roots/oracle}.cpp; do
    c++ -std=c++20 -O3 -Wall -Wextra -Werror -ffp-contract=off -I"$HDR" -I"$SRC/../roots" "$f" -o check
    ./check
done
cp "$SRC/../roots/report.rs" .
for f in "$SRC/../lift/reader.patch" "$SRC/../compact/readphase.patch" "$SRC/read32.patch"; do
    git apply "$f"
done
rustc --edition 2021 -Dwarnings --test report.rs -o tests && ./tests
rustc --edition 2021 -Dwarnings report.rs -o report
./report "$D32" "$D32" rawfrac compact > replay.tsv
cmp replay.tsv "$SRC/rawfrac.tsv"
```

For a supervised physical comparison use the existing isolated F
client controls first. Require all three frames, 65,536 arithmetic
words and 67,108,864 sweep words on H before any timing. The sweep
visits every normalized divisor with a permuted numerator and checks
the final output. It does not read the raw reciprocal seed or exhaust
every numerator pair. Retain all failures and remeasure a same-boot
control with the same unchanged [scene arguments](../es.argv).
No installation or global driver selection.
