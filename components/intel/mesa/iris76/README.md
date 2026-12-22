# Iris76 Haswell virtual addresses

This opt-in Mesa 27.0.0-devel HasVK export implements software translation
of 64-bit Vulkan buffer device addresses on the Iris 5100. It does not
give the GPU native A64 instructions. It leaves the hardware aperture,
allocation sizes, published Vulkan features and the default driver alone.

## Address model

[The patch](address64.patch) follows [Iris75](../iris75/README.md).
With `HASVK_HSW_VA64=1`, the command arena begins at
`0x00001234ff000000`. A 16 MiB displacement crosses the low-word boundary
inside the existing arena. One 64-bit virtual interval maps to the same
physical storage as before. Its length must stay below 4 GiB. The arena
reserves the first 64 KiB. Changing the mode changes the pipeline cache UUID.
Select it before creating the instance and keep it fixed for the process.

* CPU binding, sparse binding updates, descriptors, address-based commands
  and opaque memory replay all use the same base. The capture address is
  checked for alignment and bounds before reusing the arena offset.
* The NIR compiler checks both halves of a pointer before lowering global
  loads, stores, atomics and compare-exchange to storage surfaces. If the
  low half wraps, the expected upper word increases by one. A different
  upper word selects an out-of-range offset. A compact micromap reference
  recovers its missing high word using the same carry. This relies on
  uniqueness of the low word within this one interval.
* With `HASVK_HSW_REGION_BITS=26` through `30`, eligible compute loads and
  stores to static storage descriptors use 16 regions and a null surface.
  The new path tracks both halves of the element index times the stride,
  including carry from an aligned array prefix. It handles stride 4, 8
  and 16 for direct runtime arrays of 32-bit scalars or vectors. An index
  high limb reaching this NIR pass selects null because the largest valid
  index fits in 32 bits. This does not add general SPIR-V 64-bit indexing.
  The normal front end can narrow indices before this pass.

## Original workload

The [Khronos source](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/modules/vulkan/ray_query/vktRayQueryOpacityMicromapTests.cpp#L1015-L1170)
creates space for 2^30 rays. It binds both a 16 GiB input and a 4 GiB
output as whole storage descriptors. These are ordinary storage buffers.
Moving a device address through a 4 GiB boundary does not make a 16 GiB
buffer resident. The existing host vectors also consume roughly 24 GiB
at peak. The 32-bit host expressions overflow before conversion to
`VkDeviceSize`. The oversized i686 experiment stays excluded.

The [buffer creation rule](https://docs.vulkan.org/refpages/latest/refpages/source/VkBufferCreateInfo.html)
requires the size to fit `maxBufferSize`. HasVK checks GTT size in
`anv_CreateBuffer` before the host pager is involved. The device reports a
1 GiB buffer and storage range limit. Without `shader64BitIndexing` the
[descriptor rule](https://docs.vulkan.org/refpages/latest/refpages/source/VkWriteDescriptorSet.html)
also limits the effective range of `VK_WHOLE_SIZE`.
The [pipeline](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/modules/vulkan/ray_query/vktRayQueryOpacityMicromapTests.cpp#L1268-L1279)
sets flags to zero. The [Khronos indexing extension](https://docs.vulkan.org/features/latest/features/proposals/VK_EXT_shader_64bit_indexing.html)
requires separate shader support for defined accesses beyond 4 GiB.
Merely advertising that feature cannot resolve this workload. The driver
would also need sufficient host backing and transparent, synchronized
residency for the actual live working set. No limit was raised or bypassed.

## Source and offline checks

The M5 Linux guest built both Intel libraries. The source export is
`60c5e7b1cd05a60bc6801df6e9b926a238b51400`. The default 59 patches and
optional 71 patches applied and reversed. Ten file hashes matched the
export. After the split-view experiments, the M5 restored build B, verified
the ten input hashes again and reproduced both Intel libraries byte for
byte. The warning log includes the preexisting narrowing of push_offset
and two unused ray-query array helpers.

* [arithmetic.cpp](arithmetic.cpp) uses the actual lowering template on
  ARM64 and both Intel ABIs under QEMU. Each checked 8,073 boundary
  inputs, 1,000,000 random inputs and 88 invalid upper words. ARM64
  checked all 1,073,741,824 input/output address pairs on the CPU.
* [address_isa.rs](address_isa.rs) checks the emitted SIMD8 address
  blocks as bit expressions over the 30-bit ray index. It follows
  shifts, masks, ORs and the surface clamp through the binding selection
  and message offsets. A negative control drops an index bit in a
  transient copy of the disassembly. The verifier rejects that copy.
  The check covers address expressions, not the traversal algorithm.
* Both ABIs compiled the captured 502-word level 13, 14 and 15 shaders
  without submitting them. Legacy SIMD8 programs matched Iris74. Legacy, A and B
  used 1,015, 1,083 and 947 SIMD8 instructions respectively. The 61-instruction legacy
  rollover program matched Iris75. B uses 83 instructions,
  and its atomic variant uses 96. These counts are not timing results.
* [cross.cpp](cross.cpp) uses one 96 MiB buffer. [cross.comp](cross.comp)
  reads below the boundary, writes above it and writes a separate array
  across the 64 MiB surface boundary with a 16-byte prefix.
  [atomic.comp](atomic.comp) performs compare-exchange, XOR and a
  dependent load above the boundary. Each run checks every word, including
  unmodified padding. Both CPU reference dispatches passed. The no-op
  simulator recorded and replayed addresses on each ABI. Attempted
  execution under that simulator failed at word 4,194,304 as expected.

## Iris 5100 hardware results

The M5 built A and B. Both ran on the 2013 Mac. The [verification
program](check.rs) keeps the original failure on A separate from the
rerun on B. The temporary driver was selected per process. All 17
installed files are checked against the Iris68-E baseline. Neither
the system driver nor the boot configuration changed.

| Workload on B | x86-64 | i686 |
| --- | --- | --- |
| Isolated `shaderRecordExplicitSTD430Offset_1` | Pass | Pass |
| Rollover and segmented output | 128 submissions passed | 128 submissions passed |
| Atomic update and readback | 128 submissions passed | 128 submissions passed |
| Disk-backed GPU copy and reload | 2 transfers passed | 2 transfers passed |
| Project 4 dithering | 200 frames matched | 200 frames matched |
| Original level 12, extended | Pass | Pass |
| Original level 13, extended | Pass | Pass |
| Original level 14, extended | ResourceError at 4 GiB | Omitted |
| Original level 15, extended | ResourceError at 16 GiB | Omitted |
| Original level 15, regular | NotSupported | NotSupported |
| 66 ray tracing cases | 65 passed, 1 unsupported | 65 passed, 1 unsupported |
| 277 Vulkan cases, legacy dithering v2 | 266 passed, 11 unsupported | 266 passed, 11 unsupported |
| Same 277 cases, legacy dithering v1 | 273 passed, 4 unsupported | 273 passed, 4 unsupported |

All six regression lists matched the earlier case-by-case results. The
sole ray tracing skip was level 15. Eleven Vulkan tests require dithering
v1 exactly, while four require at least v2. Switching to
`HASVK_DITHER_V1=1` covers the eleven and excludes the four. Each case
passed under at least one profile. Neither profile passed all 277 alone.
The highest package temperature across these six runs was 81 °C. The
fan was set to 6,199 RPM and the monitor recorded no thermal stops.

On build A the first 66-case ray tracing list had 64 passes, one
failure and one unsupported case on x86-64. The run stopped before
i686. The initial single-case retest on B has separate monitor and
QPA records. It does not have its own runner checksum file.

The first monitor run stopped for disk space before loading the driver.
Temporary logs then used a private memory filesystem with the same free
space guard. A one-shot readback completed without an active i915 sample.
It was excluded. The repeated probe changes inputs and checks both
outputs for every dispatch. All four runs had active i915 samples, with
8,388,608 invocations and a final readback of 25,165,824 words each.
The actual addresses were `0x00001234ff010000` and `0x0000123500010000`.
Project 4's extracted shader gave hash `a3c2b1aa51212b25` on both ABIs,
with the same 240 x86-64 and zero i686 FMA differences as before. The
query-only limit reports matched Iris71. They exited before the driver
monitor sampled them and do not count as rendering evidence.

These draws checked correctness. The two builds ran at different GPU
clocks. B's 130 x86-64 and 173 i686 clock samples were all at 200 MHz.
On A, 60 of 74 x86-64 samples and 93 of 133 i686 samples were 450 or
500 MHz. The medians on B were 1,154 and 1,051 microseconds respectively,
compared with 515 and 502 on A. A controlled speed comparison is pending.

The 64-bit trace for level 15 ends with
`iris72 buffer bytes=17179869184 usage=32 rc=-2`. It contains no matching
storage writes or compute dispatch. The application did not get as far
as attempting the second buffer. The 1 GiB limit was reached successfully
in the 64-bit and 32-bit level 13 runs. No tiled run counts toward CTS.

## Physical paging

The [Iris75 probe](../iris75/memory.cpp) ran against B with a private
disk directory. On each ABI it allocated one host-visible 64 MiB
buffer, copied its first 32 MiB over the second half, checked every
word, replaced every destination word with the inverse pattern and
submitted the copy again. A final remap after writeback matched too.
The three readbacks checked 50,331,648 words per ABI. Both runs had
active i915 samples, six successful idle writebacks and no writeback
during the mapped interval. The driver released both allocations.
The page directory was empty afterward.

These transfers exercise eviction between uses. They do not demonstrate
GPU fault replay during a dispatch, or simultaneous residency of a
16 GiB input. This test used no compute dispatch. The rollover and
level 12 and 13 tests above ran separately without disk paging.

## Compiler regression and follow-up

A failed to encode a jump in `shaderRecordExplicitSTD430Offset_1`.
The same failure was reproduced offline. B reuses a single buffer view
when the requested arena fits into 1 GiB, removing a duplicated send
and branch for each global access. Allocation and lowering share the
cached budget. The single-view and split-view programs have different
cache UUIDs. The 128, 256 and 1,024 MiB settings produce identical code
for the crossover probe. Default, 1,025 and 1,360 MiB produce the
two-view variant. The 1,360 MiB offline jump control still fails.

Two additional x86-64 M5 controls at 1,360 MiB remain outside the
export. C used nonuniform surface selection and timed out after 640
seconds without completing the first case. D removed a shared branch
around the dispatcher states. The compiler rejected its 22,083-instruction
SIMD8 program. Neither control ran on the physical GPU.

The M5 reran the six original explicit STD430 offset cases with
`INTEL_DEBUG=cs,internal`. Both ABIs produced identical complete SIMD8
programs at 768 MiB. Instruction counts were 15,126, 8,495, 12,776,
7,541, 8,615 and 7,888. All twelve no-op image comparisons failed as
expected. These checks cover compilation only. A register allocation
failure for SIMD16 in the level shader also occurred on the old path.
The backend selected SIMD8 successfully.

The copy-validation shim first stopped in a setup relocation. The upstream
Intel simulator got further, but the 32-bit run crashed when an unmapped
page in a cached BO mapping was reused. This reproduced at 768 and 256
MiB. [offline-map.patch](offline-map.patch) gives each legacy GEM mapping
its own checked shared file mapping and offset. It applies separately to
the Mesa base tree `d8ea3a6ac31f9766977b513978bcb18e35147fff`, outside
the HasVK export. The 32-bit rerun processed all six programs without
the fault. Neither the simulator nor the patch is installed on the Mac.

## Reproduction

From the Command OS root with a fresh work directory, use the Mesa
repository in the [parent instructions](../README.md). The checker needs
the private lab76 evidence and original sibling lab71, lab72, lab74 and
Iris69 records. Raw drivers and dumps stay out of source control.

```sh
p=components/intel/mesa
rustc --edition=2021 -D warnings "$p/iris67/replay.rs" -o "$WORK/replay"
"$WORK/replay" "$MESA" --export-iris76-va64 "$WORK/mesa76"
rustc --edition=2021 -D warnings --test "$p/iris76/check.rs" -o "$WORK/tests"
"$WORK/tests"
rustc --edition=2021 -D warnings -O "$p/iris76/check.rs" -o "$WORK/check"
"$WORK/check" "$LAB76"
"$WORK/check" "$LAB76" --boundaries
"$WORK/check" "$LAB76" --candidate-hardware
"$WORK/check" "$LAB76" --copies
(cd "$LAB76" && shasum -a 256 -c "$OLDPWD/$p/iris76/RESULTS.sha256")
```

Use C++17 and the export's `include` and `src/intel/vulkan_hasvk`
directories to compile the two C++ probes on Linux. Link cross.cpp with
the Vulkan loader. Run arithmetic without arguments on all targets,
then with `full` on ARM64. Compile each .comp file with glslangValidator
using `-V --target-env vulkan1.2` and validate with spirv-val. Pass
the resulting SPIR-V file followed by `reference repeat` for a CPU
reference, `offline` for pipeline checks or `gpu repeat` for hardware.

Keep the original test runner and storage descriptors unchanged. For
hardware comparisons use only an isolated candidate under the
shared Intel lock with AC, cooling, memory and temperature monitoring.
Start with the failing case at 768 MiB. Use the Iris74 feature flags
plus `HASVK_HSW_VA64=1`, region bits 26, host backing and no page
directory. Use 256 MiB for the rollover probes and levels 12 and 13,
768 MiB for Project 4 and regression lists, 1,024 MiB with region bits
30 for the two extended x86-64 allocation controls. Use `HASVK_STREAM_MAPS=1`
only for the extended profile. Preserve complete QPA and monitor logs.
Use `--boundaries` to check B's isolated shader, both ABI probes, Project 4
and original allocation results. Use `--candidate-hardware` for the same
checks plus the targeted RT and Vulkan regression lists.
For `--copies`, use the two original Iris75 memory probes with the same
Project 4 SPIR-V files, `64 gpu`, a 256 MiB arena and host backing.
Set `HASVK_HSW_PAGE_DIR` to a private empty disk directory with space for
the allocation above the pager's 3 GiB reserve. Keep the probe checksums
and both monitored logs in `b/copy-probes`, `b/copy-64` and `b/copy-32`.
Full conformance remains deferred.
