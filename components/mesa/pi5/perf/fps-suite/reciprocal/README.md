# Two independent V3D arithmetic experiments

Both changes start at [I](../vertex/README.md). Keep them separate
from each other and from the candidate sent for hardware review. The
M5 connection ended after I. Only the local Mac CPU models and patch
application and reversal have been tested here. The NIR compiler,
actual V3D instructions, device results and timings are pending.

## Correcting a normalized reciprocal

[rcp-only.patch](rcp-only.patch) replaces the polynomial reciprocal
seed with a normalized hardware estimate in the vertex and fragment
paths. For b in [2²³, 2²⁴), the exact target significand is the rounded
value of 2⁴⁷ / b. Subtracting 32 from a seed within 31 encoding steps
keeps the first product inside the 24-bit operand limits. Apply the
existing integer correction, then retain the exact residual decision,
sign bit, exponent packing, flushing of subnormals and special results.

The test checked all 528,482,304 allowed seeds. The largest residual
was 1,065,087,104. The intermediate quotient was always the target or
one below it. On the host, the full template matched integer division
for all 4,294,967,296 input bit patterns plus 8,160 stage and boundary
checks. Removing the 32-unit offset failed at b=00800000, seed=3f800000.
The estimate bound on the Pi still needs verification.

## Avoiding a repeated square root correction

In [once-only.patch](once-only.patch), a scalar unscaled reciprocal
of a scalar square root becomes one intermediate frsq for the later
rewrite pass. This keeps the rounding of the square root and the
rounding of its reciprocal. The normal pair pass emits the entire
integer correction early. Its own internal frsq can then be expanded
again by rewrite. The earlier integer shortcut still wins. Vector
inputs, scaled numerators and other stages retain their existing code.

[model.patch](model.patch) is solely for a copy of the host header.
It models the nested correction of the estimate. Both layouts in
both models matched the independent reference in 33,559,552 comparisons.
For the 16,777,216 normalized inputs in [1, 4), using the host estimate
directly would differ from the required two roundings on 4,362,792
inputs. Keep the final correction. Only a real NIR trace can establish
how often the original second expansion survives compilation.

## Reproduce

Use a fresh directory, SRC pointing here and BASE pointing to I's
patched V3D header directory. The first diff is applied to a private
copy of the header. The second test uses the unchanged I template.

```bash
set -euo pipefail
cp "$BASE/binary32.hpp" .
patch -F0 -p6 < "$SRC/rcp-only.patch"
cxx() { c++ -std=c++20 -O3 -ffp-contract=off -Wall -Wextra -Werror -I. -I"$SRC/../roots" "$@"; }
cxx "$SRC/rcp41.cpp" -o reciprocal
./reciprocal
patch -R -F0 -p6 < "$SRC/rcp-only.patch"
cmp binary32.hpp "$BASE/binary32.hpp"
cp binary32.hpp nested.hpp
patch -F0 -p1 < "$SRC/model.patch"
cxx "$SRC/once.cpp" -o once
./once
```

For the real driver apply only one of the two driver patches to I
using -p1 from the Mesa source root. Rebuild I separately, verify
dependencies and reversal, and compare all 42 stages at both precisions.
For the second trial also compile an independent probe with
`1.0 / sqrt(x)` in place of `inversesqrt(x)` in each validation shader.
Check the NIR path before interpreting any timing. Retain the two
original sweeps and the exact integer oracle. Keep benchmark shaders
and quality unchanged.
