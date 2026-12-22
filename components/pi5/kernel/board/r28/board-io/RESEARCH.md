# Pi 5 driver research and test plan

For each board change, compare an upstream implementation with the exact
Command tree, config and compiled device trees. Check the effective hardware
and firmware before applying a policy. Keep the control, the individual
change and the combined build distinguishable. Record a failed comparison
even if a later revision fixes it.

## Board inventory on the M5

Inspected the private Command 7.4-rc6 r28 source and both build artifacts
from /build/out-r28/arch/arm64/boot/dts/broadcom. This says nothing about
runtime firmware overlays. Recheck the live DT only via the Pi operator.

| File | SHA-256 |
| --- | --- |
| bcm2712-rpi-5-b.dtb | `06e818382f6996ba3a83da5f7e482506471ee565e60f52e17b7368daa11feb29` |
| bcm2712-d-rpi-5-b.dtb | `54b537ebdcae9b53914072824ed39beab52c4a78031f08d45c429f0c516d7521` |

Both DTBs have two DWC3 controllers, an RP1 GEM, two Broadcom SDHCI
nodes and an eight-channel AXI DMA controller. To inspect the two
compiled inputs without booting them, use fdtget on /__symbols__ with
rp1_dma, rp1_usb0, rp1_usb1, rp1_eth, sdio1 and sdio2. Query compatible,
status and snps,axi-max-burst-len on the resolved nodes.

## Ideas checked against the board

| Area | Source and decision | Discriminating check |
| --- | --- | --- |
| SD and NVMe | The [Broadcom driver](https://github.com/torvalds/linux/blob/v7.4-rc6/drivers/mmc/host/sdhci-brcmstb.c) requires supports-cqe. CQHCI is compiled in. Neither saved base DTB provides the property on either SD node. Check card, firmware and actual queue capability before proposing CQE. [NVMe APST](https://github.com/torvalds/linux/blob/v7.4-rc6/drivers/nvme/host/core.c) has controller-specific latency constraints. | Test the divider independently. Use checksummed disposable file reads at depths 1, 4 and 16. Measure first read after idle, power and recovery counters. Leave the PCIe link and drive policy unchanged. |
| Ethernet TX | [Intel igb](https://github.com/torvalds/linux/blob/v7.4-rc6/drivers/net/ethernet/intel/igb/igb.h) uses a compile-time descriptor limit. [Intel ice](https://github.com/torvalds/linux/blob/v7.4-rc6/drivers/net/ethernet/intel/ice/ice_txrx.c) estimates split counts with multiplication. On GEM preserve exact ceil division for 0x3fc0 and the native fallback for other limits. | Exercise split boundaries, empty heads, zero fragments, software FCS and offload. Check ring stops, throughput, CPU per packet and drops under bidirectional load. |
| Ethernet RX | [NXP FEC](https://github.com/torvalds/linux/blob/v7.4-rc6/drivers/net/ethernet/freescale/fec_main.c) and [page_pool](https://docs.kernel.org/networking/page_pool.html) recycle DMA-mapped buffers per RX queue. Command MACB still calls netdev_alloc_skb and dma_map_single during refill. BQL is already present. | A separate conversion needs ownership through NAPI, full sync and ring teardown. Require MTU changes, suspend and packets held by userspace across teardown before enabling. |
| Wi-Fi and Bluetooth | [Broadcom SDIO](https://github.com/torvalds/linux/blob/v7.4-rc6/drivers/net/wireless/broadcom/brcm80211/brcmfmac/sdio.c) negotiates aggregation with firmware. The Command build has this module. | Verify accepted aggregation, retries, RTT and Bluetooth audio under traffic. Retain watchdog recovery and firmware settings. |
| USB | [Linux xHCI](https://github.com/torvalds/linux/blob/v7.4-rc6/drivers/usb/host/xhci.h) has a five-bit TD size. Saturate only when its lower bound reaches 31. Command xhci-plat.c defaults to 40000 ns moderation before property lookup. Both RP1 controllers have burst quirks. | Evaluate USB storage alone and with HID/audio on the same and separate controllers. Compare service jitter and XRUNs as well as bytes per second. Keep moderation unchanged. |
| Memory | [libdivide](https://github.com/ridiculousfish/libdivide) separates divider setup from repeated use. Use a narrow proof for zsmalloc. Command enables zram and access tracking but disables multi-compressor mode, writeback and multigenerational LRU. | Exercise all supported class occupancies. Track PSI, major faults and swap under load. [Idle recompression](https://docs.kernel.org/admin-guide/blockdev/zram.html) requires a separate compatible kernel. |
| Display and CMA | Account for [VC4 scanout](https://github.com/torvalds/linux/blob/v7.4-rc6/drivers/gpu/drm/vc4/vc4_drv.c) separately from [V3D shmem](https://github.com/torvalds/linux/blob/v7.4-rc6/drivers/gpu/drm/v3d/v3d_bo.c). The Command kernel has [CMA events](https://github.com/torvalds/linux/blob/v7.4-rc6/include/trace/events/cma.h) for start, busy retry and finish. | Match distinct exported buffers to flips and fence retirement. Compare delayed releases. Never reuse an in-flight buffer. Preserve both current and minimum free CMA and the independent failure gate. |
| CPU and I/O scheduling | [Android task profiles](https://source.android.com/docs/core/perf/cgroups) scope changes to selected workloads. The Command configuration has uclamp, schedutil and sched_ext. It defaults to the performance governor and disables BLK_CGROUP_IOLATENCY and BLK_WBT. | Compare PELT arithmetic first. Check live governor and effective affinity before a scoped policy trial. Measure p99 frame and wake latency under concurrent I/O. Never assume a frequency effect from uclamp. |
| Thermal | [PWM fan](https://docs.kernel.org/hwmon/pwm-fan.html) distinguishes duty from RPM. The existing fan controller remains authoritative. | Record tachometer where available, temperatures, clocks and throttle state. Prove restoration on normal completion and injected failures offline. |
| DMA, SPI and audio | [Raspberry Pi DMA](https://github.com/raspberrypi/linux/blob/rpi-6.18.y/drivers/dma/dw-axi-dmac/dw-axi-dmac-platform.c) supports per-channel limits. Both r28 DTBs specify 8,8,4,4,4,4,4,4. The Command driver already reads the array and encodes channel value minus one in ARLEN and AWLEN at both sites. No scalar conversion needed. | Keep FIFO bursts separate from AXI limits. Inspect the bound audio provider first. Compare concurrent SPI and audio, period jitter and underruns at 48 and 96 kHz where supported. |
| ISP and camera | [PiSP CFE](https://docs.kernel.org/next/admin-guide/media/raspberrypi-rp1-cfe.html) and [libpisp](https://github.com/raspberrypi/libpisp/blob/main/src/examples/convert.cpp) suggest using a hardware preview stream alongside full-resolution output. Both CFE and PiSP back end are modules here. | Compare the same sensor mode with matched stride, colour conversion, buffer releases and timestamps. Preserve original capture quality. |
| Vulkan and GL | [Arm's subpass sample](https://docs.vulkan.org/samples/latest/samples/performance/subpasses/README.html) motivates measuring local attachment traffic. [Mesa u_trace](https://docs.mesa3d.org/u_trace.html) supports V3DV. Preserve the distinction between shared and separate DRM identities. | Compare exact pixels, tile loads and stores, cold and warm runs. Cross-check all reset counters, fences and fdinfo. Retain dynamic descriptor, relink and stencil cases separately. |
| OpenCL | [Rusticl](https://docs.mesa3d.org/rusticl.html) compiler components need matching versions. Use the [Khronos suite](https://github.com/KhronosGroup/OpenCL-CTS/tree/main/test_conformance) for targeted event and profiling coverage. | Verify callback order, two queues, immediate releases and guarded output. Defer full suites until the corresponding port is ready. |

## Cross-subsystem measurements

Build window.rs and its --test variant with rustc --edition=2021 -Dwarnings.
The standalone process reads [Linux pressure totals](https://docs.kernel.org/accounting/psi.html),
[whole-device statistics](https://docs.kernel.org/admin-guide/iostats.html),
[interface counters](https://docs.kernel.org/networking/statistics.html),
major faults and free CMA. Give the operator-selected disk and interface
names as arguments. Capture two lines at least one second apart and pass
them to window --delta on stdin. Discard mismatched boots or devices and
counter regressions. Keep raw IDs private. These are host-level deltas,
including background activity. Record workload-specific correctness,
latency and throughput separately. A pair cannot capture transient
pressure or replace continuous health monitoring.

## Source use

These are mechanism comparisons. No third-party implementation was vendored.
Retain the original Linux files' SPDX terms for kernel patches. Board test
code is GPL-2.0. [libdivide](https://github.com/ridiculousfish/libdivide/blob/master/LICENSE.txt)
offers zlib or Boost, Mesa is [predominantly MIT](https://docs.mesa3d.org/license.html),
the Khronos examples and OpenCL CTS use Apache-2.0, and the libpisp
example carries BSD-2-Clause. Recheck individual files before reuse.
