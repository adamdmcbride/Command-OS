# Iris 5100 level 15 on the original Vulkan runner

The unmodified case still does not pass. The driver rejected the input
buffer before any ray dispatch. Even if that allocation succeeded, the
compiled origin read would repeat the first quarter of the input four
times. Keep the normal subdivision limit. No changes to the CTS, selected
Mesa build, boot files or desktop settings are required for this audit.

## Direct observations

These are the [same original binaries and test](../iris71/README.md)
and the same opt-in Iris69 Z driver. The only extra component on the
traced runs was a process-local [Vulkan layer](trace.cpp). It records
calls and forwards the arguments and results. It never substitutes a buffer,
shader or result. It logs successful buffer creations at least 64 MiB in size,
all failed buffer creations, single storage descriptors, direct compute
dispatches and queue submissions through vkQueueSubmit.

| Original case | ABI | Requested origin bytes | Observed result |
| --- | --- | ---: | --- |
| Level 13 | x86-64 and i686 | 1,073,741,824 | Pass on each. Both whole-buffer descriptors bound and one dispatch submitted |
| Level 14 | x86-64 | 4,294,967,296 | ResourceError before dispatch |
| Level 15 | x86-64 | 17,179,869,184 | ResourceError before dispatch |
| Level 15 at the normal limit of 12 | x86-64 and i686 | No request | NotSupported on each |

In each failed allocation trace the first three large micromap-related
requests succeeded. Level 15 then requested a storage buffer with usage
32 and got Vulkan result -2, VK_ERROR_OUT_OF_DEVICE_MEMORY. The 4 GiB
output request comes later in the source and was never reached.
No i686 oversized call was attempted. [The host probe](../iris71/limits.cpp)
already demonstrates size wrap and vector length errors before that ABI
could execute the workload.

An earlier attempt at the normal gate on x86-64 stopped for the disk
reserve before the ICD loaded. It produced no QPA. Its exit 143 is
preserved separately. Neither a stopped run nor a support skip is a pass.
The new gate checks and compile probes exited zero. The activity monitor
returned 5 for the i686 gate check and both compile probes because it saw
no GPU activity. The verifier requires a mapped Z ICD, an intact driver
record and a clean child process in these cases. It still requires active
GPU samples for each rendered pass.

## The compiler can build the pipeline

[assemble.cpp](assemble.cpp) reads the prior QPA's SPIR-V assembly for
levels 13, 14 and 15. It uses the pinned CTS SPIRV-Tools library, validates
SPIR-V 1.4, then checks every disassembled instruction including numeric IDs
against the logged assembly. The three modules are each 502 words.
This establishes instruction identity. The original binary generator
metadata was not captured.

[pipeline.cpp](pipeline.cpp) creates a zero-flag compute pipeline with the
original three bindings for each module. It never allocates storage buffers
or submits commands. Both ABIs created all three pipelines on the physical
Mac. The separate M5 x86-64 QEMU run used Mesa's Intel DRM simulator and
the same Z ICD with compiler diagnostics enabled. That run is offline
compiler evidence only.

The SIMD8 disassembly matched from the instruction summary to the end of
each program on all three paths. This comparison covers the reassembled
modules in the standalone probe. It does not establish execution of the
level-15 ray loop. The separate Project 4 checks rendered 200 frames per
ABI with the same output hash, a3c2b1aa51212b25.

For each loop the M5 dump shows a failed SIMD16 register allocation
followed by successful SIMD8 code generation. The level-15 loop compares
a 32-bit index against 0x40000000 and shifts it left four bits into a
32-bit surface-read offset. The first repeated offset is at ray 268,435,456.
The output offset uses a two-bit shift and still fits through the last ray.
The input read would need 34 bits. With the current 1 GiB range it would
instead require 16 independently addressable regions. A change to the
memory allocator alone would leave the address calculation unresolved.
The test forces hits to be opaque, so identical hit classes would be a poor
way to detect repeated origins.

## Address model

The [Rust model](offsets.rs) ran on the M5 and on the control Mac. It
checked all 1,073,741,824 input and output indices in shader lane order.
The single-surface calculation loses the high bits on 805,306,368
origin reads. Splitting the index before scaling it, with 16 input regions
and four output regions of 1 GiB each, reproduced every reference byte
address. This is CPU arithmetic only. No storage or residency is provided.

In Z, anv_CreateBuffer in src/intel/vulkan_hasvk/anv_device.c rejects a
buffer larger than the graphics address space. The arena size option
does not change that check. The SSBO path in anv_nir.h can use a 64-bit
base and still use a 32-bit offset. To make a split implementation work,
the compiler would need to preserve the high bits before the shift and
select a matching resident region. The allocator would also need to back
the host-visible ranges and keep writes and reads coherent across changes
of residency. The model does not provide either change.

## What would make the original workload viable

The [pinned source](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/modules/vulkan/ray_query/vktRayQueryOpacityMicromapTests.cpp#L1015-L1040)
requires the entire host vector and input buffer. Its [two descriptors](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/modules/vulkan/ray_query/vktRayQueryOpacityMicromapTests.cpp#L1164-L1176)
use whole ranges. The [runner fraction option](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/framework/common/tcuCommandLine.cpp#L1680-L1700)
selects groups of tests. It cannot divide a single allocation or dispatch.

An unchanged run would need a 64-bit process, enough host and device
backing for the 24 GiB of host vector payload and 20 GiB of buffer payload,
and a driver and application configuration permitting all of the following.

* A 16 GiB [buffer](https://docs.vulkan.org/refpages/latest/refpages/source/VkBufferCreateInfo.html)
  and host-visible memory for the map, input and output.
* Legal [storage descriptor ranges](https://docs.vulkan.org/refpages/latest/refpages/source/VkWriteDescriptorSet.html)
  for both buffers. Z reports a 1 GiB range and lacks shader64BitIndexing.
* [Indexing](https://docs.vulkan.org/spec/latest/appendices/spirvenv.html)
  that preserves all high bits. The original shader and pipeline do not
  request 64-bit indexing. The observed 32-bit code cannot cover the input.

No supported way was found to meet these requirements on this device.
Keep the [batched run](../iris70/README.md) separate. Vulkan's
[required limits](https://docs.vulkan.org/spec/latest/chapters/limits.html)
give a minimum of 3 for the four-state EXT subdivision property. This
particular level is above the regular profile's advertised range. The
targeted combined tally remains 91 of 92 across profiles on each ABI.
Full conformance is deferred.

## Repeatable checks

Use the private lab71 and lab72 evidence directories. The manifest pins source copies, probes, shaders and run records. Do not stage the generated binaries or QPAs.
From a shell with HERE pointing to this source directory, LAB71 and LAB72
pointing to the respective data directories, run

```sh
(cd "$LAB71" && shasum --quiet -a 256 -c "$HERE/../iris71/RESULTS.sha256")
(cd "$LAB72" && shasum --quiet -a 256 -c "$HERE/RESULTS.sha256")
for f in assemble.cpp pipeline.cpp trace.cpp trace.json offsets.rs
do
  cmp "$HERE/$f" "$LAB72/$f" || exit 1
done
rustc --edition=2021 -D warnings --test "$HERE/offsets.rs" -o "$LAB72/offset-test"
"$LAB72/offset-test"
rustc --edition=2021 -D warnings -O "$HERE/offsets.rs" -o "$LAB72/offsets"
"$LAB72/offsets" > "$LAB72/repeat-model.log"
cmp "$LAB72/model.log" "$LAB72/repeat-model.log"
rustc --edition=2021 -D warnings --test "$HERE/check.rs" -o "$LAB72/tests"
"$LAB72/tests"
rustc --edition=2021 -D warnings -O "$HERE/check.rs" -o "$LAB72/check"
"$LAB72/check" "$LAB72" "$LAB71"
```

The checks require the original case ID, executable and driver identities,
device, exact allocation and submission sequence, SPIR-V listings, failure
statuses and both Project 4 frame checks. A successful audit preserves
the failed and unsupported outcomes. Recheck the saved records instead
of routinely issuing invalid oversized buffer requests.

For a new isolated build use GCC 14 C++17, the pinned Mesa include directory
and the target Vulkan loader. Build trace.cpp with -shared -fPIC
-fvisibility=hidden -fvisibility-inlines-hidden -pthread -Wl,-z,defs.
Place trace.so beside [trace.json](trace.json) in a separate directory per
ABI. Use VK_LAYER_PATH and VK_INSTANCE_LAYERS=VK_LAYER_COMMAND_buffer_trace
only for the traced process. Never install the layer globally.

Link assemble.cpp against the static libSPIRV-Tools.a from the pinned
x86-64 CTS build and use the headers from its source tree. Pass the
original QPA and a new SPIR-V filename as arguments for each level.
Link pipeline.cpp with -lvulkan and give it the three new filenames
in level order. Use the Z settings from [Iris69](../iris69/README.md).
Keep the GPU lock, power, thermal, disk and memory checks from Iris71.
Set INTEL_DEBUG=cs and MESA_SHADER_CACHE_DISABLE=true for the isolated
compiler probe. It does not require the extended subdivision flag.
The M5 offline comparison uses the same probes and the x86-64 Z library
under QEMU with Mesa intel_stub_gpu configured for device 0a2e. It must
never be loaded for a physical test.
