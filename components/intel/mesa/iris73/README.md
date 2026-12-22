# Iris73 segmented storage on the Iris 5100

**The original level 15 case still stops before dispatch.** On the 2013
MacBook Pro, the unchanged level 13 shader ran with 16 input regions on
both architectures. The compiler now preserves the upper bits for level 15.
The allocator still cannot create its 16 GiB input buffer. Keep this
experiment opt-in. No CTS code, default driver, boot setting or Vulkan limit
changes with this export.

## How it works

[regions.patch](regions.patch) follows [Iris69 Z](../iris69/README.md).
Set `HASVK_HSW_REGION_BITS` before instance creation. Absent or outside
26 through 30, the option leaves the regular lowering and pipeline cache
UUID intact. Each active size has its own cache UUID. The experiments used
26 for 64 MiB regions and 30 for 1 GiB regions.

For a runtime array with element stride 2^s in a region of 2^b bytes, the
compiler selects the surface with `index >> (b - s)`. It masks out those
high bits before shifting the remaining index left by s. For the level 15
input this selects one of 16 surfaces using bits 26 through 29. Each low
offset stays below 1 GiB. Reversing the order would wrap every 268,435,456
origins. The four-byte output selects its surface with a 28-bit shift.

The C++ functions handle direct Haswell compute loads and stores through a
single static storage descriptor. The first field must be an unsized array
at offset zero with a 32-bit element index, 32-bit scalar or vector data
and a stride of 4, 8 or 16 bytes large enough for the element. The Mesa C
hooks leave descriptor arrays, descriptor flags, dynamic bindings, atomics,
unsupported dereferences and other stages on the existing path. No change
is made to the shader's public descriptor layout.

* The original surface remains available for size queries and other uses.
  An eligible binding receives 16 aliases and one null entry. Table
  exhaustion takes the existing path, reserving two slots for the arena.
* Each alias starts at the descriptor's actual base including its offset.
  The final length is clipped to the remaining range. Absent and excess
  regions select a null surface. The C++ helper uses 64-bit offsets and
  lengths even on i686.
* Mesa serializes lanes selecting different surfaces. The scatter probe
  grew from 43 SIMD16 instructions to 91 and gained two loops. This
  correctness experiment makes no claim of a performance improvement.

## What ran

The M5 built x86-64 and i686 HasVK libraries from Mesa 27.0.0-devel.
The unmodified test executables were Vulkan CTS 1.4.7.1 at
`0d18b347943e5e843529a05c95220e27fe30c538`. All rendered results come from
Command OS on the physical 8086:0a2e. The [verifier](check.rs) checks the
test executable against Iris71, the original SPIR-V assembly against
Iris72, the loaded driver and the call trace.

| Targeted check | x86-64 | i686 |
| --- | --- | --- |
| Original level 13 with 64 MiB regions | Pass | Pass |
| Level 15 at the ordinary limit of 12 | NotSupported | NotSupported |
| Level 15 with the experimental limit raised | ResourceError creating input | Oversized run omitted |
| Standalone pipeline creation, levels 13 to 15 | 3 compiled | 3 compiled |
| [Scatter probe](scatter.cpp) off and on | Both passed | Both passed |
| Project 4 optimal image test | 200 frames passed | 200 frames passed |
| Original ray list | 65/66 | 65/66 |
| Original Vulkan list with dithering revision 2 | 266/277 | 266/277 |
| Original Vulkan list with dithering revision 1 | 273/277 | 273/277 |

The two Vulkan revisions cover different cases. All 277 passed across
the two runs per ABI. The status of each case matches Z. The sole ray skip
is the original level 15 case. Full conformance is deferred.

The physical level 13 trace shows two whole descriptors, a single 8 × 1 × 1
dispatch and a successful submission. Its 1 GiB input and 256 MiB output
exercise all 16 input regions and four output regions. The M5's Intel DRM
simulation supplied compiler comparisons only. The full SIMD8 listings
match the physical level 13 program at 26 bits and the physical standalone
pipeline builds at 30 bits. Those pipelines use the [reassembled
modules](../iris72/README.md) and do not submit work.

The [scatter shader](scatter.comp) makes adjacent lanes choose different
regions at both sides of two boundaries with a partial third region. It
uses a 4 KiB descriptor offset and distinct expected values. Each run
repeats 8,192 ordered dispatches, checks 80 final outputs and checks all
33,556,496 output words for unintended writes. Each recorded pass has
active i915 samples. The Project 4 image hash was `a3c2b1aa51212b25` on
both ABIs. The separate FMA diagnostic reported 240 differences on x86-64
and zero on i686.

[views.cpp](views.cpp) links the actual C++ object from each driver build
with section garbage collection. In QEMU on the M5, 16,417 checks per ABI
covered valid sizes, empty and partial ranges, oversized lengths, sentinel
slots and invalid tags. The last byte of region 15 was 17,179,869,183.
This checks arithmetic only. It allocates no GPU storage.

## Why level 15 still stops

The [original code](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/modules/vulkan/ray_query/vktRayQueryOpacityMicromapTests.cpp#L1015-L1040)
requires one host-visible 16 GiB input, a 4 GiB output and host vectors
with 24 GiB of payload for 1,073,741,824 rays. On x86-64 the first three
large micromap requests succeeded. The next request for 17,179,869,184
bytes returned `VK_ERROR_OUT_OF_DEVICE_MEMORY` in vkCreateBuffer. The
output allocation, storage descriptor writes and dispatch were never
reached. The 32-bit program's size expressions both wrap to zero and the
host vectors exceed their maximum length.

Both profiles report a 1 GiB maximum buffer size, a 1 GiB storage range,
a 2 GiB maximum allocation and a 1.5 GiB heap. The address-space check
in anv_CreateBuffer precedes binding. Each alias references part of an
existing view. It cannot create backing memory or page data in and out.
The [buffer creation limit](https://docs.vulkan.org/refpages/latest/refpages/source/VkBufferCreateInfo.html)
and [whole descriptor range limit](https://docs.vulkan.org/refpages/latest/refpages/source/VkWriteDescriptorSet.html)
also apply. The profile supports shaderInt64 but lacks shader64BitIndexing.
An application would need a 64-bit host, legal whole-buffer ranges,
enough host storage and a way to keep all GPU-visible data coherent.
The separate [bounded experiment](../iris70/README.md) changes the
runner and is excluded from every original result here.

The property queries completed within one monitor sample. For those four
queries only, the verifier requires the dynamic loader's init and fini
records for the same process and exact HasVK path. The wrapper returned
5 for no sampled activity and each query exited zero. The queries match
the [Iris71 limits](../iris71/limits.cpp) line for line. The compiler
probes likewise submitted no work. Every rendering check requires a
loaded driver and active i915 samples.

## Reproduction

From the Command OS checkout, set WORK to a private build directory,
MESA to a Git store with the [base tree](../README.md) and EVIDENCE
to the private Iris67 hardware record directory.

```sh
p=components/intel/mesa
rustc --edition=2021 -D warnings "$p/iris67/replay.rs" -o "$WORK/replay"
"$WORK/replay" "$MESA" --export-iris73-regions "$WORK/mesa73"
rustc --edition=2021 -D warnings --test "$p/iris73/check.rs" -o "$WORK/tests"
"$WORK/tests"
rustc --edition=2021 -D warnings -O "$p/iris73/check.rs" -o "$WORK/check"
"$WORK/check" "$EVIDENCE"
(cd "$EVIDENCE/lab73" && shasum -a 256 -c "$OLDPWD/$p/iris73/RESULTS.sha256")
```

The 68-patch replay checks tree `b0affd74e21a219dee082833ba5f740f66648d5c`
and reverses to the base. All 11,961 tracked entries matched the M5 build
tree. Use the [Z build and profile](../iris69/README.md) for each ABI.
Build the probe with C++17 and libvulkan, compile scatter.comp with
glslang and pass the SPIR-V path as its only argument. Link views.cpp
with the same target's anv_command_nir.cpp.o and `-Wl,--gc-sections`.
Use the physical GPU lock, cooling request and resource checks from Iris71.
Disable shader caching. Set INTEL_DEBUG=cs only for the compiler, scatter
and original boundary diagnostics. Use the [trace layer](../iris72/README.md)
only on the single-case CTS runs. Use LD_DEBUG=libs only on the property
queries. For the boundary and extended profiles, set HASVK_STREAM_MAPS=1
and HASVK_HSW_ARENA_MIB=1360. Return to 768 and unset HASVK_STREAM_MAPS
for ordinary runs. Keep oversized allocations out of the 32-bit runs.

The verifier deliberately retains the failed extended allocation and both
regular skips. The first single-dispatch scatter run was too brief for an
active sample. A queued retry stopped before launch during an orderly
restart. The first x86-64 Vulkan run reached its 2,460 MiB scope limit.
Its partial QPA is preserved separately. Only complete runs with a fresh
3,584 MiB limit and more than 4,800,000 KiB available at entry count for
the two Vulkan profiles. All runs were process-local.
