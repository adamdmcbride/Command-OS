# Iris74 memory backing on the Iris 5100

**The unchanged level 15 CTS case stops before dispatch.** The regular
profile returns `NotSupported` at the four-state subdivision check. With
the experimental subdivision setting, x86-64 reaches `vkCreateBuffer` for
17,179,869,184 bytes. HasVK returns `VK_ERROR_OUT_OF_DEVICE_MEMORY`. The
trace records no allocation of that input, descriptor write or dispatch.
The [target](../iris69/tests/sweep-skips.txt), test executables and
installed driver are unchanged. This export is opt-in.

## What is backed

[resident.patch](resident.patch) follows [Iris73](../iris73/README.md).
It adds two paths with different guarantees.

* `HASVK_HSW_HOST_BACKING=1` applies inside HasVK to eligible allocations
  on Linux Haswell with LLC and i915 userptr support. The allocation must be
  plain host-visible coherent memory from 64 MiB through the device's
  1 GiB buffer limit. External handles, WSI, device-address requests,
  dedicated images and allocations with flags stay on their original paths.
  Mesa reserves the entire range in a shared memory file and imports the
  mapping into a BO. It charges the existing Vulkan heap and releases the BO
  before destroying the backing. The original levels 12 and 13 use this
  path without changing their descriptor writes or dispatches.
* The C++ `hsw::ResidentSet` helper in the Mesa source tree lets a cooperating
  caller bind one window per store. The caller supplies the access plan,
  updates the descriptors and submits each pass. Each window must fit the
  active budget, storage range and host alignment. The helper checks import
  support and compatible coherent memory types. It holds imported storage
  through fence completion and frees the buffer and memory before unmapping.
  It allows one in-flight submission and blocks host access, eviction,
  discard and remapping while that submission is pending. The caller must
  serialize access and use that submission path exclusively. See the
  [Vulkan host-pointer lifetime requirement](https://docs.vulkan.org/refpages/latest/refpages/source/VkImportMemoryHostPointerInfoEXT.html).
  The helper is compiled into the probes. Arbitrary Vulkan applications
  do not receive automatic dispatch splitting or fault-driven paging.

Both paths use a C++ store with 64-bit file offsets, checked page-aligned
ranges and per-window space reservation before mapping. Eviction preserves
the data. Discard explicitly punches holes in consumed ranges. A memory file
retains dirty pages until discard or close. The optional unnamed regular
file supports disk writeback. The active import budget excludes stored
pages, other Vulkan allocations, driver overhead and the application itself.
The physical probes used memory files. Disk backing was tested in the VM.

## Why the original still stops

The [pinned host code](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/modules/vulkan/ray_query/vktRayQueryOpacityMicromapTests.cpp#L1015-L1170)
uses a 16 GiB origins buffer and a 4 GiB modes buffer as whole storage
ranges. Its vectors add a nominal 24 GiB host payload. The [Iris limits](../iris71/README.md)
are 1 GiB per buffer and storage range, 2 GiB per allocation and 1.5 GiB
of heap. The machine has 8 GB of RAM. The [buffer size rule](https://docs.vulkan.org/refpages/latest/refpages/source/VkBufferCreateInfo.html)
applies before the new allocator runs. Without `shader64BitIndexing`, the
[descriptor range rule](https://docs.vulkan.org/refpages/latest/refpages/source/VkWriteDescriptorSet.html)
also applies to `VK_WHOLE_SIZE`. Iris73's segmented address arithmetic
does not raise either limit. On i686 both host size expressions wrap to zero
and the vectors would exceed the implementation's maximum lengths.
The oversized i686 run was omitted.

A transparent implementation would need legal whole-range indexing,
backing for the application's live CPU data, and a way to preserve memory
ordering across all GPU accesses when only part of a buffer fits. An
increased property value alone supplies none of those guarantees.

## Evidence

The M5 built the x86-64 and i686 drivers and probes. The two builds of
each ICD matched byte for byte. Under QEMU on the M5 Linux guest,
[store.cpp](store.cpp) passed 99,046 checks per ABI, including shared
memory, unnamed disk files, failed allocation and retry, high offsets,
eviction, reload and discard. [failure.cpp](failure.cpp) uses real Linux
mappings with simulated Vulkan failures. It checks cleanup after eight
failed imports or buffer operations, three submission errors, a timeout
and device loss. It links without a Vulkan loader and provides no GPU
execution evidence. The exported tree is
`09e44829b2636792c654fb4f87967b4c6e2419dc`. The 69-patch forward and
reverse replay also checked the unchanged default export separately.

| Physical Command OS workload | x86-64 | i686 |
| --- | --- | --- |
| Unchanged Vulkan CTS 1.4.7.1 levels 12 and 13, original dispatch and whole bindings | Both passed | Both passed |
| Regular level 15 | NotSupported | NotSupported |
| Extended level 15 | ResourceError | Oversized run omitted |
| Logged levels 13–15, pipeline construction | 3 compiled | 3 compiled |
| Targeted ray suite | 65 passed, 1 unsupported | 65 passed, 1 unsupported |
| Vulkan cases, dithering revision 2 | 266 passed, 11 unsupported | 266 passed, 11 unsupported |
| Same list, revision 1 | 273 passed, 4 unsupported | 273 passed, 4 unsupported |
| Iris73 scatter | 8,192 dispatches passed | 8,192 dispatches passed |
| Project 4 | 200 frames passed | 200 frames passed |
| Arithmetic residency stress | 1,024 windows passed | 1,024 windows passed |
| Independent Iris69 level 15 tiled ray probe | 1,024 tiles passed | 1,024 tiles passed |
| Paged level 15 data, level 12 shader | 64 windows passed | 64 windows passed |

Each regression verdict matched Iris69 Z by case ID. The two Vulkan
profiles cover 277 distinct passing cases in combination. Neither passed
all 277 alone. The project frame hash was `a3c2b1aa51212b25` on both,
with 240 FMA differences on x86-64 and zero on i686. Compilation checks
submitted no GPU work. All rendering results require active i915 samples
and the expected ICD. Full conformance was deferred.

### Separate Highwater failure

The x86-64 game run `iris74testprime` loaded this export's
`4415d7824ae8` HasVK binary. The game process exited zero but the log
contained two compute and six fragment compilation errors reporting that
shader jumps exceeded their encoding range. Keep this build experimental.
The 200-frame checks above exercise a different workload.

The proposed `reach.patch` (SHA-256 prefix `40010f94229d`) matches just the
elk_compiler.c, elk_fs_nir.cpp and elk_nir.c parts of the [older compiler
patch](../vulkan/final/post/hasvk-hsw-highwater.patch). It applies cleanly
to this source tree. The three omitted files already contain newer
branch compaction and loop handling. The proposal is outside this export.
Check actual shader logs, image correctness and the exact RT verdicts,
especially the [six previously lost cases](../iris67/RESULTS.md#highwater-combination-rejected-for-promotion),
before considering it for integration.

[windows.cpp](windows.cpp) imports 16 MiB of input and 4 MiB of output
at a time. It reloads six disjoint spans in reverse order, then covers
the 16 GiB and 4 GiB logical stores in a permutation of all 1,024 windows.
It checks 1,073,741,824 arithmetic results, decommits consumed ranges and
verifies zeroes on reuse. The separate [Iris69 probe](../iris69/tiles/tiles.cpp)
generates centroids in its shader. The first 64-bit attempt stopped at the
disk reserve after 320 tiles and counts as incomplete. Both fresh runs
completed all tiles and the two hit/miss controls.

## Paged ray diagnostic

[rays.cpp](rays.cpp) exercises the same residency helper with a level 15
four-state map, one instance, the force-opaque and disable-micromap
instance flags, force-two-state ray flag and seed 1614676838. It uses
a separate host harness and 64 level 12 dispatches in descending window
order. A level 13 window requires 1,280 MiB. The level 15 BLAS alone adds
256 MiB plus 160 bytes, exceeding the heap even before other allocations.
The smaller window binds 256 MiB and 64 MiB. A separate control moves
every odd ray outside the triangle and requires equal misses and hits.
Each real pass checks every mode against the expected opaque hit, then
evicts and discards both windows.

On each ABI the first control produced 8,388,608 hits and 8,388,608
misses. Every one of the 1,073,741,824 subsequent checks passed and
the active byte count returned to zero after each window. The final
monitor samples were at 45.525 s on x86-64 and 55.332 s on i686.
These are whole-process samples including setup, control and CPU work.
Both runs peaked at 1,117,664 KiB of sampled i915 residency, including
the acceleration structures and other allocations.

[inputs.cpp](inputs.cpp) compared all 268,435,456 micromap bytes and all
1,073,741,824 origin vectors against the original functions on the arm64
control Mac. Both matched byte for byte. The verifier compares the two
ABIs' level 12 SPIR-V listings with level 15, allowing just the different
loop bound. Iris72's assembler validates the reassembled level 12 module
and compares every instruction and numeric ID. These diagnostics are
excluded from the original CTS results.

## Reproduction

From Command OS, use the [Iris69 Z build](../iris69/README.md) and the
[physical safety checks](../iris71/README.md) with the shared GPU lock.
Set WORK to an empty private directory, MESA to the Git store containing
the base tree and EVIDENCE to the private Iris67 record directory.

```sh
p=components/intel/mesa
rustc --edition=2021 -D warnings "$p/iris67/replay.rs" -o "$WORK/replay"
"$WORK/replay" "$MESA" --export-iris74-resident "$WORK/mesa74"
rustc --edition=2021 -D warnings --test "$p/iris74/check.rs" -o "$WORK/tests"
"$WORK/tests"
rustc --edition=2021 -D warnings -O "$p/iris74/check.rs" -o "$WORK/check"
"$WORK/check" "$EVIDENCE"
(cd "$EVIDENCE/lab74" && shasum -a 256 -c "$OLDPWD/$p/iris74/RESULTS.sha256")
```

Compile store.cpp, failure.cpp, windows.cpp and rays.cpp with C++17,
`-D_FILE_OFFSET_BITS=64` and the exported `src/intel/vulkan_hasvk` include
directory. Use Mesa's Vulkan headers and link the Vulkan loader for the
two GPU probes. Compile windows.comp with glslang for Vulkan 1.2 and check
with spirv-val. Use the unchanged test binaries and [Iris72 trace layer](../iris72/README.md)
for individual boundary runs. Run the Iris72 assembler on the x86-64
level 12 QPA, writing 12.spv in the working directory of the ray probe.

Use `HASVK_HSW_HOST_BACKING=1`, disable shader caching and set
`HASVK_HSW_REGION_BITS=26` unless specified below. Enable
`HASVK_STREAM_MAPS=1` for the extended runs only. Use the 256 MiB arena for
the original levels 12 and 13, 1,024 MiB with 30 region bits for the
extended level 15 failure and compile probes, and 768 MiB for regular
regressions. Run `windows windows.spv sample` and then `full` with 30
region bits and a 192 MiB arena. Use 26 region bits and a 768 MiB arena
for the extended tiled and paged probes. Run `rays sample` before
`rays full`. Keep all options process-local.

To reproduce the input comparison using the original pinned CTS files,
set SRC to the directory containing vktRayQueryOpacityMicromapTests.cpp
and RNG to the path of deRandom.c. Use the [source license](../iris70/LICENSE-2.0.txt).
The generated includes stay in the private build directory.

```sh
sed -n '/^tcu::Vec2 calcSubtriangleCentroid(/,/^}/p' "$SRC/vktRayQueryOpacityMicromapTests.cpp" > "$WORK/centroid.inc"
sed -n '/^void deRandom_init(/,/^}/p; /^uint32_t deRandom_getUint32(/,/^}/p' "$RNG" > "$WORK/random.inc"
sed -n '/^struct Origin /,/^static void mapBytes(/p; /^static void mapBytes(/,/^}/ { /^static void mapBytes(/!p; }' "$p/iris74/rays.cpp" > "$WORK/generators.inc"
c++ -std=c++17 -O2 -ffp-contract=off -I"$WORK" "$p/iris74/inputs.cpp" -o "$WORK/inputs"
"$WORK/inputs"
```
