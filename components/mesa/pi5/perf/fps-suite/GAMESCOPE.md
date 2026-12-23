# Stock desktop versus Command Gamescope

The [21 December window kit](WINDOW-1221.md) specifies the current borderless profile, operator inputs, limits and reader commands.

The primary result compares the two complete platforms. This supersedes the earlier matched Gamescope proposal. All changes here are offline.

| Platform | Client presentation route | Kernel and driver | Studio Adaptive Graph |
|---|---|---|---|
| Stock Raspberry Pi OS | Ordinary labwc desktop with its XWayland server, no Gamescope | Stock kernel and stock Mesa | Off, zero calls |
| Command OS | Patched Gamescope 2ad622fe, automatic composition, private XWayland | Command kernel and modified Mesa | Throughput, one call per draw |

Only Command uses Gamescope. Keep the stock desktop unchanged. The difference includes compositor, kernel, graphics driver and player policy. It cannot establish how much any one component contributed. Keep direct Command windows, headless vkmark, offscreen ES and compute in separate diagnostic tables.

## Command compositor control

The operator's gsauto01 and gsauto02 Studio launch records agree on Gamescope SHA-256 `2ad622fe2a1757ab1163ba8bf786a74ffbd96d80a7e6419486e3cc954dfdeb03`. Use this patched build with automatic composition for Command graphics. Keep forced composition, fullscreen changes and other compositor builds in separate experiments. The operator owns the full launcher, exact script tree, validation and results.

```text
gamescope --backend wayland -W 640 -H 360 -w 640 -h 360 --framerate-limit 0 -R "$root/ready" --
```

This is the Studio argument prefix only. Preserve the operator's private script path and compositor-only `V3D_DEBUG=disable_tfu`. The child receives a clean environment and private display. Never propagate the compositor workaround to the player, test clients or stock environment. Record this as a compositor difference. Require window ownership and readiness in addition to the zero limiter flag.

## First window

1. Check the regular 9857c3f2 Studio demo1 pair on the routes above with identical baked assets and native 640×360 client settings, 8 s warmup and 6 s measurement. Match display resolution and refresh, client dimensions, quality, assets, player, render scale and uncapped settings. Record any compositor scaling separately. Stock has Graph off and zero calls. Command uses throughput and a call per draw. Repeat the stock control. The earlier 512.74 and 475.81 figures describe the historical direct-window comparison.
2. For the independent scenes, use the private **window-suite** directory below. On stock, run the client directly in the existing XWayland session. On Command only, request a nested Wayland Gamescope session with its own Xwayland, 1920×1080 inner and outer, no scaling, frame limiter, frame generation or forced VSync. Apply the same automatic composition policy. For the untested 1080p profiles change only the four 640×360 dimension arguments to 1920×1080. The Studio unit limit of 55 seconds cannot accommodate the full ES client plus setup. Review the parent deadline against the separate process limits before launch. Do not set a refresh cap as an uncapping mechanism. Keep a dedicated Command DRM session as a separate experiment.
3. Generate identical client arguments for both systems. On stock use them directly, retaining the desktop DISPLAY and Xauthority. On Command put them after the Gamescope separator and preserve the Gamescope-assigned DISPLAY and Xauthority. Verify the client window and connection belong to the expected XWayland server on each platform. Verify the parent, compositor and child process identities, package and content hashes, graphics mappings, actual drawable dimensions, stream ownership and active foreground surface. Reject a Command client that bypasses Gamescope or a stock client routed through Gamescope. Check equivalent untimed output before timing. The independent clients do not contain Adaptive Graph.
4. Run one discarded pass then three independent processes per API and platform with the same 5 s/scene list and cache policy. Use the [matrix limits and checks](README.md#independent-fps-matrix). Keep compositor diagnostics separate from child stdout and stderr. Retain failed and skipped scenes. Stop on errors, black frames, device loss, clock or health drift, dropped capture, missing evidence or cleanup failure. The Pi owner controls runtime bounds and recovery.

## What counts as uncapped

- Vulkan uses XCB and requests immediate presentation. vkmark checks support in `src/ws/swapchain_window_system.cpp`. Confirm the actual swapchain mode, extent and image count on every creation. Identify successful queue presentations and acquire, fence and present waits within each timed scene. Record errors and swapchain rebuilds separately.
- ES uses its X11 window, explicit swap at frame end and an immediate swap request. In glmark2 2023.01 `src/gl-state-egl.cpp`, a failed swap-interval call can print a warning and continue. Reject that result. Verify EGL minimum swap interval permits zero, the request succeeds and swaps actually complete. Check swap blocking and observed cadence for implicit limits.
- Record three distinct rates over aligned monotonic boundaries. Report client-rendered frames, successful client presentation submissions, and compositor output frames or flips when measured. Never label Vulkan queue submissions as physically displayed frames. Where practical also count discarded and repeated frames. The monitor can refresh much more slowly than client throughput. Do not treat a fast loop as evidence of displayed FPS.
- Capture interval distributions, especially p99, client CPU, GPU engine deltas, desktop CPU plus Gamescope CPU on Command, thermal and frequency observations. Use a light scene to check for pacing against output refresh. Separate workloads genuinely below refresh from pacing. If actual mode, child path or absence of a limiter cannot be established, mark uncapped status unverified. Retain diagnostic instrumentation in separately matched runs when it changes overhead.
- The reader checks child logs only. The same text can come from a different presentation path. Require independent launch and presentation evidence before using `compare` for the two specified routes. Do not mix sessions within either arm. A 1 s software control only checks the arguments and log parser.

## Offline package and tests

In the M5 directory given in the [reader notes](README.md#reader-and-evidence), use `window-suite/suite` with `window-suite/window.sha`. It has 179 files, replaces the headless module with XCB and leaves the diagnostic suite unchanged. Confirm `libxcb-icccm.so.4`, XCB, X11, EGL and loader dependencies independently on each target. No system libraries are included.

```text
./matrix window-argv vk /suite
./matrix window-argv es /suite
./matrix window-smoke-argv vk /suite
./matrix window-smoke-argv es /suite
```

The first ARM64 attempt stopped on a missing libxcb-icccm dependency before the window runs. The second used a verified Debian 0.4.2-1 ARM64 package in temporary guest memory only. It passed five Rust tests, compared the original diagnostic vectors byte for byte, replayed the Studio extracts and ran the window commands on Xvfb with software Vulkan and ES at 1080p. All seven and eleven scenes finished with empty child stderr. The reader rejected the software logs as physical results. Xvfb exercises the window clients only. Gamescope, V3D and actual presentation pacing remain untested in this package.

| File | SHA-256 |
|---|---|
| window-suite/window.sha | 8b7bb5f53bb1af622a1b73e0b6eacbed7ebb3835521fafca37a5f8e1761e283a |
| window.check, 27 entries | f69c751214e39ed1e244eaebf8af338ba238fa22a1ad6c05ee39f008ee5df734 |
| window2.rs, current matrix.rs | 5827a3eb98480320b8d0200f30c42bcd9074e24510cfc161c965917b352cbd4b |
| window2.out/matrix | 35aa72cd9eac6dc235200e2c3ab7d85ea7367eeccf2594727afb2c1c834b12ba |
| suite/modules/xcb.so in window-suite | 30c69e321b77f55ed2a88226f76359e5f34b5f180c452b0b56375f1cc083e6fd |
| Software guest dependency archive | 4f9b048b98cd9cd7b0a553c8eff05bcd25cfc4fbfddbe4f83e9d6a9c82e2d876 |
