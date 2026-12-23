# Vulkan graphics query regression on V3D 7.1

Use these changes only in an isolated build. The installed 3341efa8
driver and the recovery provider stay separate.

## Diagnosis

The statistics pass inserts elected global atomic adds in the binning
vertex and geometry variants. The later duplicate-write pass drops
atomics whose returned values are unused. That is correct for an
independent application update already owned by the render variant.
The statistics updates have no second owner. Their addresses come from
`load_pipeline_stats_addr_v3d`, and dropping the only add loses the count.

Apply [counter.patch](counter.patch) on the [scheduled](schedule.patch)
3341efa8 sources. It keeps only an integer add whose direct address
producer is that driver intrinsic. Apply [uniform.patch](uniform.patch)
separately to test the compiler optimization with correct counters.
Reverse the same patches on a private tree to check the original.
Neither patch switches the provider or changes feature advertisement.

| ARM64 V3DV library | SHA-256 |
| --- | --- |
| Installed control | 3341efa89e144840a70b29cf5071dd63370d31645d4f42e979fb3f132bc51492 |
| Uniform only, missing counters | 33409bfcf8bb5d1d6a8106b6a99ded048d03856a35a0c694f321c3667d4d4a72 |
| Counter fix only | 8bb810b789f5e76a95b8e142392beab5c00316cb9fe2f5bf70da1c64f21e9a37 |
| Counter fix with uniform optimization | 7e4d71e8ae7ad8d185e842ab1ca8b8046ef1ae896646cb8239f1b498d4506f30 |

The M5 Linux compiler test rebuilt the installed control, applied the
fix, added the optimization, removed the fix, then removed the
optimization. Both control binaries and the earlier b47f8edd parent
matched byte for byte after reversal. An earlier attempt built the
uniform-only image first and correctly stopped at the parent comparison.

The vertex and fragment control used a full-screen triangle without a
geometry shader. Its vertex binning count instruction block was missing
in both unfixed builds. With the correction, the binning program took
106 instructions and the fragment program took 101. The optimized fix
used 91 and 82 respectively. The render vertex program used 35 in all
cases. In the separate [point geometry](point.geom) pipeline, ordinary
binning got the four expected internal writes for invocation, primitive
and clipping counters. Binning took 326 instructions with the fix and
262 with the optimized fix. Shorter programs do not establish lower
latency.

The point control uses one application atomic and one store in each
tested stage. With query support disabled the captured vertex and
geometry programs matched across all five builds. With support enabled,
the fix preserved render programs and both static rasterizer-discard
controls byte for byte against their respective unfixed builds. Only the
ordinary binning variants needed the missing updates. This is compiler
evidence. The no-device shim cannot validate GPU writes.

## Isolated draw check

Compile flight.vert, flight.frag and flight.geom in that order using
`glslangValidator -V --target-env vulkan1.2` into 0.spv, 1.spv and 2.spv.
Validate all three with spirv-val. For a guarded build emit their
little-endian words as three entries in programs.hpp in the same order,
using `static const std::vector<uint32_t> programs[3]`. Use the same
observer headers, compiler options and process isolation as [grid](GRID.md).
Build draw.cpp with GROUP_BOUNDED and GROUP_GRID for the 13 observations.
The SOFTWARE_REFERENCE define selects the CPU control. Without either
GROUP_BOUNDED or SOFTWARE_REFERENCE it requires the no-device shim.
Build read.rs with `rustc --edition=2021 -Dwarnings --cfg draw -O`.
Do not combine the draw and grid Rust configurations.

Each draw uses one triangle per instance and one passthrough geometry
invocation per triangle. No attachments, presentation or timing queries.
The 16 by 16 fragment shader writes a hit count and a mask of flat IDs
per pixel. All bytes outside the 2,048-byte descriptor at offset 4,096
must retain their initial 0xa5 pattern. Each row runs twice with the
query first disabled then enabled. Require all six enabled 64-bit
results in bit order and nonzero availability. The fragment invocation
count is a strict criterion for this test workload only.

| Instances | IA vertices | IA primitives | VS | GS | GS output | FS | Each pixel hits / mask |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| 1 | 3 | 1 | 3 | 1 | 1 | 256 | 1 / 0x1 |
| 5 | 15 | 5 | 15 | 5 | 5 | 1280 | 5 / 0x1f |
| 6 | 18 | 6 | 18 | 6 | 6 | 1536 | 6 / 0x3f |
| 16 | 48 | 16 | 48 | 16 | 16 | 4096 | 16 / 0xffff |
| 17 | 51 | 17 | 51 | 17 | 17 | 4352 | 17 / 0x1ffff |

## Operator review

Require independent authorization for each private process. Compare the
corrected pair for cost only after correctness. The existing installed
control may refuse on missing counts. Preserve any refusal and stop
for review. A control with missing results is ineligible for timing.
Use the grcontrol02 restrictions, including the renderD128-only DRM view,
immutable driver path supplied as argv[1] and one absolute matching ICD.
Check identities, hashes, device mappings, clean kernel state, memory
and cooling separately. A fresh driver hash is required for each arm.

Wait for the two identity lines and exact
`READY drawgs count=10 queries=5 bytes=65536` on stderr. Send one G
after checking the live process within eight seconds. Allow at most
15 seconds wall and 250 ms per hardware fence. Require exit zero and
unmodified separate streams accepted by `reader hardware OUT ERR`.
Require the same submitting client to show independent increases for
binning and rendering. Compute ticks alone can reflect query helpers.
Require all 13 reset triples clean, no unexpected logs, intact guards,
healthy postflight and complete cleanup.

For a separate performance decision use the established fixed compute
controls and repeat a matched Studio workload in both orders, holding
player, profile, scene, resolution, graph mode and thermal policy fixed.
Report frame times, misses and GPU accounting separately from throughput.
The draw client includes host checks and fences and is unsuitable for FPS.

## M5 results and reproducibility

The exact three-stage client passed twice on ARM64 llvmpipe 25.0.7,
including all 163,840 words per run. All seven corrupted query fields
and eight corrupted words were rejected. The C++ client rejected an
incorrect acknowledgment, EOF and a device-free hardware launch. Rust
replay passed in all three configurations and rejected software
transcripts in hardware mode. The original two-stage software check
first hit the 250 ms fence during startup. Software runs now allow 3 s
per fence within the same external limit. Hardware retains 250 ms.

The same SPIR-V bytes were recorded twice per driver without a GPU.
The installed and uniform-only programs lacked statistics address
loads 2, 3 and 4. Both corrected variants emitted them exactly once.
All four variants included address 7. Each run recorded ten matching
query helper CSD submissions. The full geometry client had these QPU
instruction counts, separate from the earlier two-stage test.

| Program | Correction | With uniform optimization |
| --- | ---: | ---: |
| Vertex binning | 103 | 88 |
| Geometry binning | 350 | 287 |
| Vertex render | 31 | 31 |
| Geometry render | 54 | 54 |
| Fragment | 101 | 82 |

Retained privately under ~/Developer/command-build on the M5. In
command-os/work/fp32.lu73WK6t use ds2.display/fix.so and both.so.
ds2/display records the build, shader controls and reversal. The
drawgs1/root script records the exact eight compiler traces. In
pi-kernel-r27/csq.cM0oyiAE use drawhw2 for the build and negative
controls, drawhw2.out for the two binaries, ELF, dependencies and
reference streams. Verify the relative manifests in their directories.

| Artifact | SHA-256 |
| --- | --- |
| ds2.sha | 09f7ab51487b4b5385fde92b9304f500bf19fa781f6d495d41bf12e7fe5596aa |
| drawgs1.sha | dfe8bfa8ef7011e137a8b901c9a3a653bd7b7fcdfb9c950a1c6726c0e980c090 |
| drawhw2.receipt | cb2d8267e12d43ca7bbff9f75e3e5a448117f3f0823496ba11b579126cec5fed |
| drawhw2.out/group | edd4cd1fd73a9bd7d8511c0d0f1070c9facea2c8222fdd2d6911451df42bdd1d |
| drawhw2.out/reader | 462ff0e0a910dec12de1fb6698f5589582f8023f6762d65eb716d49eca9bb26c |

## Isolated Pi 5 validation on boardup3

The Pi operator ran both alternatives with the same guarded client. The ten
DRAW records match byte for byte. Each run verified 163,840 words and all
five query groups for 1, 5, 6, 16 and 17 instances. Bin and render counters
increased independently. Each run recorded 13 clean reset checks.

| Private variant | Operator evidence under pi-updates | SHA-256 of actual.sha |
| --- | --- | --- |
| 8bb810b7 | drawfix01 | c7026f6367dfa8e8a372d1de717606e6098a296998127e05e935890009d7dfcd |
| 7e4d71e8 | drawboth01 | 042c4144814887c05955220fc9787a9a67d48a30fed6adc47dbc8e5adc25baef |

Both manifests verified separately. These are two targeted correctness
runs. Full conformance remains unmeasured on these builds.
Neither run changed the installed 3341efa8 driver.

## Separate Studio demo1 timing

The Pi operator then ran both private libraries in Gamescope and the
regular Studio player on Command OS with graph throughput enabled.
The four actual.sha manifests verified. All four logs ended with clean
closure, zero observed kernel faults and zero CMA allocation failures.

| Session | Variant | FPS | p99 ms | Worst ms | Graph calls / draws |
| --- | --- | ---: | ---: | ---: | ---: |
| gsfixa1 | 8bb810b7 | 372.30 | 7.717 | 11.197 | 2228 / 2228 |
| gsfixb1 | 7e4d71e8 | 373.05 | 8.016 | 13.534 | 2235 / 2235 |
| gsfixb2 | 7e4d71e8 | 369.91 | 7.493 | 10.581 | 2212 / 2212 |
| gsfixa2 | 8bb810b7 | 365.84 | 7.418 | 12.292 | 2195 / 2195 |

The 369.07 and 371.48 FPS means differ by 0.65%. Each variant's repeat
spread exceeds that difference. Both are below the earlier stock Pi OS
desktop reference of 512.74 FPS with the graph off. This compares two
whole platform configurations. It cannot isolate the compositor, driver
or graph cost. It gives no basis for selecting the extra uniform change
for speed. Use the counter-only change for further correctness review.

## Borderless Studio follow-up

The operator repeated demo1 in B, A, A, B order on the same Pi. The
regular 9857c3f2 player used CPUs 0–2 at normal priority. Nested Gamescope
2ad622fe ran borderless on CPU 3 with 640 × 360 input and output, no FPS
cap, and V3D_DEBUG=disable_tfu in the compositor launcher. Command used
graph throughput. The earlier Pi OS graphpi03 desktop run used the same
player on CPUs 0 and 1 at nice 15, graph off and no Gamescope.

| Session | Driver | FPS | p99 ms | Worst ms | Calls / draws |
| --- | --- | ---: | ---: | ---: | ---: |
| graphpi03 | Pi OS stock | 512.74 | 7.060 | 20.080 | 0 / 3076 |
| gsbborder01 | B 7e4d71e8 | 576.70 | 4.045 | 11.822 | 3461 / 3461 |
| gsaborder01 | A 8bb810b7 | 577.49 | 3.941 | 7.148 | 3468 / 3468 |
| gsaborder02 | A 8bb810b7 | 586.47 | 3.731 | 6.065 | 3520 / 3520 |
| gsbborder02 | B 7e4d71e8 | 575.28 | 3.979 | 7.783 | 3452 / 3452 |

A averaged 581.98 FPS (+13.50% over stock) and B 575.99 (+12.34%).
The ordering of the driver means changed from the earlier comparison.
Retain A for further qualification because it fixes the counters with
fewer changes. The data do not establish a consistent speed advantage
for either patch over the other.

The separate matched-scheduling runs held Gamescope on CPU 3 and used
the same player affinity and nice level as stock.

| Session | Driver | FPS | vs stock | p99 ms | Worst ms |
| --- | --- | ---: | ---: | ---: | ---: |
| gsamatch01 | A | 540.44 | +5.40% | 4.711 | 8.335 |
| gsbmatch01 | B | 546.15 | +6.52% | 4.759 | 10.853 |
| gsinstalled01 | 3341efa8 | 539.70 | +5.26% | 4.736 | 7.031 |

All eight actual.sha manifests verified under command-build/pi-updates.
Each Command run closed cleanly with one graph call per draw and no
missed intervals. These short samples compare whole platforms in one
scene. Even the installed driver beat the single stock reference in this
configuration. Compositor, graph and scheduling effects remain confounded.
No driver selection change or broader suite result follows from this test.
