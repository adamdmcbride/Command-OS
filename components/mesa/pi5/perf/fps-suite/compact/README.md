# Exact fragment division and square root on V3D

This private ARM64 library is ready for isolated Pi checks. The M5
build and compiler checks do not establish frame rate or GPU arithmetic
accuracy. The latest measured ES result at preparation was
[335 vs stock 428](../lift/PAIRED.md).

Apply [compact-only.patch](compact-only.patch) on top of the
[parity build](../lift/parity-only.patch), after the tile, arith,
lift and delta patches in that order. Reverse in the opposite order.
The resulting headers match d24/compact on the M5. Other stages
retain the parity build's arithmetic. No other API, desktop driver
or workload changes.

## Two simplifications

* Subtract one exponent unit before packing the quotient. For two
  normal magnitudes the adjusted exponent before a mantissa borrow
  ranges from −127 through 379. With a borrow the minimum is −128.
  As unsigned 32-bit words the negative results start at 0xc0000000,
  and every nonnegative result is below 0xbe000000. The single
  comparison against 0xbf000000 separates them. Only an adjusted word
  of −1 without borrow can round from underflow to minimum normal.
  Subtract the borrow before that equality test. A zero word cannot
  borrow because its two fraction fields are equal.
* For square root and inverse square root use a 32-unit downward
  offset instead of two upper clamps on the normalized estimates.
  The integer corrections and separate roundings remain. The checked
  raw estimate range is ±31 units relative to the target significands.
  The tests exercise all 16,777,216 normalized values. Real hardware
  must still pass the complete output sweep because the CPU estimate
  cannot establish the V3D seed error.

## Verification

M5 command-os/work/improve21.JS9JNtYM contains d24 (build, reversal
and compiler probes) and d25 (independent controls). The library is
d24/compact/libgallium-27.0.0-devel.so, 22,428,088 bytes, SHA-256
`94d3d6e049fa1ab4a5c8405a1d882e54105f03214d820bdc7b816b59d06df659`.
The compact.sha manifest has SHA-256
`8b38b7c9bcc7c90684a4e5c9cb66f89a00cec9982f6b4724ecbeb79e8eb4aa3a`.
Dependencies, EGL and GBM matched the controls. The build reproduced
46238a4d first and recovered 94323c63 and c6068867 after reversal.
The independent sweep client reproduced a7d38a09. Private guest
mounts closed with the VM running as found.

The [42 stage comparison](compact.tsv) covers both precision declarations
and 11 scene probes plus three attribution probes. Six scene fragment
programs shortened, two attribution programs shortened and all remaining
stages held steady. Phong went from 225 to 219 instructions, refraction
390 to 372 and ideas 387 to 376. No thread loss or additional spills.
The earlier all-stage quotient variants in d23 lengthened jellyfish and
ideas vertex programs. A shared vector divisor branch in d24 did not
trigger because the compiler had scalarized those divisions. Neither
experiment is part of the candidate.

With SRC set to this folder, HDR to the patched header directory
and D24 to the retained M5 stage logs, use a fresh working directory.

```sh
set -eu
for f in "$SRC"/{classification,offset}.cpp "$SRC"/../lift/{edges,interval}.cpp "$SRC"/../roots/oracle.cpp "$SRC"/../refine/verify.cpp; do
    c++ -std=c++20 -Wall -Wextra -Werror -O3 -ffp-contract=off -I"$HDR" -I"$SRC/../roots" "$f" -o verify
    ./verify
done
cp "$SRC/../roots/report.rs" .
patch -p1 <"$SRC/../lift/reader.patch"
patch -p1 <"$SRC/readphase.patch"
rustc --edition 2021 -Dwarnings --test report.rs -o tests && ./tests
rustc --edition 2021 -Dwarnings report.rs -o report
./report "$D24" "$D24" compact phase > replay.tsv
cmp replay.tsv "$SRC/compact.tsv"
```

The classification test covered 8,506,048,005 distinct exponent and
fraction difference pairs, with one minimum normal exception. This
checks only the underflow decision. The offset test covered
66,588,770,304 seed pairs using equivalent high-bit buckets. The
independent oracle checked 117,441,536 words and the exceptional-input
test checked 107,216,896. The integer reciprocal, scaled inverse,
modifier eligibility and fallback tests also passed.

Before timing use the ordinary isolated three-frame RGB/RGBA control,
65,536 arithmetic words and 67,108,864 sweep words. Require the same
surface, provider checks, health checks and closure as r23. Repeat a
same-boot control on any new kernel. Keep the eleven scenes unchanged.
