# Host import retry and transfer profile

These test changes leave the driver, sealed physical client and operator
inputs unchanged. Apply retry.patch to **copies** of the two [remap test
sources](../README.md) and use the same build procedure. Only the import
fixture links the ioctl wrapper. The test supplies the device, physical
device, instance and empty callback lists for Mesa error reporting.
For an attempted GEM mapping of a simulated USERPTR object, the wrapper
checks the handle and returns EINVAL. Require one failed remap per lost
pointer. Require ARM64 cache operations in this test.

On the isolated M5 ARM64 guest, the original c3d19423 lost eight
addresses and returned VK_ERROR_MEMORY_MAP_FAILED on eight retries.
With e7bd8399 all 96 mappings, 96 flush and invalidate pairs and 557,056
bytes matched. There were 56 rejected imports per run. The full sequence
repeated across original, corrected, restored and corrected builds. All
16 map ioctl failure messages came from the two original-driver controls.
This models the failure response. Real kernel import and coherency are open.

For the separate profile check, copy [device.cpp](../../host/device.cpp),
[host_gate.cpp](../../../vk/host_gate.cpp) and [masks.cpp](../../../vk/masks.cpp)
with the original client's headers into a private directory with profile.hpp.
Apply profile.patch and masks.patch there. Compile profile.cpp with C++17
and the pinned 1.4.309 headers. Run the modified mask test as in the parent
comparison. The reviewed 4 KiB shape requires 65,792 bytes, 256-byte
alignment, masks 4 and 5, and a 69,632-byte page-rounded import.
These are fixture expectations only. All three positive cases, 329
rejections and 16,352 mask rows passed. In the shim the host extension
remained hidden. The twice-built private client bd7e155c refused to run
without the device, returning 64. It is outside the selected payload.

M5 retained 163 verified records in
`~/Developer/command-build/command-os/work/binary1219.pHGnNBwD/remap48.receipts`,
SHA-256 `e00f6572b9c887dbb0bd073737dff2330c7481ac6a12aaaa7887962e8babcaf4`.
Earlier attempts retain the capacity stops, the missing loader search path
and a crash in the incomplete synthetic error path. The final remap8 run
used the pinned loader directory and initialized the test object hierarchy.
It passed and reversed cleanly. No physical allocation or submission occurred.
