# V3D vertex division and repeated roots

I is an isolated ARM64 build for comparison with [H](../ratio/README.md).
Apply [mixroot-only.patch](mixroot-only.patch) once to H, after tile,
arith, lift, delta, parity-only, compact-only and rawfrac-only in that
order. Reverse this last vertex patch alone to recover H. Keep the
existing workload, arithmetic requirements and display settings fixed.

The C++ pass uses H's normalized reciprocal estimate and exact residual
correction for vertex division, retaining the vertex exponent packing.
An existing pass counts 32-bit root operations up to two. Two roots
or one division with a variable denominator select the compact root
layout for this vertex shader. This choice lets the compiler reuse
constants. Both routes must satisfy the same arithmetic checks.
There is no lookup by application, scene or shader name.

## M5 compiler comparison

The [42 stages](mixroot.tsv) come from 14 programs with matching
highp and mediump compiler counts. Four were shorter. The other 38
had equal instruction counts. No additional spills, fills, loops
or lost threads were recorded. Counts cannot establish GPU time.

| Program and stage | H instructions | I instructions | H uniforms | I uniforms |
|---|---:|---:|---:|---:|
| Terrain vertex | 251 | 242 | 134 | 117 |
| Terrain binning | 108 | 105 | 82 | 79 |
| Jellyfish vertex | 572 | 555 | 237 | 207 |
| Ideas logo vertex | 213 | 200 | 99 | 92 |

Always rebasing vertex roots lengthened Refraction from 116 to
121 instructions. Requiring two roots alone left Ideas at 207.
Forcing four threads for Phong increased its fragment program from
210 to 218 instructions and from 23 to 52 uniforms. Those alternatives
are excluded. Phong remains a two-thread fragment shader in I.

In M5 command-os/work/improve21.JS9JNtYM the d39 build reproduced
H (efbbf789), kept the same 16 dependencies and byte-identical EGL and
GBM, and reversed to 94323c63 then c6068867. The private
`d39/mixroot/libgallium-27.0.0-devel.so` is 22,428,184 bytes, SHA-256
`526fcecd1078c59ef6dac1bbe4aea8bc507bc78c9cbf2be58c5cc5c86bff75ec`.
The CPU vertex template passed 107,224,576 comparisons and the
[H arithmetic tests](../ratio/README.md#replay-and-review) were repeated.
Physical execution is still required to check the hardware estimate.

In a fresh directory use SRC for this folder, HDR for the patched
header directory and D39 for the compiler logs.

```bash
set -euo pipefail
cp "$SRC/../roots/report.rs" .
for p in "$SRC"/../{lift/reader,compact/readphase,ratio/read32}.patch "$SRC/read35.patch"; do
    patch -F0 -p1 < "$p"
done
rustc --edition 2021 -Dwarnings --test report.rs -o tests && ./tests
rustc --edition 2021 -Dwarnings report.rs -o report
./report "$D39" "$D39" mixroot rawfrac | cmp - "$SRC/mixroot.tsv"
c++ -std=c++20 -Wall -Wextra -Werror -O3 -ffp-contract=off -I"$HDR" -I"$SRC/../roots" "$SRC/route35.cpp" -o route
./route
```

## Which scenes need work

For the [last paired Pi results](../lift/PAIRED.md), [budget.tsv](budget.tsv)
reports the median of the three **printed mean frame times** on each system
in microseconds. For each row the endpoints use the fastest Command run
against the slowest stock run and vice versa. All eleven lower endpoints
are above zero. No single loss can be explained away by the 1 µs print
resolution. These are different boots and complete display paths.

Terrain needs the most time back per frame, 14.878 ms. Phong is missing
the most FPS, 353. Even if Phong drew at stock speed, the other ten scenes
would still trail stock. Texture, bump normals and effect2d have similar
penalties of 252, 265 and 250 µs. They are worth a separate presentation
comparison because effect2d already has a nine-instruction fragment program.
The differences alone do not attribute that time to KWin or Gamescope.
The earlier sample times are too far apart to separate the scenes reliably.

After the [receipt check](../lift/PAIRED.md#independent-replay), build
budget.rs from this directory with Rust 2021 and pass the operator root
as its sole argument. This reader is specific to the stock and D receipts.
It compares reported frame times directly so integer FPS rounding does
not distort the slower scenes.

## Vertex correctness before timing

The existing sweep evaluates arithmetic in a fragment shader. This
extra client evaluates it in a vertex shader and transfers the four
words as flat unsigned integers. Each of 64 draws emits 262,144 points
at the exact centers of a 512×512 integer target. Both target and
CPU buffer are cleared to a marker before each transfer. The test
checks the 32-word guards, a one-second fence bound and four results
per point against the integer reference. The input covers every
normalized mantissa in both exponent classes with a permuted numerator.
Divisions are sampled, not exhaustive over every pair.

In a fresh directory with SRC set to this directory, build the three
separate ARM64 roles using the private SDK. Never set either control
macro for the nested client.

```bash
set -eu
cp "$SRC"/../{dri3/compare.cpp,refine/sweep.hpp,roots/reference.hpp,roots/inspect.cpp} .
patch -F0 -p1 < "$SRC/../refine/sweep.patch"
patch -F0 -p1 < "$SRC/vertex.patch"
cp "$SRC/transport.cpp" .
cxx() { g++ -std=c++20 -O3 -Wall -Wextra -Werror "$@"; }
cp compare.cpp check.cpp
cxx check.cpp -lX11 -lEGL -lGLESv2 -o sweep
./sweep --selftest
cxx -DCOMPILER_INSPECTION_ONLY inspect.cpp -lEGL -lGLESv2 -o inspect
cxx transport.cpp -lEGL -lGLESv2 -o wire
```

The M5 d36 nested client SHA-256 is
`4c3b3edcbad3dc6b55b436229ce103e512f96b7241191b740e5d79a21e39904b`.
Five invalid displays were rejected before connection. The compiler
inspector only submitted a first draw to the V3D no-device shim.
The software transport test on Debian llvmpipe verified all 67,108,864
words of index and input data, with no claim about V3D arithmetic.
A deliberate quotient offset corruption from 40 to 256 was rejected
by route35.cpp at inputs 3feef35f and 3f800000.

Keep the same parent checks as the r23 sweep, including private
provider identity, Gamescope, the three exact RGB and RGBA frames,
the READY/G handshake and external timeout and health checks. Require
`VERTEX_PASS draws=64 pixels=16777216 words=67108864` then
`PIXELS_OK` from the new nested client. Preserve the separate
65,536 arithmetic words and original fragment sweep. Time only the
unchanged 11 scenes after all checks. No physical approval, system
selection or installation is implied.
