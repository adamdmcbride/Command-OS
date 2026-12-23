# Pi 5 driver feature candidates

Private ARM64 builds under M5 command-os/work/api1221.uIUi9FfO. All
measurements here used an isolated Linux guest with no DRM device.
Applications discover the new functionality directly in the changed
libraries. No camera, desktop, driver selection or version override was
used. The [registry inventory](../registry/README.md) and [Vulkan feature
fields](../registry/VULKAN.md) track the broader scope. Several features
are still missing. These tests cannot establish conformance.

## Rebuild and test

Start from Mesa 5040b58efe5f8b3894ef58aafa6b9ea67698f25f and export
de4ef02374f76eb69ad70fbd8f215482aed8a1b53ed455ae50cb00082d8e9234.
Each row is an independent delta. Use separate source copies. These
builds do not include later work in other branches.

| Component | Apply after | New change | Test |
| --- | --- | --- | --- |
| V3DV | [domain origin](../domain-origin/README.md), 4b53780a | [points.patch](vk/points.patch) | [Primitive and uniform trace](vk/README.md) |
| V3D Gallium | [coverage](../coverage/README.md) bits and samples, 58b3f34b | [draw-feedback.patch](es/draw-feedback.patch) | [ES 3.2 replay](es/README.md) |
| EGL Wayland | [retry](../wayland-retry/README.md), 5b612ec5 | [luminance.patch](egl/luminance.patch) | [Wire protocol checks](egl/README.md) |
| Rusticl | [coverage](../coverage/README.md) CL requirements, 2c36940f | [migrate.patch](cl/migrate.patch) | [Transfers, events and guards](cl/README.md) |

Keep trace.patch and observe.patch out of candidate libraries. The
[software replay correction](es/softfix/README.md) is specific to an
independent llvmpipe reference. It supplies no hardware support.

Run the following checks from this directory with an external scratch
folder. The checks require only Rust 2021 and the saved captures.

```sh
shasum -a 256 -c SHA256SUMS
rustc --edition 2021 -Dwarnings vk/verify.rs -o "$scratch/points"
"$scratch/points" vk/evidence
rustc --edition 2021 -Dwarnings checks.rs -o "$scratch/capture"
"$scratch/capture" .
rustc --edition 2021 -Dwarnings cl/replay.rs -o "$scratch/migrate"
"$scratch/migrate" cl/evidence/cpu
rustc --edition 2021 -Dwarnings discovery.rs -o "$scratch/discovery"
"$scratch/discovery" .
"$scratch/points" vk/transitions/evidence transitions
rustc --edition 2021 -Dwarnings es/softfix/check.rs -o "$scratch/replay"
"$scratch/replay" es/evidence/soft3
"$scratch/replay" es/geometry/software joined
rustc --edition 2021 -Dwarnings es/geometry/check.rs -o "$scratch/geometry"
rustc --edition 2021 -Dwarnings cl/lifetime/check.rs -o "$scratch/lifetime"
for fixture in software shim
do
  "$scratch/geometry" "es/geometry/$fixture" "$fixture"
  "$scratch/lifetime" "cl/lifetime/$fixture" "$fixture"
done
```

## Physical validation still required

Keep the outstanding standalone OpenCL pitch trial separate. The Pi
owner controls physical tests and promotion. Recheck the selected kernel,
loader, dependencies and driver paths before comparing unmodified and
isolated drivers. Preserve reset, engine, temperature, memory and cleanup
evidence. Discard the test results if engine counters do not establish
the intended workload or a graphics error occurs.

* Render dynamic patch sizes with indexed and indirect draws and
  pipeline binary replay. Read back colors, TCS input, TES output and
  query statistics, including transitions between fixed and dynamic state.
* Replay transform feedback on V3D, with the same object active, zero
  instances, an empty result, a changed attribute layout and spare buffer
  slots. Read all words including padding, with GL and ES controls.
* Exercise both supported Wayland color-management protocol versions
  and an SDR-only setup, checking fallback and subsequent legal updates.
* Run OpenCL core and extension migrations on the GPU with padded image
  and sub-buffer guards, valid and failed events, and released handles.
  Verify fences and exact payloads. The no-device probes deliberately
  refuse a real DRM system.

## Offline results

[builds.txt](builds.txt) fingerprints M5 job recipes, recompilations,
restored builds and namespace exits. The first two Debian software
reference jobs end with code 3 and the Mesa 27 reference with code 7.
They expose a failed readback in both versions. These expected evidence
files remain in the tree. All four independent ARM64 candidate builds
returned code 0 with their original parents restored.

| M5 job | Library digest prefix | Narrow result |
| --- | --- | --- |
| pointcheck1 | 53994f6b | 142 Vulkan primitive encodings and all 552 shader input/output uniform writes matched. |
| fb1 | aac2a51e | V3D accepted seven ES replay calls and rejected six invalid calls. The shim could not emulate counter retirement. |
| light1 | 19cbec43 | Ten failures became zero in 21 luminance cases. Eight retry tests still passed. |
| clmsoft1 | 5d42b519 | All stale host bytes corrected, 896 guards intact, image and copy checks passed. |
| clmarm1 | 342a6955 | V3D migration extension discovered, ten invalid calls and six failed dependencies checked, no GPU transfers. |

Use the earlier [wide-interface changes](../wide-interface/README.md)
only in separate combination tests. The existing Pi OpenCL test targets a
different binary. Passing it cannot qualify the migration change.

## Replay and migration follow-up

The M5 [software](software-results.txt) and [driver](driver-results.txt)
checks used fresh private namespaces. Both batches returned the guest to
Stopped and removed the temporary mounts. These are separate experiments
on the parents named above. The [integrated defaults](../defaultpack22/README.md)
have their own scope. Do not combine binaries across those sets.

| Test | Result |
| --- | --- |
| [Software replay](es/softfix/README.md) | Desktop and ES checked 9,920 words. Controls reproduced wrong counts for zero and changed strides, paused ranges, spare slots and a changed producer stream. |
| [Geometry image writes](es/geometry/README.md) | Corrected GL and ES draw preparation in V3D 7.1. The changed path recorded all six expected nonempty workloads with synthetic counters. Independent software checked 1,024 texels. |
| [Migration lifetime](cl/lifetime/README.md) | Across 180 software events and 144 shim events, failed migration holds were released before pre-registered callbacks in every corrected run. |
| [Vulkan transitions](vk/transitions/README.md) | Dynamic to static switches, indexed and indirect commands, and triangle interleaving matched 156 mode values and 600 uniforms before packet encoding. |

Apply cl/lifetime/release.patch after cl/migrate.patch. Its copy in
defaultpack22 is identical. Apply es/geometry/replay.patch to the V3D
driver. The optional saved stream fixes use active.patch from the prior
gsxfb46 work and es/softfix/retained.patch. Keep vertices.patch on the
software branch only. All synthetic and observer changes are strictly
for tests. On the Pi require actual GPU count retirement, output data
and proper submission and fence completion.

## Build recovery

The M5 restarted while fbsoft2 was configuring its software renderer.
It has no completion receipt. ptes1, meridian1 and meridiancl1 had
empty host logs and no guest results. Preserve those four attempts.
The separate defaultpack22 work covers the combined candidate and
its discovery checks. The following regressions remain separate from
that package.

[Patch ordering](integration/README.md) was checked independently on
the M3 during the M5 outage. The two source orders matched on all
fifteen files and reversed cleanly.

## Combined driver verification

The [integrated geometry checks](es/geometry/integrated/README.md)
cover the fleet25 Gallium candidate across 256 processes and include
the original fence failure. Read the [combined package results](../defaultpack22/README.md)
before targeting the Pi. The system OpenCL loader still needs an
independent entry point and call check on the device.
