# Geometry replay in the combined Mesa driver

The M5 built Gallium 94551fd3 three times with identical bytes and
restored 47617387 after each series. EGL 19cbec43 and GBM a3647e20
were unchanged. The [driver order](../../../../defaultpack22/gallium.sha)
followed by [three geometry changes](../../../../defaultpack22/geometry.sha)
is the production sequence for the offline fleet25 candidate. Synthetic
counts, trace instrumentation and the llvmpipe vertex correction are
excluded. The [comparison](comparison.txt) records full digests.

## What failed

The first integrated run [gsjoined4](fault.txt) exited 45. The DRM test
double cannot export a completion fence. The original client called
glFinish after each case, so later submissions inherited the first
failure. The combined driver's [synchronization change](../../../../synchronization/gl/failure.patch)
retains this error and stops subsequent binning. The original comparison
expected the behavior of a parent without this change. In particular,
the dependency error after the zero-instance finish occurs as the next
capture starts. Assigning that error to the zero-instance draw would
reverse the order of the two diagnostics.

## What the controls establish

[gsjoined5](build.txt) restored the original driver, released its mounts
and returned the Linux guest to Stopped. Both GL 4.6 and ES 3.2 were
tested twice. Every old repeated-finish output matched gsjoined4 byte
for byte. Wide-interface and multisample output matched apiG22 across
all eight builds. The feedback results also matched gsjoined4.

| Test processes | Cases per process | Check |
| ---: | ---: | --- |
| 32 | 8 | Original negative control with one export error per finish and exact subsequent dependency errors |
| 32 | 8 | One final finish after a batch, with no prior export error |
| 192 | 1 | Each input in its own process, omitting the two redundant rebuilds |

The parent and instrumented parent refused four replay cases. With the
fix and diagnostic counts, each batch emitted records of 120, 120, 360,
360, 96 and 120 bytes in order. Neither zero instances nor an empty
stream allocated a record. The production build had no synthetic
counters. The tests measured no GPU words. The final export error and
unknown DRM parameter are expected only in this fixture. Any such
error on a physical system is a failure.

## Reproduce the comparison

Apply probe.patch to a private copy of ../gs.cpp with patch -p1. Keep
the original executable for the negative control. The additional
client takes desktop or updated and an optional case name from the
INPUTS table in review.rs. The no-device guard remains mandatory for
both probes. The recipe hashes and original captures are in the M5
workspace command-os/work/api1221.uIUi9FfO under gsjoined4 and gsjoined5.

To check the archived output, verify the parent SHA256SUMS from the
features-1221 directory, then run these commands from this directory
with an external scratch folder. The 512 outputs use 34 distinct files.

```sh
rustc --edition 2021 -Dwarnings review.rs -o "$scratch/joined"
for f in records/*; do
  test "${f##*/}" = "$(shasum -a 256 "$f" | cut -d' ' -f1)" || exit 1
done
"$scratch/joined" . --archive
```

The same reader accepts the original gsjoined5 directory without
--archive. It checks all 704 attempts, both streams and their exact
line order. Corrupting the 96-byte allocation, the stride or a required
dependency diagnostic caused three separate rejections.

The Pi trial still needs real counter retirement and GL and ES image
readback under the [isolated trial procedure](../../../../defaultpack22/TRIAL.md).
