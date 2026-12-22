# Iris77 on the Intel Iris 5100

This opt-in Mesa build lets an independent program run the level 15
ray-query loop over a sequence of small buffer pairs. The earlier
[grid scheduler](../iris75/grid/README.md) used a level 12 shader to
keep each dispatch short. Here the input is the 502-word level 15
module assembled by [Iris72](../iris72/README.md) from the CTS
assembly listing. Its SHA-256 is
`a2eb6c2445b21aff637248b983e83e947bd433e51b4022f79a18d3fd9c06f178`.
The program uses the same file on both Intel ABIs. The assembly record
does not establish the original generator metadata.

## Where paging happens

The [C++ lowering](runtime.patch) works on Mesa NIR after SPIR-V import.
Enable it only in a cooperating process with `HASVK_HSW_GRID_LANES=1024`.
The switch contributes to the Haswell pipeline cache UUID. The default
value is zero. Ordinary compute and the driver's own setup shaders
without a ray query take their original paths.

The compiler recognizes an X invocation ID, a constant grid stride,
an unsigned loop guard and two zero-header runtime storage arrays
indexed by the same induction variable. It rejects unsupported ray-query
shapes in this mode. It creates descriptor length reads before the
guard and uses the minimum of the original limit and the two lengths
in elements. This preserves the original ray query, flags and hit logic.
The Mesa C entry points call the C++ pass and include the cache setting.

The [separate host program](host.patch) supplies disjoint, aligned
windows and the original eight groups of 128 invocations. The caller
must guarantee independent iterations and the correct group count.
The pass cannot prove those properties for an arbitrary application.
Each window covers 8,388,608 rays in 128 MiB of input and 32 MiB of
output. These figures exclude geometry, acceleration structures and
driver storage. The host uses 64-bit file offsets, waits for each fence,
checks every result, then releases the consumed pages. Host backing
uses memfd here. Disk eviction is covered separately in
[Iris75](../iris75/README.md).

The two negative controls move alternate rays outside the triangle
and prefill output with all bits set. One shortens only the input by
73 elements. The other shortens only the output by 309. The entire
excluded tail must remain untouched. The full run repeats both controls,
then checks 128 consecutive windows starting from offset zero.

## Limits of the original executable

No CTS files or test logic are patched. The [original host](../iris71/README.md)
requests a single 16 GiB input and 4 GiB output, plus its own CPU vectors.
The driver exposes a 1 GiB buffer and storage range limit. Host backing
can page an existing allocation but cannot turn a rejected buffer into
a valid descriptor. The 32-bit host also cannot represent the full vectors.
The independent program demonstrates a cooperative execution model.
It does not implement arbitrary GPU page faults, replay or transparent
paging of a single Vulkan descriptor.

## Reproduction

From the Command OS root, use a fresh WORK directory and the pinned
Mesa repository. The exported Git tree is
`5edae0616c3b46a5a16dfe4f5f1e8b3e44f48d95`.

```sh
p=components/intel/mesa
rustc --edition=2021 -D warnings "$p/iris67/replay.rs" -o "$WORK/replay"
"$WORK/replay" "$MESA" --export-iris77-runtime "$WORK/mesa"
patch -o "$WORK/grid.cpp" "$p/iris74/rays.cpp" < "$p/iris75/grid/probe.patch"
patch -o "$WORK/raygrid.cpp" "$WORK/grid.cpp" < "$p/iris77/host.patch"
v="$WORK/mesa/src/intel/vulkan_hasvk"
c++ -std=c++17 -O2 -ffp-contract=off -D_FILE_OFFSET_BITS=64 -I"$v" \
  -I"$WORK/mesa/include" "$WORK/raygrid.cpp" -lvulkan -o "$WORK/raygrid"
rustc --edition=2021 -D warnings --test "$p/iris77/check.rs" -o "$WORK/tests"
"$WORK/tests"
rustc --edition=2021 -D warnings -O "$p/iris77/check.rs" -o "$WORK/check"
(cd "$LAB77" && shasum -a 256 -c "$OLDPWD/$p/iris77/RESULTS.sha256")
"$WORK/check" "$LAB77" --offline
"$WORK/check" "$LAB77" --independent
"$WORK/check" "$LAB77"
```

Use the Linux toolchain and Vulkan loader for the target ABI. On the M5
the x86-64 and i686 builds reused Iris76 B objects, rebuilt the affected
translation units and relinked. Repeating this with the exported sources
produced identical drivers and probes. This is an incremental build check.
The M5 also applied and reversed all 73 patches and separately replayed
the 59-patch default. Offline QEMU compiler runs use the Iris72 pipeline
probe and the Iris76 shim with `INTEL_DEBUG=cs,nir` and the shader cache
disabled. The off setting must match the Iris76 B compiler dump for
levels 13 through 15. A stride of 512 must be rejected for these modules.
A stride of 1024 must emit two length queries and complete SIMD8 code
for all three. These compiler runs do not dispatch.

Use isolated kits under the shared Intel lock with AC, maximum cooling,
a 90 °C stop, a 105-second per-process limit and memory monitoring.
See [Iris76](../iris76/README.md) for the base flags. Use host backing,
VA64, 26 region bits, a 768 MiB arena, stream maps and the 1024 switch
for the independent runs. Place the verified 15.spv in the working
directory. Run `raygrid sample` before `raygrid full`. Keep the process
on CPU 0 at 70 percent quota with a 10 ms period. Preserve the monitor,
clock and exit logs. For Project 4 disable both stream maps and the grid
switch. For the original tests keep the grid switch on, use the Iris72
trace layer and the same arena and stream settings as Iris76's boundaries.
Keep LAB77 beside the lab72 and lab76-resume-1425 evidence directories.
The verifier compares runner hashes, shader listings, trace order and
results against those controls. The full conformance run remains deferred.

## Measured results

The first build applied its grid requirement to every compute pipeline.
That rejected the driver's internal build shaders. The first 64-bit
control read 0 instead of 2 at index 1. The original level 12 run wrote
mismatch records until the monitor stopped it. The rejected driver and
the partial log are identified separately in the evidence manifest.

The revised pass first checks for a ray-query initializer. On the same
Iris 5100 the acceleration structure builds completed, both tail
controls passed and all windows returned the expected hits. The Linux
kernel was `7.4.0-rc7-command-hsw13`. The times are last monitor samples
for the whole process including setup, controls and CPU verification.
They are single runs with CPU limits, unsuitable for a speed comparison.

| Independent level 15 workload | x86-64 | i686 |
| --- | ---: | ---: |
| Full windows checked | 128 | 128 |
| Rays checked, excluding controls | 1,073,741,824 | 1,073,741,824 |
| Untouched tail, shorter input | 73 | 73 |
| Untouched tail, shorter output | 309 | 309 |
| Peak active i915 memory, KiB | 953,748 | 953,748 |
| Last sample, seconds | 46.972 | 50.470 |
| Peak package temperature | 75 °C | 77 °C |

A separate CPU check enumerated every index in the original loop and
matched it to the two byte offsets in the windowed schedule. To reproduce
it, generate a temporary copy of `iris75/grid/coverage.cpp` with
`check(1u<<23) &&` before its two existing calls. The checker verifies
this source against the original. Build with C++17, `-O3` and the exported
header directory. Native ARM64 on the M5 Linux guest and both Intel
targets under QEMU agreed on every visit for 128, 64 and 1,024 windows.
The index totals and the physical readback checks cover different risks.

With grid lowering disabled, Project 4 passed 200 optimal-layout frames
on each revised driver. Both produced `a3c2b1aa51212b25` across 13,107,200
pixels. The x86-64 run counted 240 FMA differences and i686 counted zero,
matching the control. The first CTS attempt after these frames terminated
with exit 153 and an empty QPA because a per-file limit applied to the
whole process. This attempt is preserved in `stockB/level12-64` and has
no test verdict. The separate CTS retry uses the same kit without that
file limit.

The retry passed level 12 on x86-64. Its level 13 process reached the
2,400 MiB scope limit after acquiring the 1 GiB input and was killed
before dispatch. The systemd report in `refused2400/scope.txt` shows
`Result=oom-kill` and a peak equal to the limit of 2,516,582,400 bytes.
Keep this incomplete run separate. For the final series use a memory
limit of 3,584 MiB for level 13 only and require more than 4,608 MiB
available before starting that case. All other cases use 2,400 MiB.
The temporary scopes keep swap disabled.

| Original Vulkan CTS 1.4.7.1 | x86-64 | i686 |
| --- | --- | --- |
| Level 12, 256 MiB input | Pass | Pass |
| Level 13, 1 GiB input | Pass | Pass |
| Level 15, normal exposure | NotSupported | NotSupported |
| Level 15, extended exposure | ResourceError at 16 GiB input creation | Not run, host size overflow |

Each passing CTS run recorded exactly one eight-group dispatch and one
successful submit. The level 15 trace ended at `vkCreateBuffer` with
`VK_ERROR_OUT_OF_DEVICE_MEMORY`. There was no level 15 dispatch by CTS.
The M5 ran [the assembly checker](../iris72/assemble.cpp) on the final
x86-64 QPA for each of levels 12, 13 and 15. All three reassembled
modules validated and matched their respective earlier binaries byte for
byte, including the level 15 module used in the independent program.
Both final driver hashes matched across the independent, Project 4 and
CTS kits. The 17 installed checksums matched before and after each run.
The export stays opt-in and the installed driver stays unchanged.
