# Pi 5 normalized root and vector quotient

[Latest interleaved Pi results](PAIRED.md) cover 3c6d12fe versus
0014d64f and the single-worker memory trial.

This is an isolated Gallium trial. No installation, version or renderer
selection changes. The [prior comparison](../RESULTS-1221.md) covers
the installed build. See [physical rows](physical.tsv) for all scenes.

## Build

On a clean Mesa 5040b58efe tree apply the pinned de4ef023 export, then
[dri3/tile.patch](../dri3/tile.patch), [roots/arith.patch](../roots/arith.patch)
and [lift.patch](lift.patch). The last patch includes the field changes.
Do not also apply refine/field.patch. Remove patches in reverse order.

On the M5, command-os/work/improve21.JS9JNtYM/d3/lift contains the
22,428,088-byte libgallium-27.0.0-devel.so with SHA-256
`0014d64f88dac90398353749d6071b7ecadc0478de403eb5e6457340766cc13f`.
All 16 dependencies match 94323c63. EGL and GBM stayed byte-identical.
The reversed build recovered 94323c63 and c6068867 and returned to a
clean source tree. All tests use private copies. Closing the client
drops the isolated library without changing the desktop provider.

## Arithmetic

Reduce positive normal inputs to [1,4) by moving the exponent parity
into the normalized value. Use the native inverse-root instruction and
one product for initial estimates only. Recover the rounded significand
with a signed fixed-point correction and an integer comparison against
the exact square. For inverse roots correct the original estimate against
that rounded root to preserve the second rounding. Signed flush-to-zero,
non-finite handling and exponent restoration follow the parent.

[interval.cpp](interval.cpp) tests every normalized mantissa and parity
against the integer reference. For each it permits a window of 32
integer steps either side of the target, clipped to the largest
24-bit estimate. The root correction reads only the upper bits of the
inverse estimate. Testing each distinct bucket against every root
estimate, followed by every inverse estimate against the corrected
root, covers 70,883,631,390 pairs. The host model uses a double
calculation for the seed. Its error bound alone cannot qualify a
different GPU. Repeat the physical sweep with each candidate and GPU.

Division retains the integer estimate. For a shared divisor, classify
the result for a zero, normal, infinite or NaN numerator once. Unsigned
subtraction tests the divisor's magnitude against the closed range
from minimum normal through infinity. Only this range yields zero
when dividing a flushed zero by the divisor. For a normal numerator
the clamp handles non-normal divisors, with a shared replacement word.
[edges.cpp](edges.cpp) covers payload, signed boundary and exponent pairs.
It passed 107,216,896 comparisons. It does not exhaust every division pair.

Use fresh prev and patch folders for the 8701144a and 0014d64f headers.
From that parent directory with SRC pointing here run

```sh
for f in "$SRC"/{edges,interval}.cpp "$SRC"/../{roots/oracle,refine/verify,phong/equivalence}.cpp; do
    c++ -std=c++17 -Wall -Wextra -Werror -O3 -ffp-contract=off -I. -Ipatch -I"$SRC/../roots" "$f" -o check && ./check || exit 1
done
```

d4 and d6 contain the independent M5 checks, including 117,441,536
oracle comparisons, 16,777,216 reciprocal checks and 381,000 scaled
inverse checks per run. d6 also ran edges. The separate parent comparison
passed 100,663,376 cases. The policy test accepted 18 of 7,680 tuples
and the 25,600 fallback cases produced 40 attempts and 20 retries.

## Compiler results

[compile.tsv](compile.tsv) shows the 33 representative stages. Thirteen
shortened from 8701144a and twenty stayed the same. Phong fragment went
from 285 to 243, terrain from 373 to 331 and ideas from 477 to 403.
Ideas spills fell from seven to zero. The three attribution-only shader
variants remain separate from scored work. All 42 stages passed the
instruction, instruction plus stall, loop, thread and spill/fill checks
versus the integer and tiled controls. Fourteen scored stages remain longer
than stock. These are probe programs, not captured timed binaries.

The M5 d7 compiler trace showed why the 31-temporary Phong result has
two threads. The first four-thread allocation actually used 39 temporaries
and failed. The 31 count describes the subsequent two-thread compilation.
Private d5 and d8 explored twelve retry thresholds. At 44 and above four
threads became possible but the program grew to 253 instructions and 76
uniforms from 28. d10 tried eight uniform reuse distances. None solved
the increase. No scheduler changes are included.

## Physical comparison method

The Pi operator ran the unchanged [ES arguments](../es.argv) at
1920×1080, five seconds per scene, on the same board. Stock was the
ordinary Raspberry Pi OS labwc desktop with Mesa 26.2.8. Command used
the boardup3 desktop, borderless Gamescope 2ad622fe and the same
XWayland layout as the previous comparison. Only the ES client received
the temporary library. Stock measurements are from the earlier boot.
The three Command builds each passed the three-frame RGBA and X11 RGB
check, 65,536 arithmetic words and 67,108,864 sweep words. They used
r22px, r22ar and r22sweep with suffixes a, b, c. All starts were
operator-controlled on boot 56c52bfa for these three builds.

Verify the operator acceptance manifests, then regenerate from the
unmodified input directories with U pointing at pi-updates.

```bash
for d in "$U"/afesstock0{1,2,3} "$U"/afesr22{a,b,c}{1,2,3} "$U"/r22{px,ar,sweep}{a,b,c}; do
    (cd "$d" && shasum -a 256 -c --status actual.sha && shasum -a 256 -c --status verified.sha) || exit 1
done
rustc --edition 2021 -Dwarnings --test compare.rs -o tests && ./tests
rustc --edition 2021 -Dwarnings compare.rs -o compare && ./compare "$U" | diff -u physical.tsv -
```

## Pi results on 56c52bfa

Three runs per condition give stock 428, tiled 319, integer 324 and
lift 331. The new shader build scored 334/331/331. Its median improved
3.76% over tiled and trails stock by 22.66%. Seven scene medians
improved over tiled. Desktop tied and texture, effect2d and pulsar
lost 1, 1 and 2 FPS respectively. All eleven remain below stock.
Compared with tiled, Phong improved 250→289 FPS, bump normals
575→625 and ideas 440→471. These comparisons include a change in
time order. The last candidate ran after both other builds.
Do not replace the installed driver on this evidence.

[render.rs](render.rs) checks raw per-client engine observations. It
requires 12 samples in each of the nine accepted runs, stable processes,
distinct DRM IDs, monotonic counters and consistent timing. Run
`rustc --edition 2021 -Dwarnings render.rs -o render && ./render "$U"`.
Rows are milliseconds of engine time per second, normalized by elapsed
uptime. Count only deltas between the same two samples per engine.
Never add the global counter to process totals.

| Sample intervals per run | Seconds across nine runs | Client | KWin | Global |
|---|---:|---:|---:|---:|
| Ticks 4 to 84 | 213.52 | 685.78 | 300.11 | 985.90 |
| Ticks 84 to 180 | 247.71 | 742.06 | 187.26 | 929.22 |
| Combined | 461.23 | 716.01 | 239.50 | 955.46 |

Gamescope and XWayland had zero sampled render deltas throughout.
This measurement excludes CPU and other engines. Timestamps, job
completion and the per-process and global reads are asynchronous.
Nine of 99 short intervals exceeded 1,000 global ms/s. Preserve that
skew and use longer totals for comparisons. There are no exact scene
timestamps or matching stock compositor counters. These results
cannot assign individual scene costs, predict recovered FPS or
establish direct scanout eligibility.

The KWin cost is a lead for independent testing. Compare actual
display plane format and modifier support to the presented buffers
and check labwc and KWin counters at unchanged resolution, display
refresh, scene order and quality. Do not infer plane support from the
DRI3 screen/window modifier lists. The
[Pi kernel reference](https://github.com/raspberrypi/linux/blob/rpi-6.18.y/drivers/gpu/drm/vc4/vc4_plane.c#L2570-L2650)
has separate format and modifier checks. The active Command kernel is
a different revision. A direct desktop experiment would be diagnostic
and must stay separate from the Gamescope comparison.

## Worker and memory results

The earlier [brief receive](../refine/host/handoff.rs) ran on two
dedicated workers on CPUs 2 and 3. Physical r22pair p50 went from
5,407.5 to 389 ns. Combined CPU per exchange fell from 4,779.4 to
866.3 ns. These are medians across three process medians. The
same-application stock port has not been measured with this placement.
Use only for continuously paired workers and check idle power and
mixed latency before broader adoption.

On the Pi, r22prefetch slowed the median sequential read by 2.69%.
Bulk page preparation lowered the cold median by 0.81% with mixed
individual runs. Removing huge pages raised the cold median by 0.30%.
Keep these disabled.

The [Rust helper](cold/dense.rs) splits a large, independent fill
between two threads in an opt-in trial. The second trial also splits
the linear sum. Each process measures a fresh 16 MiB vector including
allocation, helper creation and join. Both arms check all 2,097,152
words and four sums in each traversal order. The process must have
two allowed CPUs. The helper falls back to serial on failure to launch,
which the diagnostic refuses to count as a split result.

On M5 Linux ARM64, the first trial d6 reduced median fill time from
597,679 to 480,135 ns but increased CPU from 598,541.5 to 782,667.5 ns.
The second, d9, reduced fill time from 631,138.5 to 532,324 ns and read
time from 233,192.5 to 167,337 ns. The guest is not a performance
proxy for the board. The operator's r22duo used exactly d9 on CPUs 0
and 1. Four launches per arm produced the following medians in ns.

| Pi operation | Serial | Split |
|---|---:|---:|
| Fill elapsed | 4,519,953.5 | 4,527,342 |
| Fill CPU | 4,467,166 | 8,737,223.5 |
| Sum elapsed | 1,179,664.5 | 1,385,361 |
| Sum CPU | 1,174,134 | 2,582,061.5 |

Reject the split implementation for this workload. The code and
[delta](sum.patch) are retained only to reproduce the trials. Neither
is linked into a service or the platform benchmark.

In a fresh ARM64 Linux directory, copy cold/*.rs. To reproduce d9
apply sum.patch with -p1 first. Use the matching reader for each build.

```bash
set -e
for f in dense cold_report; do
    rustc --edition 2021 -Dwarnings --test -O "$f.rs" -o test && ./test
done
rustc --edition 2021 -Dwarnings -O -C overflow-checks=yes -C strip=symbols cold.rs -o cold
rustc --edition 2021 -Dwarnings cold_report.rs -o report
for m in serial split split serial split serial serial split; do
    timeout 10 taskset -c 0,1 ./cold "$m"
done > proc
./report < proc
```

The report lists mode, fill wall ns, fill CPU ns, minor faults, linear
wall ns, stride 4051 wall ns and, for d9, linear CPU ns. Use only
accepted operator logs with both wrapper manifests checked.
The ARM64 d9 client SHA-256 is
`384dd8e41bc25f0765ba87dad62d1ee299774bae70e6601484c9f3ed9f4ec3cd`.

## Follow-up on the rounded root and overflow clamp

Apply [delta.patch](delta.patch) after lift.patch. To reproduce the
M5 d12 build the alternative is to apply joint.patch
(3a50ecce) in place of lift.patch. Both paths generated byte-identical
binary32.hpp (d8966cfc) and binary32_nir.hpp (1fe86b5f).
The actual build compared lift, the overflow change alone (clamp),
the root change alone (residue) and both together (joint). Reverse
each patch before applying another. For the single-change controls
use just the corresponding first or second hunk of delta.patch.

* The signed exponent difference is represented in a 32-bit unsigned
  word. On normalized inputs the rounded quotient significand is in
  [2²³, 2²⁴]. On positive overflow the packed exponent is at least
  255 and at most 380. Adding the significand minus 2²³ cannot wrap
  or reduce that value. The existing shared unsigned clamp already
  saturates it to infinity. The negative wrap, underflow edge and
  non-normal operand cases still have their own handling.
* Only the low 32 bits of the scaled root radicand are used. Shifting
  by 23 or 24 places removes the sign, exponent and implicit leading
  bit. Shift the original word once and reuse it in both residuals.
  The estimate, exact correction and second rounding are unchanged.

In the M5 folder above, d12/joint/libgallium-27.0.0-devel.so
is 22,428,088 bytes with SHA-256
`3c6d12fe65b502dff91513a7cf1952756c79b42d410a98207d768ed082fd9205`.
All 16 dependencies matched, EGL and GBM matched, and reversal
recovered 94323c63, c6068867 and the clean source tree. The base
control reproduced 0014d64f. Each of the four builds passed the
117,441,536 oracle and 107,216,896 edge checks. d13 repeated the
joint checks, domain and interval proofs, nested-display refusals,
inspector and allocation controls. Its sweep executable is identical
to d6. The guest returned to Running with private mounts closed.

Compared with 0014d64f, [joint.tsv](joint.tsv) shows 13 of 33
scene stages shortened. Four of nine extra control stages shortened.
No other lengths changed. Phong fragment and jellyfish vertex used
one extra temporary each. No additional stalls, spills, fills or lost
threads. Two precisions agreed. The C++ controls ran on ARM64. The
V3D probes compiled without rendering. These observations alone do
not establish any physical speedup.

Use the patched reader below and run
`./report "$D12" "$D12" joint lift` against the retained compiler logs.
The physical control is 0014d64f. Repeat the 1080p RGB and RGBA
check, the arithmetic pattern and the full normalized sweep before
interleaving the same 11 ES scenes. Record per-process KWin and
client GPU deltas in each run and keep the host provider unchanged.

## Desktop shader controls

On M5 the d11 guest used the no-device shader compiler to check
[overlay.cpp](overlay.cpp) against the exact Raspberry Pi OS Gallium
38db2ce4, installed Command c6068867 and trial 0014d64f. The last
two used the same EGL 6ee60462 and GBM a3647e20. The probes separate
ordinary sampling from arithmetic operations relevant to compositor
effects. The [KWin shader generator](https://github.com/KDE/kwin/blob/v6.6.2/src/opengl/glshadermanager.cpp#L148-L204)
is context only. These are independent synthetic ES shaders. We do
not have a live capture of the compositor shader, confirmed KWin
version or evidence that it ran a particular effect.

| Fragment example, instructions | Stock | Installed | Trial |
|---|---:|---:|---:|
| Plain sample | 9 | 9 | 9 |
| Sample and tint | 14 | 14 | 14 |
| Matrix and premultiplied bias | 24 | 24 | 24 |
| Unpremultiply, transform and clamp | 35 | 164 | 143 |
| Rounded edge with width from derivatives | 33 | 128 | 109 |
| Both operations | 51 | 282 | 248 |

All vertex and binning lengths matched. The unpremultiply and
combined examples went from two to four threads in the trial,
each using two extra uniforms. No spills or fills. Both precision
runs agreed. Counts cannot predict time spent compositing.

The d11 launch uses the same ARM64 setup as the
[scene probes](../roots/README.md). Compile with assertions,
-DCOMPILER_INSPECTION_ONLY and -lEGL -lGLESv2. Refuse any guest
with /dev/dri. Invoke the client with mediump and highp separately,
followed by plain, modulate, matrix, unpremul, corner or combined.
Save LABEL.PRECISION.MODE.out and .err with the labels stock,
installed and lift. The command below reproduces the compiler
comparison with the validated raw directory D11.

```bash
cp "$SRC"/../roots/report.rs .
patch -p1 < "$SRC"/reader.patch
rustc --edition 2021 -Dwarnings --test report.rs -o test && ./test
rustc --edition 2021 -Dwarnings report.rs -o report
./report "$D11" "$D11" lift installed overlay
./report "$D11" "$D11" lift stock overlay
```

The stock comparison exits 2 with the three longer fragment programs.
Preserve these failures. Do not count the compiler replay as a timed
or rendered comparison.

The d14 replay reproduced every d11 log byte and added 3c6d12fe.
Use `./report "$D14" "$D14" joint lift overlay`. The three affected
fragment programs fell again to 141, 107 and 243 instructions.
The combined one used one extra temporary. The three simpler programs
remained unchanged.

## Sharing the exponent calculation

On top of 3c6d12fe, the experimental [parity-only.patch](parity-only.patch)
reuses the exponent adjustment on non-vertex stages. Adding 127 shifted
by 23 places toggles bit 23 and leaves the bottom 23 bits unchanged.
Masking off the upper byte gives the original seed's mantissa and parity
in one word. Its top bit is the same shift selector as the biased
exponent modulo two. Both paths retain the original fixed-point
residual and round twice for the inverse root.

The d18 variants (share, parity, whole) increased the length of one,
four and three stages respectively, counting diagnostic shaders.
All of those increases were in vertex programs. The d19 build
preserves the vertex expression. Its [results](phase.tsv) show
five shorter scene fragment programs, with no change to the other
28 stages. The diagnostic without division also shortened. No loss
of threads, extra spills or extra uniforms. Run
`./report "$D19" "$D19" phase joint` with the same reader patch.

M5 d19/phase/libgallium-27.0.0-devel.so, 22,428,088 bytes,
`46238a4d5e3003ab5e61c94d8dfac4f64fa37cd59a52dcec9e8be3a4f1794c31`.
Full phase.patch (d60555e0) against 94323c63 produced identical
headers to joint.patch followed by parity-only.patch. d19 reproduced
the 3c6d12fe control, matched dependencies, EGL and GBM and reversed
cleanly. d20 repeated the d13 arithmetic, allocation, and inspector
checks. Its sweep client matched d6. Keep this separate until
a physical comparison against 3c6d12fe passes independently.

## Presentation evidence

The Wayland backend adjacent to Gamescope 2ad622fe has SHA-256
530a8f3c5177b635ba608f6a46d556d16aafe1b6be534a9647baca71854c6926.
It already marks the base layer opaque and supplies a full region.
See the [original layer state](https://github.com/anatase-org/gamescope/blob/5832f1af2d45c45dee94b53451d81e92d0f6c178/src/Backends/WaylandBackend.cpp#L1690-L1716)
and [surface update](https://github.com/anatase-org/gamescope/blob/5832f1af2d45c45dee94b53451d81e92d0f6c178/src/Backends/WaylandBackend.cpp#L1620-L1638).
Repeating that hint would not establish a scanout change. The
operator logs identify the installed EGL and Gallium mappings
in KWin. They do not show which plane or compositor shader was
used for each frame.

## Single-worker ARM64 memory trial

The previous two-worker trial spent more CPU. [lane.rs](lane.rs)
instead tries paired non-temporal stores and loads on a private
anonymous CPU vector. It processes 64 bytes per block and uses a
scalar tail. The sum uses four 128-bit NEON accumulators. Both
arms use wrapping unsigned sums and check the exact result.
The fixed 16 MiB ascending sequence cannot overflow. This changes
the loop as well as the access hints, so measured differences
cannot be assigned to cache hints alone. Do not use this on device
mappings, shared DMA buffers or as a synchronization primitive.

In a fresh directory with SRC pointing here, reproduce d17 on
Linux ARM64 with Rust 1.85.1. The client SHA-256 is
`b1d29a7e69cc2686a26b5940dd5fc4fd22defb025a126e8ec66fcdf5e79a8905`.

```bash
set -eu
cp "$SRC"/cold/*.rs .
patch -p1 < "$SRC/sum.patch"
patch -p1 < "$SRC/lane.patch"
cp "$SRC/lane.rs" dense.rs
for test in dense cold_report; do
    rustc --edition=2021 -Dwarnings -O --test "$test.rs" -o test
    ./test
done
rustc --edition=2021 -Dwarnings -O -C overflow-checks=yes -C strip=symbols cold.rs -o cold
rustc --edition=2021 -Dwarnings cold_report.rs -o report
for mode in serial stream stream serial stream serial serial stream; do
    timeout 10 taskset -c 0,1 ./cold "$mode"
done > proc
./report < proc
```

The first d15 report failed to compile. d16 had an inappropriate
checked serial addition for the comparison and is excluded. d17
used the original wrapping sum for serial and verified the generated
STNP and LDNP operations. Tests cover lengths from zero through
large buffers, misaligned slices, short tails, wraparound, rejected
arguments, missing CPU capacity, initialization failure and bad records.

The M5 guest ran three batches of eight fresh processes. Median
of batch medians in microseconds, serial then stream, was 604.51
and 518.72 for fill, 228.28 and 149.32 for sequential sums, 1284.69
and 1336.74 for stride 4051. The strided read loop itself stayed
the same. Keep these host results separate from the Pi.
