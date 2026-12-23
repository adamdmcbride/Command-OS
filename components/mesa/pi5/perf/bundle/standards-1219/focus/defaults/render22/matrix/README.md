# ARM64 geometry and lighting arithmetic

The M5 Max compiled 14 workloads in two precisions and recorded three
shader stages per workload in an isolated Linux guest. The guest had
no DRM device. Keep the driver and desktop selections unchanged.
No frame times, physical GPU output or conformance results follow
from these compiler reports.

## Candidate for a controlled comparison

Apply [shared.patch](shared.patch) alone after [gate.patch](../gate.patch).
This changes the vertex path where the existing compiler has already
selected shared normalization for repeated roots or a variable division.
It leaves the fragment path alone. The GL library digest begins
24fcefee3068, and its immediate parent begins 15d0e7d76573.

| Workload and stage | Private I instructions | Gate instructions | Shared instructions | Gate → shared uniforms |
| --- | ---: | ---: | ---: | ---: |
| Terrain vertex | 242 | 240 | 239 | 117 → 120 |
| Terrain binning vertex | 105 | 106 | 104 | 79 → 80 |
| Jellyfish vertex | 555 | 556 | 551 | 212 → 211 |
| Ideas logo vertex | 200 | 205 | 205 | 92 → 93 |
| Full Phong fragment | 210 | 227 | 227 | 42 → 42 |
| Bump normals fragment | 78 | 79 | 79 | 10 → 10 |

Against gate, three stages shrank and none gained instructions, combined
instructions and stalls, loops, spills or fills. Thread counts held.
All 14 fragment reports matched gate exactly. Uniform traffic still
deserves review. Against I, three stages remain larger. Phong moved
from two threads to four but gained instructions. The impact on
elapsed time is unknown. These results concern this private series
only. They do not qualify the installed driver or the fleet25 bundle.

## Why the correction works

For the normalized input in [1,4), the inverse-root estimate times the
input stays above 0.5 in the tested range. Let B be 126 shifted left
by 23 bits. For the positive product word p at or above B, clamping
p minus B to 0xffffff gives the same value as clamping p to 0x3fffffff
and then subtracting B. B is divisible by 2^24. Both low-24-bit square
operations therefore have the same factors before and after rebasing,
including after adding the integer correction modulo 2^32. The final
rounding comparison still uses the rebased word.

[late.cpp](late.cpp) checks all 16,777,216 normalized inputs against
an integer reference for 63 estimates each. Both root and reciprocal
of the rounded root are tested, with the general and square expression
domains. Each version checked 1,056,964,608 pairs including 2,016
products at or above the upper boundary. The ±31 estimate offsets are
model inputs. Whether the physical SFU stays in that range needs a
separate measurement. The [model results](evidence/model.txt) retain the
earlier failure on 403311c5 with estimate 3f190b68.

## Reproduce the M5 comparisons

The M5 work directories below are relative to
~/Developer/command-build/command-os/work. Each has the exact launch
and guest recipes, pins, original compiler output, build digests and
private library copies. Preserve them. Use a fresh directory, the normal
quiet queue and the gl27-joined lease for any rebuild. The recipes expect
a stopped guest and restore that state. The [handback](evidence/handback.txt)
includes all three reversals and all 18 Gallium digests. The corresponding
[rollback records](evidence/rollback.txt) include the original export,
private I, private I after reversal, and restored export, in that order
for each run. All libraries matched the same [16 dependencies](evidence/needed.txt).

1. Start from private I under improve21.JS9JNtYM/d39/mixroot. Its
   [eight predecessor hashes](../../esfollow22/stack.sha) and original
   Mesa build are described in [the earlier notes](../../esfollow22/README.md).
   Verify the full digest in the handback before continuing.
2. [run1](evidence/src.sha) in travel22.TLfddxDx applied square, clamped,
   packed, paired, gate and by-one cumulatively, using the patches in
   throughput22/shader, esfollow22/arithmetic and render22. The last
   diagnostic build printed TRAVEL_SHARED_HIT at the successful matcher.
   Both precisions matched full, nonorm, light-refract and shadow. The
   branch increased instructions for all four. Exclude by-one and its
   marker from the candidate.
3. [run2](evidence/v2.sha) in second22.TLfddxDx tested early, shifted
   and folded individually over gate. These move saturation ahead of
   exponent adjustment, then postpone adjustment across one or both
   squares. Each increased instruction costs on some stages.
4. [run3](evidence/v3.sha) in third022.TLfddxDx tested shared, roots
   and blended separately over gate. The latter two include fragment
   square expressions. Both raised costs on three stages versus gate.
   Keep these two as controls.

Each arm compiled the pinned tileprobe.cpp once per mode and precision
using V3D_DEBUG=shaderdb and the no-device shim. For each capture,
concatenate a line starting with two equals signs and a space followed
by ARM.PRECISION.MODE, then the exact stdout and stderr. Follow the order
in review.rs. The reviewed parameter 4096 warning is specific to that
shim. Reject it on hardware.

## Replay offline

Use an empty external scratch directory. These checks need no network.
The Rust reader compares both precisions, checks repeated controls and
diagnostic match sites, and rejects any growth on the selected path
against its parent under the criteria above. It reports the other
regressions in the last two columns. Four injected defects were refused,
including an increased instruction count with consistent totals.

```sh
rustc --edition 2021 -Dwarnings --test review.rs -o "$scratch/unit"
"$scratch/unit"
rustc --edition 2021 -Dwarnings review.rs -o "$scratch/review"
"$scratch/review" evidence >"$scratch/stages.tsv" 2>"$scratch/result"
cmp "$scratch/result" evidence/verdict
```

To repeat the numerical sweep, use the trial headers from the
[arithmetic replay](../../esfollow22/REPLAY.md). Apply gate.patch then
one run3 patch with zero fuzz and strip level six in the header folder.
Use the same estimate substitution from that replay to create injected.hpp
from the changed binary32.hpp. Compile late.cpp with reference.hpp from
throughput22/shader, the two changed headers and injected.hpp available
on the include path. Use C++20, -O3, -ffp-contract=off and assertions.
The regular and perturbed tests for run2 use the earlier check.cpp and
envelope.cpp with the corresponding patched header.

Next verify the vertex arithmetic on physical V3D, especially values
close to powers of two. Check shader output and uniform reads before
considering a timing comparison. Do not transfer synthetic estimates,
instrumentation or forced capability flags into the runtime.
