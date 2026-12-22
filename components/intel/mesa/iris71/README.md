# Unmodified Iris 5100 opacity query

The level-15 target is still unresolved. The unmodified runner records
`NotSupported` with the regular Z profile. Exposing level 15 alone gets
as far as `vkCreateBuffer` and returns `VK_ERROR_OUT_OF_DEVICE_MEMORY`.
It never submits the ray dispatch. The [separate batched experiment](../iris70/README.md)
is excluded from these results.

## What the test asks for

The exact [target ID](../iris69/tests/sweep-skips.txt) is the EXT compute
query with force-opaque, disabled instance micromap and force-two-state
ray flags. The pinned runner is Vulkan CTS 1.4.7.1, revision
`0d18b347943e5e843529a05c95220e27fe30c538`. Its [origin vector and buffer](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/modules/vulkan/ray_query/vktRayQueryOpacityMicromapTests.cpp#L1015-L1040)
use one 16-byte vector for each of 4^15 rays. Its [output buffer](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/modules/vulkan/ray_query/vktRayQueryOpacityMicromapTests.cpp#L1124-L1137)
and each of its two result vectors use a 4-byte word per ray.
The nominal payload is 20 GiB of Vulkan buffers and 24 GiB in CPU
vectors before geometry, micromap storage or allocator overhead.

| Level | Rays | Origin buffer | Output buffer | Largest buffer within the 1 GiB limit |
| ---: | ---: | ---: | ---: | --- |
| 12 | 16,777,216 | 256 MiB | 64 MiB | Yes |
| 13 | 67,108,864 | 1 GiB | 256 MiB | Yes |
| 14 | 268,435,456 | 4 GiB | 1 GiB | No |
| 15 | 1,073,741,824 | 16 GiB | 4 GiB | No |

The test passes [both complete ranges](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/modules/vulkan/ray_query/vktRayQueryOpacityMicromapTests.cpp#L1164-L1176)
to storage descriptors. The [compute pipeline](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/modules/vulkan/ray_query/vktRayQueryOpacityMicromapTests.cpp#L1270-L1287)
uses zero flags without an indexing opt-in. Vulkan limits the [buffer size](https://docs.vulkan.org/refpages/latest/refpages/source/VkBufferCreateInfo.html)
and the [storage descriptor range](https://docs.vulkan.org/refpages/latest/refpages/source/VkWriteDescriptorSet.html)
independently. [64-bit indexing](https://docs.vulkan.org/features/latest/features/proposals/VK_EXT_shader_64bit_indexing.html)
also requires the shader or pipeline to request it for these accesses.
Integer arithmetic support alone cannot provide it. A larger arena, extra
swap, shader optimization or a remote build host cannot fix those requests.

On i686 the multiplication occurs before the cast to `VkDeviceSize`.
The two sizes wrap to zero. The runtime also rejects the 1,073,741,824
element reservations with `std::length_error`. The vector maxima are
134,217,727 origins and 536,870,911 result words. Both checks are
independent of the Vulkan driver. A 64-bit process removes that specific
ABI limit. It still cannot create the requested buffers on Z.

I checked the [main branch snapshot](https://github.com/KhronosGroup/VK-GL-CTS/blob/6343a79c01cdd888ac292a9288dc8daaa1dac210/external/vulkancts/modules/vulkan/ray_query/vktRayQueryOpacityMicromapTests.cpp#L1016-L1040)
and the nine Vulkan 1.4 release branches from 1.4.0 through
[1.4.8](https://github.com/KhronosGroup/VK-GL-CTS/blob/32f64956879de6a683f75805f578c10a44455839/external/vulkancts/modules/vulkan/ray_query/vktRayQueryOpacityMicromapTests.cpp#L1016-L1040).
All ten versions still size both buffers from the full ray count.
Only the pinned test executable was run.

## Physical records, December 20, 2026

| Unchanged executable and workload | x86-64 | i686 |
| --- | --- | --- |
| Level 15, normal Z limit 12, 768 MiB arena | NotSupported | NotSupported in [Iris70](../iris70/README.md) |
| Level 15, exposed limit 15, 1,024 MiB arena | ResourceError | Host arithmetic probe only |
| Level 15, exposed limit 15, 1,360 MiB arena | ResourceError | Host arithmetic probe only |
| Level 14, exposed limit 15, 1,360 MiB arena | ResourceError | Not run |
| Level 13, same flags, 1,360 MiB arena | Pass | Pass |
| Level 13, target again plus two-state and four-state controls | 3/3 passed | 3/3 passed |
| Project 4 linked shader after the tests | 200 frames passed | 200 frames passed |

The original runner and Z library hashes match [Iris70's original binaries](../iris70/check.rs).
The first two x86-64 runs had a 6 GiB process address limit. The 1,360 MiB
runs used an isolated 3,328 MiB memory cgroup with swap disabled for that
scope. The repeat level-15 attempt had no extra address-space restriction.
Both recorded the same buffer creation error. Level 13 used a 1 GiB
origin range and the shader loop covered all 67,108,864 rays in one dispatch.
This is a different case from level 15. No change to the 91/92 total.

The physical probes reported a 1 GiB maximum buffer and storage range,
2 GiB maximum allocation and 1.5 GiB heap on each ABI at both settings.
The 64-bit integer feature was present. The 64-bit indexing feature and
extension were absent. In the Z source, HasVK's `anv_CreateBuffer` rejects
sizes above the GTT before creating the Vulkan buffer. The recorded
error is at buffer creation. The size is derived from the source and
shader loop. The log does not report the byte argument itself.

The [probe](limits.cpp) uses the CTS header and target C++ library.
Only reservations known to exceed the standard library maximum are
attempted. The M5's Linux guest used the CTS compiler flags for the two
targets, Mesa's Vulkan headers and `-ldl`. Its QEMU host-only output
matched the hardware probe prefix on both ABIs. The initial `narrow-64`
probe exited before the GPU workload monitor could sample it. Its
status 5 is preserved. The four property-only runs used loader diagnostics
and did not claim GPU execution. Independent ray and Project 4 tests
required the i915 activity record. Peak package temperature was 75 °C.
No thermal stop occurred. The OOM kill counter stayed at 35. The current
Iris68 E installation still passed its 17 checks. No driver was promoted.

## Reproduction and verification

Use a new process per profile and a private copy of the Z launcher.
For the passing level-13 checks use the [Z settings](../iris69/README.md#sphere-traversal-and-deeper-maps-on-z)
with `HASVK_STREAM_MAPS=1 HASVK_HSW_ARENA_MIB=1360` and the level-13
lists only. The opt-in flag exposes levels above the valid single-buffer
range. Leave it disabled in the desktop profile. Keep the existing GPU lock,
AC, cooling, disk and memory checks. The expanded budget required at least
3,950,000 KiB of available memory before startup. Skip invalid oversized
requests in routine regression runs. Rechecking the saved records suffices.

With `HERE` set to this directory and `LAB` to the private lab71 directory,
verify the [82 recorded files](RESULTS.sha256) and compare the unmodified
outcomes. A successful verifier run means the recorded failures were
accounted for. It does not convert them to passes.

```sh
cd "$LAB"
shasum -a 256 --quiet -c "$HERE/RESULTS.sha256"
cmp "$HERE/limits.cpp" limits.cpp
rustc --edition=2021 --test "$HERE/check.rs" -o "$LAB/tests"
./tests
rustc --edition=2021 -O "$HERE/check.rs" -o "$LAB/check"
./check .
```

The [upstream snapshots](upstream.refs) identify the commits inspected.
A future revision would need to avoid these single-range allocations
and the 32-bit vector limit while retaining all comparisons. Retest any
such revision as an independent result. Full conformance is deferred.
