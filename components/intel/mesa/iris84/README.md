# Iris84 · Memory pressure and 32-bit host addressing

This work uses the same HasVK binaries as [Iris83](../iris83/README.md).
The physical tests run on Linux HSW14 on the Iris 5100. Leave installed
drivers, services, boot settings and shared selectors untouched.

**The 64-bit synchronization stall was removed in two targeted runs.
The 32-bit GPU workload remains incomplete.** No driver was promoted.
All physical runs here used native Linux executables.

## Physical results

Both Project 4 controls passed 200 frames with pixel hash
`a3c2b1aa51212b25`. The reference comparison accepted 240 fused
multiply-add rounding differences on x86-64 and zero on i686, matching
the respective Iris83 controls.

The only configuration change between these x86-64 runs was the per-device
arena size. All used the private 039434ef73fc driver with unchanged
Vulkan CTS 1.4.7.1 under the same 2,100 MiB memory.high setting.

| Arena | Cases passed | Timeline image test | All 24 | Peak charged bytes | memory.high events |
| --- | --- | --- | --- | --- | --- |
| 832 MiB | 24/24 | 0.410639 s | 4.79 s | 2,001,362,944 | 0 |
| 1,024 MiB | 24/24 | 12.086917 s | 16.67 s | 2,405,707,776 | 340 |
| 832 MiB | 24/24 | 0.306891 s | 4.39 s | 2,001,354,752 | 0 |

The slow run crossed the memory threshold during the timeline case.
The 832 MiB setting kept the working set below that threshold. The
comparison reached 57 °C at most and recorded no OOM events. Both
832 MiB timings still exceeded the earlier Joint V observation of
0.233276 s. The earlier run used a separate session of tests, so avoid
inferring a general speed ranking.

In that earlier comparison the stock HasVK driver at
`/opt/command-os/graphics/lib/libvulkan_intel_hasvk.so` passed 13
cases. Eleven reported NotSupported, including four ray tracing cases,
three pipeline library cases, and one each for maintenance8, clustered
subgroups, timeline signal order and vertex-stage storage writes.
Joint V and Iris83 each passed all 24. This is selected coverage only.

### 32-bit limits and test interruptions

1. Two CTS cases passed. The launcher selected the executable folder
   as the archive, so case three aborted with ResourceError opening
   `atomic_barrier_sum_small.amber`. The remaining 21 did not run.
2. In the separate slot the independent host mapped the last bytes of
   both the 16 GiB and 4 GiB buffers. The seat or animation guard stopped
   the upload after 14.55 seconds, before dispatch. GPU active samples
   were zero. The 58 °C peak, zero OOMs and 7,105 memory.high events
   belong to this attempt. The volume exited cleanly. The corrected
   32-bit CTS comparison never started.
3. On the M5, the same i686 executable opened both Amber files from the
   pinned archive. The first loader attempts lacked a libXau dependency.
   With the private dependencies restored, all three compute shaders
   compiled. All three output checks failed under the no-op DRM shim.
   The first retained the initial value 123 where 10 was expected.
4. The same i686 executable and archive then ran on the M5 Linux
   builder under QEMU with a private Mesa Lavapipe 25.0.7 software
   driver and LLVM 19.1.7. All three compute checks passed. The full
   selected list completed with 20 passes and no archive errors.
   The two opacity micromap cases and timeline image case reported
   NotSupported. The sparse empty acceleration structure ray query
   failed its image comparison by four in the red channel. These CPU
   results are separate from both Intel architectures on hardware.

Keep the original 32-bit level 15 test, the independent bounded host
and this 24-case subset separate. The subset goes up to level 12 in
the ray query case.

## Two distinct addressing constraints

The pinned [Khronos source](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/modules/vulkan/ray_query/vktRayQueryOpacityMicromapTests.cpp#L1015-L1135)
multiplies sizes in the host type before converting to VkDeviceSize. For
1,073,741,824 rays the i686 expressions wrap to zero for both 16 GiB
and 4 GiB. The original host also reserves contiguous vectors larger
than its address space. No Mesa change can recover those lost bits or
make the original pointers valid. Keep that executable unchanged.

[windows.hpp](windows.hpp) computes counts, products and byte offsets
in 64 bits, rejects overflow before mapping and bounds host views to
16 MiB. [streamed.patch](streamed.patch) applies to the independent
Iris83 standard client. It uses the original level 15 SPIR-V, forced
opaque instance and disabled micromap, and submits one compute dispatch.
It generates origins directly into the input, fills every output with
a sentinel and checks every returned value against the forced opaque
result. It uses no C++ heap interposition. The layer still needs the
temporary compressed volume for the large GPU resources. A standalone
client is excluded from CTS totals. This experiment does not increase
the advertised descriptor limits or establish active map decoding.

## Controls

Build the unmodified Iris83 standard.cpp and 84 °C watch1024.cpp first.
In separate scratch space with HERE pointing at this directory and
INCLUDE at the pinned Mesa include directory, repeat for each Intel ABI.

```sh
patch -s -o streamed.cpp standard.cpp < "$HERE/streamed.patch"
patch -s -o watch84.cpp watch1024.cpp < "$HERE/pressure.patch"
c++ -std=c++17 -O2 -D_FILE_OFFSET_BITS=64 -ffp-contract=off -I"$INCLUDE" -I"$HERE" streamed.cpp -lvulkan -o streamed
c++ -std=c++17 -O2 -Wall -Wextra -Werror -I"$HERE" "$HERE/windows_test.cpp" -o unit
./unit
```

Build watch84.cpp separately for x86-64 with C++20 and run its self-test.
On the M5 Linux builder, both Intel clients ran under QEMU with the
Iris83 adapter and the no-op DRM shim. The mapping mode checked both
high endpoints. The sparse mode tagged both edges of every window
before reading back any tags. All 2,560 markers survived remapping
on each ABI. The shim performs no rendering.

## Synchronization experiment

The [signal-order test](https://github.com/KhronosGroup/VK-GL-CTS/blob/0d18b347943e5e843529a05c95220e27fe30c538/external/vulkancts/modules/vulkan/synchronization/vktSynchronizationSignalOrderTests.cpp#L110-L230)
creates an additional logical device and requests all available queues.
HasVK creates a separate device-address arena for each qualifying
device. Two 1,024 MiB arenas leave only 52 MiB under a 2,100 MiB memory
high threshold for other charged pages. Inspect the actual scope
counters to distinguish memory stalls from reservation size.

Use the same [24 CTS case names](../iris83/matched/cases.txt), pinned
driver, CPU affinity, utilization clamp, cold scratch and disabled
shader cache. Compare two 832 MiB passes around a 1,024 MiB control.
Collect raw case durations, driver identity, i915 activity, memory
pressure, actual CPU time and temperature. No semaphore wait or barrier
is removed. Run Project 4 and the separate 32-bit host under the shared
hardware guards. Exclude failed or incomplete records.

## Reusing the measured configuration

[profile.rs](profile.rs) packages the measured per-process settings.
The physical trial set these environment variables directly. The
launcher itself has local tests only. It inherits the private Iris83
driver selection and feature flags. Keep the existing monitor and
hardware guards around the child. No global configuration is written.

* `short /absolute/program [args...]` uses 832 MiB, clears stream maps
  and refuses the paging layer.
* `large /absolute/program [args...]` keeps 1,024 MiB and stream maps.
  The caller supplies the large-workload layer, private mount and ICD.
* `cts32 /absolute/iris16` uses the i686 binary from
  `iris29/compare32` and the archive from `iris20/official32`.
  `cts64` uses `iris20/official64` for both paths. Both check the
  two Amber files against the official 64-bit archive and require a
  fresh directory with the exact matched case list as `list.txt`.

## Offline storage checks

The M5 ran [roundtrip.cpp](roundtrip.cpp) under QEMU i386. The host
wrote the 16 GiB origin set and a varying 4 GiB data pattern before
reading and comparing every record. Both directions transferred
21,474,836,480 bytes. Peak encoded storage was 154,887,616 bytes.
The pattern checks data preservation only.

[routing_test.patch](routing_test.patch) builds a separate unit test
from the adapter harness. It reads the unchanged 15.spv and exercises
the terminal adapter with a simulated queue. The actual window planner
routes 2,048 markers through 1,024 slices on each Intel ABI. An injected
writeback error prevents submission. Failure at the last slice leaves
the application fence unsignaled. Success signals after writeback. No
ray intersection or shader execution occurs in this control.

[drain.patch](drain.patch) is experimental and disabled by default.
For a verified private volume, `IRIS84_DRAIN_VIEWS=1` synchronizes the
view, unmaps it and advises Linux that clean pages may be reclaimed.
A synchronization error blocks subsequent mapping, transfer and dispatch.
Cache advice is best effort. On M5 Linux, [drain_test.cpp](drain_test.cpp)
used an unlinked sparse file and forced the policy for that file only.
On each Intel ABI the control retained 32,768 pages and the new path
retained zero. Each preserved all 128 MiB at the high end of a 16 GiB
file and a separate unaligned 37-byte update. The compressed FUSE
mount can behave differently. Measure pressure and elapsed time on
that mount before considering promotion.

Build in scratch with the Iris83 headers, `origins.hpp`, `15.spv`
and `states.spv` from its reproduction instructions. Use the respective
Intel toolchain for each ABI and set V to the exported HasVK headers.

```sh
flags="-std=c++17 -O2 -ffp-contract=off -D_FILE_OFFSET_BITS=64"
cp "$HERE/../iris83/adapter_test.cpp" .
patch -s -o layer.cpp "$HERE/../iris83/layer.cpp" < "$HERE/drain.patch"
patch -s -o routing_test.cpp adapter_test.cpp < "$HERE/routing_test.patch"
c++ $flags -I. -I"$HERE/../iris83" -I"$V" -I"$INCLUDE" "$HERE/drain_test.cpp" -ldl -o drain-test
c++ $flags -I. -I"$HERE/../iris83" -I"$V" -I"$INCLUDE" adapter_test.cpp -ldl -o adapter-test
c++ $flags -I. -I"$HERE/../iris83" -I"$V" -I"$INCLUDE" routing_test.cpp -ldl -o routing-test
c++ $flags -I. -I"$HERE/../iris83" "$HERE/roundtrip.cpp" -lzstd -o roundtrip
IRIS84_DRAIN_VIEWS=1 ./drain-test
./adapter-test
./routing-test
./roundtrip
```

## Audit

Use the private lab84 evidence directory with the adjacent lab83
receipts. Audit mode checks the recorded partial results. Strict mode
exits 2 while either physical job is incomplete. Preserve both original
errors and keep full conformance deferred.

```sh
rustc --edition 2021 -D warnings "$HERE/profile.rs" -o profile
rustc --edition 2021 -D warnings --test "$HERE/profile.rs" -o profile-tests
rustc --edition 2021 -D warnings "$HERE/check.rs" -o verify
rustc --edition 2021 -D warnings --test "$HERE/check.rs" -o tests
./profile-tests
./tests
shasum -a 256 -c "$HERE/RESULTS.sha256"
./verify . --audit
./verify .
```
