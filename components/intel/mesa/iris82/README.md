# Iris78–82 automatic residency for HasVK ray queries

This opt-in Mesa 27 development export adds a private entry point to the
HasVK driver for Linux on Haswell. The application supplies two logical
buffers and calls `hasvkDispatch82` once. The driver compiles the shader,
selects the window size, binds each descriptor pair and runs the GPU
submissions. The program has no loop over descriptor windows. No layer
intercepts ordinary Vulkan calls.

The scratch budget applies to the two imported storage buffers. The
acceleration structures, driver, CPU cache and backing store use additional
memory. A sparse 32 GiB logical object does not reserve 32 GiB of RAM.
Only pages written to a persistent object consume its backing quota.

| Stage and export | Implementation |
| --- | --- |
| [78 logical](logical.patch) `--export-iris78-logical` | Byte-addressed objects with checked 64-bit offsets, lengths and separate read and write providers. |
| [79 paged](paged.patch) `--export-iris79-paged` | A bounded cache of 64 KiB pages, least-recently-used eviction, dirty writeback, zero holes, reload and backing quotas. Uses memfd or an unnamed file on a caller-supplied Linux filesystem. |
| [80 windows](windows.patch) `--export-iris80-windows` | Derives a joint input and output size from the budget, maximum descriptor range, import alignment and lane count. A short last window has exact descriptor ranges and padded imports. |
| [81 proof](proof.patch) `--export-iris81-proof` | A conservative NIR check for the private dispatch. Reuses [Iris77](../iris77/README.md) to clamp the loop to both ranges. Bypasses cached NIR and compiled lookup for the private compile, separates its binary key and requires fresh compilation feedback. |
| [82 dispatch](dispatch.patch) `--export-iris82-dispatch` | Integrates all four stages in the ICD. Owns descriptor and pipeline resources, submits in order, waits for each fence, checks the padded output and releases the imports. |

The first four exports are development steps. Use the fifth for execution.
The regular export, advertised limits and installed driver are unchanged.

## Contract

Use the matching `anv_hsw_dispatch.hpp` header and the entry point in the
already loaded experimental driver. See [client.patch](client.patch) for
a caller. Provide a valid top-level acceleration structure, shader module,
idle resettable primary command buffer, compatible compute queue, and
the same loader and device throughout. Serialize access until return.
The driver uses the application's Vulkan dispatch functions. A call with
no queue, command buffer, acceleration structure or items is compile-only.

The current shape is a compute grid with a constant lane stride, consecutive
16-byte input elements, four-byte outputs and a ray query. Bindings 0, 1
and 2 are the acceleration structure, input and output in set zero. The
caller supplies the logical element count, lane count and a byte budget.
The compiler checks the induction variable and the outer loop, one read
and write, descriptor strides, invocation ID use and query initialization.
The runtime checks bounds and rejects count beyond the original loop
limit. The caller must supply a valid shader, independent providers with
distinct identities and no hidden aliasing. This check is specific to that
contract. It is not a general proof of arbitrary SPIR-V independence.

Providers run synchronously on the dispatch thread. They must never throw
through the driver or reenter it. Use `Paged::buffer()` for ordinary
random access. Call `flush()` to force dirty cache pages into backing and
drop the cache. The file belongs to the object and disappears at close.
The backing budget counts written pages, independently of the cache.
A quota refusal precedes the write. Other I/O errors can leave partial
writes. For data larger than available storage a reproducible source and
a streaming sink can implement the same interface. They need to understand
only offsets and bytes. A failed window terminates the dispatch.
`Report.completed` counts acknowledged items, without any automatic retry.
A provider failure can leave a partial final output. The runtime retains
in-flight imports through completion or device teardown.

## Reproduction

Use an empty WORK directory and the same pinned Mesa base as Iris77.
LAB is the private lab82 evidence directory beside lab77-grid. The source
export tree is `88ae56069308747dc3244fade0f89356ceb6ccec`.

```sh
p=components/intel/mesa
rustc --edition 2021 -D warnings -O "$p/iris67/replay.rs" -o "$WORK/replay"
"$WORK/replay" "$MESA" --export-iris82-dispatch "$WORK/mesa"
v="$WORK/mesa/src/intel/vulkan_hasvk"
patch -o "$WORK/grid.cpp" "$p/iris74/rays.cpp" < "$p/iris75/grid/probe.patch"
patch -o "$WORK/raygrid.cpp" "$WORK/grid.cpp" < "$p/iris77/host.patch"
patch -o "$WORK/client.cpp" "$WORK/raygrid.cpp" < "$p/iris82/client.patch"
rustc --edition 2021 -D warnings "$p/iris82/controls.rs" -o "$WORK/controls"
(cd "$WORK" && ./controls)
rustc --edition 2021 -D warnings --test "$p/iris82/check.rs" -o "$WORK/tests"
"$WORK/tests"
rustc --edition 2021 -D warnings "$p/iris82/check.rs" -o "$WORK/check"
(cd "$LAB" && shasum -a 256 -c "$OLDPWD/$p/iris82/RESULTS.sha256")
"$WORK/check" "$LAB" --offline
"$WORK/check" "$LAB"
```

For Linux use C++17, `-D_FILE_OFFSET_BITS=64 -O2 -ffp-contract=off`,
include paths `$v` and `$WORK/mesa/include`, and link the client and
inspector with `-lvulkan -ldl`. The M5 incremental build reused Iris76 B
objects, rebuilt the affected translation units, and linked with the
exported `src/vulkan/vulkan.sym`. Repeating those steps using the replayed
sources and reconstructed client must reproduce both libraries and clients
byte for byte. No clean build claim is made.

Run [memory.cpp](memory.cpp) once without arguments and once with the
path to an empty directory supporting unnamed files. Use ARM64 with address
and undefined behavior sanitizers and both Intel ABIs under QEMU.
Compile the six generated fixtures using glslang 15.2.0 with
`-V --target-env vulkan1.2`. Run [inspect.cpp](inspect.cpp) under the
Iris76 offline shim with GRID82 set to the loaded driver's absolute path.
Pass the Iris72 modules for levels 13 through 15 and independent.spv, then
repeat with REJECT_GRID=1 for carried, shifted, conditional, atomic and lane.
Offline compilation does not submit GPU work.

For the physical runs use the shared exclusive Intel lock, external power,
maximum cooling, temperature monitoring and isolated kits. Use Iris77's
streaming profile with region bits 26, 768 MiB arena, VA64 and host backing.
**Unset HASVK_HSW_GRID_LANES**. The private call supplies the lane count.
Keep the verified level 15 module as 15.spv in the run directory. Invoke
the client with `sample` or `full` followed by the mapped library path.
Use a CPU 0 scope at 70 percent, a 10 ms quota period, 2,400 MiB process
limit, no scope swap, a 90 °C stop and a 105-second process timeout.
Use the original Project 4 and CTS probes separately with no private calls.
For Project 4 disable stream maps. For the original levels 12 and 13 use
a 256 MiB arena and stream maps with the Iris72 trace layer. Level 13
requires the larger 3,584 MiB scope and over 4,608 MiB available beforehand.

## Targeted results on December 20, 2026

Command OS on the MacBookPro11,1 used the physical Iris 5100 (8086:0a2e).
The isolated test loaded the two HasVK builds identified in
[RESULTS.sha256](RESULTS.sha256). The 17 installed file checksums matched
before and after each batch.

| Physical check | x86-64 | i686 |
| --- | --- | --- |
| Stored pages crossing 16 GiB input and 4 GiB output offsets | 131,109 results verified | 131,109 results verified |
| Stored tail and bounds | 37 rays, two guards intact | 37 rays, two guards intact |
| Streamed level 15 shader | 1,073,741,824 results verified | 1,073,741,824 results verified |
| Peak CPU package temperature during stream | 77 °C | 78 °C |
| Project 4 rendering | 200 frames passed | 200 frames passed |
| Original CTS levels 12 and 13 | 2 passed | 2 passed |

Each stored run used one call, three submissions and 1.25 MiB of combined
input and output scratch space. Each stream used one call, 128 submissions
and 160 MiB of scratch space. Its source generated 16 GiB of inputs on
demand and its sink verified 4 GiB of results as they arrived. Project 4
returned the same image hash `a3c2b1aa51212b25` with 240 FMA differences
on x86-64 and zero on i686.

The M5 verified forward and reverse replay, both incremental rebuilds,
six paging runs and both compiler targets. Each paging run exercised
4,096 operations per sparse 4, 16 and 32 GiB object. The private compiler
rejected all five unsafe shader fixtures on both targets. Ordinary compiler
output for levels 13 through 15 matched the Iris77 baseline.

The stream uses the captured shader with forced opacity and micromaps
disabled on the instance. It establishes scheduling and result integrity.
Active opacity decoding, a single ordinary Vulkan 16 GiB allocation,
the original level 15 CTS case and full conformance remain unverified.
