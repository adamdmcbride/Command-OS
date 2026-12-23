# Command Mesa benchmark suite

This private Rust CLI compares two pinned Vulkan drivers on one machine. The first physical target is Raspberry Pi 5 running Command OS. Each process gets one manifest, a new home and cache directory, and the same client, loader, assets, scenario and arguments. The CLI never exchanges the system graphics links. Only use audited local clients in a network-isolated host or namespace. The runner does not provide a network sandbox by itself.

## Build and analyze

```sh
cargo test --locked --offline
cargo build --locked --offline
target/debug/command-mesa-bench catalog
target/debug/command-mesa-bench check examples/pi/plan.json
target/debug/command-mesa-bench run examples/pi/plan.json runs/new-id
target/debug/command-mesa-bench report runs/new-id/receipt.json
target/debug/command-mesa-bench audit-pi receipt.json log/out
target/debug/command-mesa-bench cases smoke4.txt smoke.qpa
```

Builds require the pinned dependencies in the local Cargo cache. Run `check` and `run` inside the matching device namespace. The examples preserve a historical boardup2 driver comparison. They contain no private binaries. For the stock versus Command OS comparison, use the separate platform procedure below and verify the current boot and driver hashes. The output parent must exist and the final directory must be new. Every attempt writes stdout, stderr and available module records. The JSON receipt is checkpointed after each client. A stopped run stays incomplete and unranked. `report` reads one or more trusted receipts. Verify their hashes and operator logs before sharing scores. `audit-pi` independently recomputes the six raw timing pairs for every invocation, compares the exact compute job delta, and checks cleanup and driver observations. The archived transport logs and full receipts stay private.

## Physical Pi recipe

The coordinator runs each plan unprivileged inside an isolated, offline view. Check the boot, hardware, exclusive locks, inactivity, storage, memory, alarms and kernel log before access. Monitor cooling, memory and faults during the run. Confirm that the fan returns to automatic control, temporary files are gone and both locks closed before releasing the board. Neither old SSH request bodies nor saved boot IDs are reusable deployment instructions.

* Bind the selected libraries read-only at the two paths in [the example plan](examples/pi/plan.json). Put both [original](examples/pi/original.json) and [modified](examples/pi/modified.json) manifests directly under `/suite`. Include the pinned display-info library alongside each driver that requires it. Use the verified loader in `/usr/lib`, with `/proc`, read-only sysfs, `renderD128` and `udmabuf`. Use private writable output and scratch only. Inspect dependencies with eager relocation before measuring. Verify both manifest paths and mapped files because both Command builds report the same version.
* Use the private fixed-work client built from [vkpeak f37dab4](https://github.com/nihui/vkpeak/tree/f37dab4c421781bf047face221dbaf6ae112a5e7), ncnn 7e36d25c and glslang 780b6a20. The private build record is in `pi-updates/benchmark/fixed-owner`. The unchanged shaders use 65,536 invocations, 16 iterations, six timing pairs, 8 MiB and a 250 ms fence timeout. The client stops on a time above 125 ms. A 15 s watchdog bounds the process. The Rust parent verifies the device name, driver string, loaded library paths and inodes, and open render node before acknowledging READY. The original adaptive client is excluded on V3D.
* Each score uses the best of the two shader variants across six pairs. The table gives the median of those per-process peaks. A cycle launches original, modified, modified, original. The sample size is balanced. The percentage is 100 × (modified / original − 1). Negative values are flagged even when small, without a statistical significance claim. Process wall time includes initialization and validation. CSD runtime is cumulative compute-queue time, which excludes much of that overhead.
* Set `tier` to `probe` for one unranked pair. Minimum process time per arm is 5 s for instant, 30 s for quick, 180 s for standard, 1,200 s for extended and 2–8 hours for endurance via `endurance_hours`. Runs finish the current four-launch cycle. These are minimums and wall time can overshoot. Use a matching external supervision deadline. Single-case CTS runs execute once per arm. There is no full conformance launch mode.

## Coverage and limits

| Client | Implemented path | Physical evidence |
|---|---|---|
| [Vulkan CTS](https://github.com/KhronosGroup/VK-GL-CTS) | Exact case names only. The separate Pi C++ observer records actual maps and per-client render and compute deltas. The Rust reader checks case sequence and reports pass, fail, unsupported, skipped or crashed. | Targeted hardware tests only. See the private report. |
| vkpeak | Pi bounded mode plus a separate upstream single-scenario parser | Scalar and vec4 FP32 diagnostic on Pi |
| [Vulkan Samples](https://github.com/KhronosGroup/Vulkan-Samples) | Bounded benchmark arguments and configurable numeric FPS line prefix | Requires matching build and verified uncapped scene |
| [Sascha Willems](https://github.com/SaschaWillems/Vulkan/blob/master/base/benchmark.hpp) | Use `--benchmark --benchframetimes --benchfilename {out}/frames.csv`, set `frame_ms` to `frames.csv`. Verify CSV identity, frame count, timings and FPS. | CSV parser fixtures, plus physical headless compute and raster comparisons using [these examples](examples/pi) and upstream revision 4415c09b |
| [Quake II RTX](https://github.com/NVIDIA/Q2RTX) | Experimental timedemo parser, requires `+set timedemo 1 +set vid_vsync 0`, pinned demo and local game files | No path-tracing score. Studio demo1 is a separate workload. |
| GravityMark, GPUScore, 3DMark | No automatic launch. Keep offline and private. | Skipped |

For graphics scenes, explicitly select uncapped presentation and identical resolution and quality in the client arguments. Plan labels describe the intended settings and cannot enforce the scene by themselves. Verify the applied values in each client. Optional `image` requires matching output hashes across all launches. Optional `frame_ms` accepts a local filename containing one positive millisecond value per frame. P99 uses nearest rank. The 1% low uses the reciprocal mean of the slowest rounded-up 1% of frames and requires 100 frames. CPU and RSS observations are process samples. GPU utilization, memory, clocks, temperature and power depend on available sensors. Missing values stay null.

The native Vulkan route uses Linux process maps, macOS dyld diagnostics or Windows module snapshots. Windows compilation checks do not establish Windows runtime results. Native Metal and Wine are excluded from this table. [Hadron's probe](https://github.com/Broyojo/hadron/blob/main/docs/findings.md) documents WineVulkan reaching KosmicKrisp through the Khronos loader and a selected ICD on Apple silicon. That leaves GravityMark and GPUScore on this route unverified. [GPUScore Breaking Limit](https://www.gpuscore.com/benchmarks/gpuscore/breaking-limit/) automatically submits official free results. Do not launch it for private comparisons.


## Comparing two operating systems on one Pi 5

Use the installed kernel, native Vulkan loader and packaged V3DV library for each boot. Record the boot partition, package versions, thermal policy, power alarms and system workload independently. Copy the same verified bounded ARM64 client and runner to private scratch. Create an absolute-path ICD for each installed library, retaining its declared API version. In the plan, pin the selected loader, ICD and library hashes, exact driver string, fixed-work executable and arguments. Give the unused arm an empty non-absolute library path and a distinct label. Keep each output directory separate.

```text
command-mesa-bench platform pi-plan.json original pi-run
command-mesa-bench platform command-plan.json modified command-run
command-mesa-bench compare-platforms pi-run/platform.json command-run/platform.json
command-mesa-bench compare-host pi-host.tsv command-host.tsv
```

Run the sequence for each of `fp32-scalar` and `fp32-vec4`. Each side launches six processes. The reader checks matching board digest, separate boots, kernel families, GPU, client, case, settings, mapped libraries, temperatures and successful completion. The result is the median GFLOPS and relative throughput change. The host reader accepts the ROUNDTRIP, FILL, READ and HOST_WORK_PASS records from three complete bounded Rust host workloads per side, in order. It reports median times in ns and percent change in time. Lower is better for these times. Pair them with the same verified platform records and retain raw output. Check each enclosing supervisor and thermal record before accepting the result.

Adaptive Graph is measured inside the Studio player. Use the identical player, game data, scene, settings, warmup, sampling interval and camera on both systems. Use the stock Raspberry Pi OS kernel and driver with Adaptive Graph off. Enable Adaptive Graph throughput only on Command OS with the custom kernel and modified driver. Require the measured graph call count to equal the number of draws for throughput and zero for off, no quality adjustments, the expected mapped driver, no missed or hidden frames, and disabled vsync and frame cap. Do not attribute a change between OS boots to a single component. The standalone compute and host tests do not exercise Adaptive Graph.


### Gamescope platform comparison

Leave Raspberry Pi OS on its ordinary labwc desktop. Launch graphical workloads on Command OS through Gamescope. Headless compute, API tests and the old direct desktop measurements stay separate. For windowed Vulkan and ES see the [window suite](../pi5/perf/fps-suite/GAMESCOPE.md). Only Studio has Adaptive Graph.

For demo1, use the verified Pi Gamescope build 2ad622fe with its matching scripts, a temporary home, a private runtime directory and the existing KDE Wayland socket. The system Gamescope 3.16.30 build b04704f0 failed Vulkan descriptor allocation on this Pi. Stop if the verified build is unavailable. The tested automatic composition arguments for the nested session are below.

```text
gamescope --backend wayland -W 640 -H 360 -w 640 -h 360 --framerate-limit 0 -- <supervised player launcher>
```

The compositor alone gets V3D_DEBUG=disable_tfu. Preserve its assigned private X display in the child. The player still uses the X11 backend through Gamescope's XWayland. Check the X server, Gamescope and player executable identities in the same transient unit. Verify the matching display, driver and loader mappings repeatedly. Require separate clean exits, restored desktop, stable health and closed locks. Keep forced composition and automatic composition runs in separate groups. Fullscreen DRM Gaming Mode is a separate presentation route.

Build the offline reader and supply two complete supervisor records. Each embeds its player log as a gzip channel. Use the regular 9857c3f2 player only. Verify checksums, launcher arguments and driver mappings independently. Archived launch bodies contain boot and session identifiers and must never be replayed.

```sh
c++ -std=c++20 -Wall -Wextra -Werror studio.cpp -lz -o studio
./studio pi-desktop-off/log/out command-gamescope-throughput/log/out
```

The reader rejects direct Command launches, mismatched graph modes, unstable supervisor identities, telemetry builds and incomplete measurements. It reports rendered FPS and engine pacing. Measure monitor flips independently. A p99 duration does not provide the average of the slowest one percent of frames.
