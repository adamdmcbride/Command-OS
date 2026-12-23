# Two-point isoline reference

This independent program preserves the two input vertices, two control
invocations, isoline point mode, arrayed interface blocks and ordered
feedback names from the per-vertex part of max_in_out_attributes.
It also consumes both endpoints and changes the seed between draws.
The two positions must identify different endpoints, in either order.

With n user vectors and lane c, the sum over one unmodified stage is
S = 2n(n−1) + nc. For feedback vector j the result must be
(n+1)S + n²(2 × draw + endpoint) + 4j + c.
At n=31 the first vector at endpoint zero and draw zero must therefore
be (59520, 60513, 61506, 62499). The C++ client checks every component
and counts four point primitives per pair of draws. A swapped feedback
order must produce exactly 32 differences on the first slice.

The M5 ARM64 Zink and Lavapipe reference has 64 interleaved components.
The unchanged full-width admission check refuses that limit before any
draw. The sliced reference reads up to fifteen vectors plus position,
including a final one-vector slice at width 32. Each of two runs per API
passed 28 draws with 2,864 checked words and 1,792 guard words. This
leaves one-pass 128-component layout and Pi execution unverified.

The first attempt, iso1, passed three runs. Its second GL process failed
the one-second fence condition after width 16. The record does not
distinguish a timeout from a wait error. The software-only iso2 repeat
allowed four seconds per fence, retaining the 30-second process alarm.
No Pi timeout was changed. The Rust reader rejected the earlier partial
record and accepted iso2. No Khronos pass is inferred.

## Reproduction

In a clean scratch directory use I for this directory's absolute path.
Use the pinned [dense reference](../../dense/README.md) environment
and save both streams separately for each invocation.

```bash
cp "$I"/../../dense/{capture.cpp,reader.rs} .
cp "$I"/../../controls/context.hpp .
git apply "$I"/isolines.patch "$I"/reader.patch
g++ -std=c++17 -O2 -Wall -Wextra -Werror capture.cpp -lEGL -lGL -o full
g++ -std=c++17 -O2 -Wall -Wextra -Werror -DREFERENCE_SLICES capture.cpp -lEGL -lGL -o sliced
rustc -Dwarnings reader.rs
for a in gl es; do
  rc=0
  timeout 15 ./full "$a" >"$a.full" 2>"$a.full.err" || rc=$?
  test "$rc" = 2 || exit 1
  for n in 1 2; do
    timeout -k 2 35 ./sliced "$a" >"$a.$n.out" 2>"$a.$n.err" || exit 1
  done
done
./reader .
sha256sum -c "$I"/output.sha
```
