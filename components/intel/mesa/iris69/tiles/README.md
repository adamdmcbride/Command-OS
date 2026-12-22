# Independent level-15 check

This is a bounded-memory experiment on the Iris 5100, separate from the
unmodified VK-GL-CTS case. Its result never enters the original CTS count.

The [CTS helper](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/framework/vulkan/vkRayTracingUtil.hpp#L1079-L1082)
defines 4^level subtriangles. At level 15 the
[CTS implementation](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/modules/vulkan/ray_query/vktRayQueryOpacityMicromapTests.cpp#L1015-L1036)
allocates a 16 GiB origin buffer, a 4 GiB output buffer and host vectors.
Both storage buffers use the full range. The measured limit here is
1 GiB. The 32-bit executable also cannot represent the origin allocation
in a single host address range. Do not raise limits or run the original
level-15 CTS allocation under the experimental switch.

## Workload

[tiles.cpp](tiles.cpp) builds one four-state micromap on the GPU and
attaches it to a triangle. The top-level structure contains two instances
with separate masks. The main instance forces opacity and disables the
micromap, matching the requested flags. All rays request two-state
classification. The second instance enables the map as a control.
The byte pattern 0xe4 cycles through all four states. This differs from
the CTS random map. The visibility test sends a tile outside the triangle,
then checks the response to the enabled map. Both controls run before
the main loop.

[tiles.comp](tiles.comp) computes each centroid from the global index.
Folding a square across its diagonal covers both triangle orientations.
This changes traversal order and avoids a stored origin array. Each tile
uses 1,048,576 queries and a 4 MiB result buffer. The CPU checks every
returned index and mode before the next dispatch. The tile number is
part of each result, so stale data fails verification. At level 15 the
1024 consecutive tiles cover 1,073,741,824 subtriangles. No sampling
or extrapolation is used. The two controls are outside that total.

## Reproduction

Build the C++17 program for the target ABI with the Mesa Vulkan headers
and a matching Vulkan loader. The M5 guest cross-compiled for x86_64
and i686. Generate the shader once.

```sh
glslangValidator --target-env vulkan1.2 -V tiles.comp -o tiles.spv
spirv-val --target-env vulkan1.2 tiles.spv
"$CXX" -std=c++17 -O2 -I"$MESA/include" tiles.cpp -L"$LOADER" -lvulkan -o tiles
```

Use a private process on AC power with the Z driver selected and the
hardware guard active. Use a fresh isolated shader cache. Keep the
switches below scoped to this program. The working directory must
contain tiles.spv. Run the small positive and negative controls first.
The level-15 run is memory-intensive and requires more than 3 GiB
available at launch.

```sh
(
    export HASVK_HSW_ARENA_MIB=768 HASVK_STREAM_MAPS=1 HASVK_SWEEP=1
    export HASVK_RT_PIPELINE=1 HASVK_HOST_AS=1 HASVK_OPACITY_MAPS=1
    export HASVK_ADDRESS_COMMANDS=1 HASVK_CONTIGUOUS_BINDS=1
    ./tiles 10 0 1 && ./tiles 15 0 1024
)
```

The [Rust verifier](check.rs) checks the guard output, selected driver,
architectures, controls, elapsed GPU time and ordered progress every
64 tiles. It rejects missing tiles, mixed drivers and unexpected control
outcomes. See the [parent audit](../README.md) for the private receipts.
