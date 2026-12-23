# Trial for division by a shared scalar

Private fragment compiler experiment over [gate.patch](../gate.patch).
Apply [by-one.patch](by-one.patch) only on the two headers matching
[base.sha](base.sha). Check [trial.sha](trial.sha) and reverse to the
same base. Both directions passed with zero fuzz.

The archived d24 probe saw three scalar fragment divisions. The trace
does not establish their instruction spacing or denominator identity.
The experiment looks only in the entry block, at most once per shader.
It requires three scalar 32-bit divisions within 16 ALU instructions,
the same denominator SSA value and component, nonconstant operands,
and all numerators available before the first quotient. A later use of
a result or an intervening definition cannot be hoisted as an operand.

A bitwise comparison selects the shortcut for exactly positive one.
The short path flushes subnormal magnitudes to zero, canonicalizes NaNs
and preserves the sign bit, matching this driver's division policy.
All other values including −1 and adjacent floats use cloned original
divisions through the regular lowering. Merge each pair with a phi and
invalidate control flow metadata. The alternative can lose on mixed
lanes, larger instruction buffers or higher register pressure.

## Evidence

[Checks](checks.txt) include a syntax check of both patched headers
against the local Mesa snapshot and optimized and sanitized host runs.
[unit.cpp](unit.cpp) tested every numerator bit pattern against the
integer reference and compared 16,781,312 cases directly to the prior
template. [match.cpp](match.cpp) used Mesa instruction layouts and
the actual [matcher](matcher.inc) extracted from the patched source.
The 56 matches and 736 refusals include different components, distinct
SSA sources, dependence on earlier calculations, constants, type,
width and scan length. These tests do not execute the control flow pass.

To reproduce, set WORK to the directory containing the patched headers
and SRC to render22. Use the generated NIR headers, Mesa includes and
compiler defines of the pinned builder in HDR. The M3 syntax check used
the supplementary headers in pressure22/arith22 with its params file
and S pointing to claude-vk14-ref/mesa-main/src. The scratch directory
pressure22/render22/shared contains syntaxjob and run.

```bash
set -euo pipefail
sed -n '/^\/\/ Only a cluster/,/^}$/p' "$WORK/binary32_nir.hpp" | cmp - "$SRC/shared/matcher.inc"
for flags in '-O3' '-O1 -fsanitize=undefined,address -fno-sanitize-recover=all'; do
  c++ -std=c++20 -Wall -Wextra -Werror $flags $HDR "$SRC/shared/match.cpp" -o match
  ./match
  c++ -std=c++20 -Wall -Wextra -Werror $flags -ffp-contract=off \
    -I"$WORK" -I"$SRC/../throughput22/shader" "$SRC/shared/unit.cpp" -o unit
  ./unit
done
```

Require the actual Mesa pass, NIR validation and complete reversal on
the M5. Confirm matching on real programs first. Compare both paths
including w = 1, nearby values, mixed lanes and exceptional operands.
Reject changes to unrelated stages, control flow errors, spills or
regressions. Retain the previous driver until paired physical runs
show an improvement and exact output. No selection change here.
