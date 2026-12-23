# Pi 5 frame rate comparison, 20 December 2026

[Installed 8bb810b7 and stock results](RESULTS-1221.md) cover the full 18-scene matrix and Studio on the Pi.

Use the [21 December kit and exact driver pair](WINDOW-1221.md) for the new stock and corrected-driver comparison. The prior figures below predate that deployment.

**Current graphical route** — Use the [whole-platform comparison](GAMESCOPE.md). Stock Pi OS runs directly under labwc and XWayland without Gamescope. Command OS runs the same client through Gamescope. The direct Studio results below are historical. The headless and offscreen clients are diagnostics only.

## Historical direct Studio baseline

Before the new deployment, the same regular Studio player rendered
512.74 FPS on stock Raspberry Pi OS and 475.81 FPS on Command OS
(mean of two runs, −7.2%). This is one small windowed scene. Earlier
[single-system checks](../STATUS.md) covered a few individual scenes.

## Where the difference shows up

| Physical system and run | FPS | ms/frame | Viewport GPU ms | Viewport CPU ms | p99 ms | Worst ms | Frames >16.666 ms | Estimated FPS by 2 s interval |
|---|---:|---:|---:|---:|---:|---:|---:|---|
| Pi OS graphpi03 | 512.74 | 1.950 | 1.38 | 0.32 | 7.060 | 20.080 | 1 | 495 / 520.5 / 523 |
| Command grnewreg01 | 469.60 | 2.129 | 1.30 | 0.34 | 5.308 | 9.931 | 0 | 444.5 / 476.5 / 487.5 |
| Command grnewreg02 | 482.01 | 2.075 | 1.32 | 0.35 | 5.113 | 7.722 | 0 | 465 / 481.5 / 500.5 |

- The gap is about **152 μs per frame**. It narrows during the timed window and persists in the final two seconds. Cumulative progress samples cross two-second boundaries on a frame, so these splits are approximate.
- The measured viewport GPU time was 60–80 μs lower on Command. Viewport CPU time was 20–30 μs higher. Both Command runs had shorter tail intervals. GPU and CPU work overlap. Adding these fields or assigning the remainder to Adaptive Graph would be misleading.
- The outer checks sampled stock at 45.75–51.25 °C with throttle flags zero. The Command samples were 47.95–52.35 °C with alarm zero. These different indicators and sparse observations cannot rule out clock differences during the timed interval.
- The current records cannot separate compositor time, X11 round trips, acquire/present waits, fence waits, scheduling delay, clocks or Graph overhead. The 24 cumulative full-post events per Command run include startup. Their timed count is unknown. Rendered FPS also differs from display refresh and input latency.
- The separate player experiment 6a92acba reached 498.99 FPS, p99 4.924 ms. Treat reduced synchronous window queries as a lead. Compare it against 9857c3f2 on the same Command boot after the regular runs, holding driver and image count fixed. Exclude it from the platform table.
- The installed compute change scored 58.325 / 63.84 GFLOPS scalar / vector against 7.96 / 8.16 stock in bounded vkpeak. That workload exercises different code. Its gain does not predict this raster result.

## Reproduction and decision order

1. Repeat regular 9857c3f2 on the platform-specific presentation routes above with the original project and meter on the same board. Require matching player and content digests, X11, demo1.bsp, 112 surfaces, baked lighting, zero lamps, One lean, 640×360 native, scale 1, immediate uncapped, TAA and VSync off, no adjustments. Use 8 s warmup then 6 s measurement. Stock uses Pi OS 6.18.65 and Mesa 26.2.8 with Graph off and zero calls. Command uses boardup3 and 3341efa8 with Graph throughput and one call per draw. Exclude graph-on stock and graph-off Command. Keep at least three fresh accepted processes per system, each run and its tails, matched cache state and order. Reverse platform order on a later approved cycle to check drift.
2. Collect matched, separate diagnostics with the instrumentation owner's meter31 on both sides. Bound subpass and full-post work by start and end counters. Compare raw intervals, process and render-thread CPU, window query, acquire, submit, present and fence durations with monotonic timestamps. Capture GPU time per engine from the correct DRM client, CPU/GPU clock samples, thermal throttling, resolution, refresh, compositor CPU and competing clients where accessible. Mark missing counters unavailable. Do not charge asynchronous present or all GPU time to a single blocking call. Compare diagnostics with unchanged controls to quantify instrumentation overhead.
3. Run the independent [18-scene matrix](#independent-fps-matrix). A matching offscreen gap directs investigation toward the affected shader, command submission or memory path. A window-only gap favors checking scheduling, compositor, X11 and synchronization first. Neither outcome alone isolates cause. Verify each change in a repeat of the original player and a second affected scene. Reject rendering errors and any gain due to quality reduction.
4. Extend the regular project with separate profiles for a fixed four-lamp scene without shadows and the same four lamps with shadows, then a resolution sweep. Require the requested live lamp count and image check on both systems. The current Studio parser deliberately accepts only the baked profile. The Command Game bench also has a deterministic battle workload with 200 units, 100 warmup and 200 measured frames, high quality, no dynamic scaling. Match content, simulation hashes, graphics backend and size before comparing. Its near/play/far × six tiers produce 18 image checks, separate from timed gameplay.

## Independent FPS matrix

| Native ARM64 client | Work isolated | Named workloads | Pi pair |
|---|---|---|---|
| [vkmark 2025.01](https://github.com/vkmark/vkmark) headless | Vulkan rendering without window presentation | vertex, texture, shading, cube, clear, effect2d, desktop | pending |
| [glmark2-es2 2023.01](https://github.com/glmark2/glmark2) offscreen | EGL/GLES with an X11 canvas and offscreen rendering | texture, Phong shading, bump normals, effect2d, pulsar, desktop, refract, terrain, jellyfish, shadow, ideas | pending |

These applications have no Studio Graph integration. They measure independent rendering workloads. The ES2 client exercises a subset of the ES implementation. It does not establish desktop GL or ES 3.2 conformance. Keep every scene independent of the other scenes and the application's composite score.

Use the exact same ARM64 tools, modules, data, arguments and 1920×1080 target for both platforms. Plan one discarded 5 s/scene warmup pass and three timed passes per API and OS, each a fresh process in the same order. The two clients need 35 and 55 nominal seconds per pass, about six minutes per platform before launch and checks. Use separate bounded windows. Suggested hard process limits are 70 and 110 seconds. Stop on timeout, error, stderr, software fallback, mismatched provider, throttling, reset or postflight failure. Keep all rejected runs. Record the printed FPS range and median by scene. At low rates inspect the raw frame time too because glmark2 rounds FPS upward.

The operator must independently verify package hashes, dependency resolution, argv, output pixels in untimed controls, actual dimensions, selected device and mapped driver hashes, graph policy for the player, clock and cooling controls, successful exit and healthy restoration. vkmark omits dimensions and winsys from its log. glmark2 prints windowed for the X11 canvas even with --off-screen. A log parser cannot verify either command line. These offline tools do not launch a test, grant access or change a driver.

## Reader and evidence

Build and test on Linux ARM64 with Rust 1.85.1 or equivalent. The reader has no third-party dependencies. Argument output is one argument per line including the executable. Preserve argument boundaries and check the command's status before use.

```text
rustc --edition=2021 -Dwarnings --test matrix.rs -o tests
./tests
rustc --edition=2021 -Dwarnings -O -C strip=symbols matrix.rs -o matrix
./matrix studio stock stock.log
./matrix studio command command.log
./matrix argv vk /suite
./matrix argv es /suite
./matrix compare vk stock1 stock2 stock3 command1 command2 command3
./matrix compare es stock1 stock2 stock3 command1 command2 command3
```

The paired reader expects the current physical provider versions and Command cache UUID. Device UUID in vkmark here prints the pipeline cache UUID. A new build requires reviewed pins. The comparison checks three distinct logs per side, including equal ES surface configuration. It rejects missing, reordered, duplicate or extra scenes, bad durations and inconsistent intervals. The Studio extractor supplements the operator's full log checks. It reports Q_MEASURE FPS, p99 and worst, with viewport means and progress from Q2 records.

On the M5, `~/Developer/command-build/pi-kernel-r27/fpssuite.xAEp2y0Y` contains the private 14 MiB kit. The two clients and headless module came from `command-os/work/claude-perf/bench/inst` under command-build. Only the applications, headless module and 176 data files travel together. Resolve the OS loader, drivers, EGL/GLES, X11 and runtime libraries on each system. No private library path can silently substitute the other platform's driver.

- `suite.sha` covers 179 files. Its SHA-256 is `ce8c256951659ca69de2965d0b35e8236f9e09f97ca480f14b2cf2612d4cdec3`.
- `verified.sha` covers 46 inputs and records including the first rejected reader, corrected runs and exact extracts. Its SHA-256 is `eefede40720ab741dbdecd6812df9da61346fe94896171af7751fe337c017787`.
- `reader3.rs` matches the original matrix.rs at d33943e27a4d, SHA-256 `dee12013c533cca8b5b4221efd5ef99517df9f514c7483e4fd4e01b5df908a0e`. Linux ARM64 `reader3.out/matrix` is `c9f05157ee0c5d8c575ce283185a4dedcc7637c5ec3b3c40bea77c736b66b1f1`.
- Verify both manifests from that directory. probe3 and reader3 each passed 7 Vulkan and 11 ES workloads with software rendering at 1080p, one second per scene, no DRM devices. reader3 replayed its own smoke-argv lists, checked both outputs in smoke mode, refused both in comparison mode, passed four unit tests and parsed the three Pi captures. No new Pi scores were collected.

The physical source logs are under `~/Developer/command-build/pi-updates`. Preserve the full logs and mapping evidence. The M5 extracts keep lines beginning with `Q_READY `, `map maps/`, `Q_START `, `Q2_PROGRESS `, `Q2_FPS `, `Q_MEASURE `, `Q_LAST ` and `Q_CONFIG ` in order.

```text
ab1e6fb24bd5e5dd07dd2d3f261fd026037a9569cd90c3b9fb114e59ab2fc33d  graphpi03/log/stock.log
19735b169a53bdf9c84c582db7fad24c55b1f79306651518a68b4c9e00ed66a4  grnewreg01/command.log
f1cbd188d7903735023d7a380fa6e0ab4b1041eea9d40459c80acc251795c324  grnewreg02/command.log
```

See [additional benchmarks](INVENTORY.md) for independent candidates and requirements.

## Optional CPU diagnostic

`clock.rs` reads the separate meter31 clock2 probe. Use only after the operator has accepted the run and verified that the unmodified timing logic and both instrumented translation units are in the same player. Preserve stdout and stderr separately. Pair records from the same launch. Assess the probe's effect against the regular controls before interpreting these diagnostics.

```text
rustc --edition=2021 -Dwarnings --test clock.rs -o clock-tests
./clock-tests
rustc --edition=2021 -Dwarnings -O -C strip=symbols clock.rs -o clock
./clock stock accepted-stock.log stock.stderr
./clock command accepted-command.log command.stderr
```

Require one second-edge record, increasing monotonic timestamps, zero clock errors, at least one visibility poll per draw, and a submit count matching the recorded Graph calls. Treat a missing expected poll or a duration difference over 50 ms as an investigation hold. This conservative tolerance allows for one last callback and finalization on a six-second run. Confirm the count assumptions on the first linked player. The scope totals measure elapsed time including blocking on the polling thread. A visibility poll and submit can sit inside keep. Never sum the rows. Compare each inclusive microsecond cost per draw with its own matched baseline.

M5 diagnostic receipt `diag1.check` SHA-256 `190bbd959bf6c2042dc8a06a072799dd981066b225cdd19aa1de0a4240527881` in the same private directory covers the ARM64 build. Both synthetic tests passed. The operator's equal-timestamp host fixture was correctly refused against all three meter extracts. There is no linked player result in this check.

The current reader supersedes diag1. Where meter31 records are present, run its own interval and edge validation first. The CPU reader sums all Q_RAW intervals in order and checks the 50 ms tolerance using integer nanoseconds. Missing chunks or edge markers cause a hold. Only legacy logs with neither marker use the rounded rate. The source review confirms that the original X11 polling path reaches the minimization check at least once per draw. This is a function call count, independent of whether a frame was hidden or an X request was made.

M5 `diag2.check` SHA-256 `b531f69e4ffa8b9f982783885c1dcb2586b4a3522f17729645eb1258ed0154b2` covers three passing tests and the rejected host fixture. Two synthetic 3,000-frame samples both round to 500.00 FPS. Moving one interval one microsecond to either side of the tolerance correctly changes the decision.
