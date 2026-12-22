# Scheduled grid-stride loops on Haswell

This opt-in export adds a C++ scheduler to the [Iris76 B](../../iris76/README.md)
Mesa tree. It uses [Iris74 resident sets](../../iris74/README.md) to bind
one input and one output window at a time. The independent probe exercises
a level 15 opacity map. The original level 15 CTS executable cannot run
this way. It still requests a 16 GiB input in one buffer and the available
driver supports 1 GiB. No test files or system defaults change.

## When splitting preserves the work

The original dispatch has eight groups of 128 invocations. Invocation
`i` visits `i + 1024*k` until the loop bound. Each invocation eventually
visits every input region. Reducing the number of groups alone would
skip rays and leave each remaining invocation needing the entire buffer.

[The scheduler](grid.patch) advances the input and output views together
by a whole number of grid iterations. It admits a pair only if the byte
ranges fit both the descriptor limit and the combined budget. It rejects
misaligned slices, partial tails and signed file offset overflow. The
caller provides a matching bounded kernel and must prove independent
pointwise accesses. Global index use outside those addresses, overlapping
bindings, cross-item side effects and synchronization require separate
analysis. This helper does not infer those properties from arbitrary
SPIR-V or intercept application dispatches.

[The probe](probe.patch) derives a separate program from the Iris74 host.
The original is preserved. Each pass supplies 256 MiB of input and 64 MiB
of output. These 320 MiB exclude acceleration structures and the rest of
the driver. The callback waits for a fence and checks each result. The
scheduler releases both bindings before the caller can discard consumed
bytes. A failed render stops the walk and leaves any in-flight memory
owned by the resident set. An eviction or discard error stops the next
submission. Retrying after a partial failure requires the caller to resolve
the previous state.

## Reproduce

From Command OS, set WORK to a fresh directory, MESA to the pinned Mesa
repository and GRID to the private evidence directory. Use the headers
from the export when building. The export tree is
`084bc2aae5141e8b8e4409bca6811b2be00daeb5`.

```sh
p=components/intel/mesa
g=$p/iris75/grid
rustc --edition=2021 -D warnings "$p/iris67/replay.rs" -o "$WORK/replay"
"$WORK/replay" "$MESA" --export-iris76-grid "$WORK/mesa"
v="$WORK/mesa/src/intel/vulkan_hasvk"
for check in test coverage; do
  c++ -std=c++17 -O3 -I"$v" "$g/$check.cpp" -o "$WORK/$check"
  "$WORK/$check"
done
patch -o "$WORK/grid.cpp" "$p/iris74/rays.cpp" < "$g/probe.patch"
c++ -std=c++17 -O2 -ffp-contract=off -D_FILE_OFFSET_BITS=64 -I"$v" \
  -I"$WORK/mesa/include" "$WORK/grid.cpp" -lvulkan -o "$WORK/grid"
rustc --edition=2021 -D warnings --test "$g/verify.rs" -o "$WORK/tests"
"$WORK/tests"
rustc --edition=2021 -D warnings "$g/verify.rs" -o "$WORK/check"
"$WORK/check" "$GRID" --offline
```

The [coverage test](coverage.cpp) compares each sliced address with
a separate counter per original invocation for both 64 and 1,024
windows. On the control Mac, the M5 Linux guest and emulated x86-64 and
i686, every sequence contained 1,073,741,824 visits with index sum
576,460,751,766,552,576. The source replay applied and reversed all 72
patches. Rebuilding against the exported headers reproduced both probe
binaries byte for byte.

For the GPU check, use the shared hardware lock, monitored cooling and
the existing private B launch controls. Use the 768 MiB arena, 26-bit
regions, stream maps, host backing and software VA64. Run each ABI with
`sample` and then `full` beside the captured Iris74 `12.spv`. Preserve
the Iris72 `15.spv` for comparison. The verifier checks that only the
bound constant differs, then checks the mixed hit/miss control and
every result region in sequence. Run `"$WORK/check" "$GRID"` with the
physical records. Full conformance is deferred.

## Allocation control

The first independent sample used a 256 MiB address arena. The micromap
alone needs 268,435,712 bytes, 256 bytes more than that arena. Allocation
failed with result -2 before the first ray reached the GPU. The retained
record in `rejected256/sample-64` belongs to this probe only. The larger
arena setting is specific to this paged workload. It does not alter the
descriptor limits or the original CTS results.

Check the private artifacts against [RESULTS.sha256](RESULTS.sha256)
from the grid evidence directory, including the probe and shader hashes,
before interpreting the logs. The manifest is scoped to this experiment.

## Physical Iris 5100 results

| Independent probe | x86-64 | i686 |
| --- | ---: | ---: |
| Last region sample | 16,777,216 checked | 16,777,216 checked |
| Mixed control before each walk | 8,388,608 hits and 8,388,608 misses | 8,388,608 hits and 8,388,608 misses |
| Full walk | 64 of 64 regions | 64 of 64 regions on retry |
| Mode checks | 1,073,741,824 | 1,073,741,824 |
| Peak sampled i915 residency | 1,117,664 KiB | 1,117,664 KiB |
| Peak temperature on completed walk | 84 °C | 75 °C |

The first i686 walk completed 39 regions before the monitor stopped it
at 90 °C. The retry used the same executable, shader and driver, waited
for a starting temperature below 57 °C and used CPU 0 with a 70 percent
CPU quota and a 10 ms period on the temporary scope. The 105 s timeout,
thermal guard, AC check and fan control remained enabled. All 17 installed
file checksums matched after the retry. The different CPU settings preclude
a controlled timing comparison.

These passes show bounded dispatch and correct readback with a cooperating
host, 64-bit logical offsets, a level 15 map and an unmodified level 12
shader. They do not qualify the original level 15 shader, full-size
descriptors, transparent GPU fault replay or Vulkan conformance.
