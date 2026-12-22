# Four swapchain images for the Command Studio X11 map viewer

This Mesa profile matches the V3DV Vulkan driver, the executable name
`player`, and the exact Vulkan application name `Quake II map, hybrid lighting`.
It applies across that viewer's scenes. Another executable or project title
requires its own measurement. The profile changes X11 presentation buffering.
It leaves the renderer, resolution, image quality, graph policy, VSync,
frame queue setting and frame cap alone.

The tested Command Mesa b47f8edd build reads configuration from the original
installation prefix even when its libraries are selected from a newer directory.
The file on the Pi is `/opt/command-os/mesa-command/etc/drirc.d/90-command-studio-viewer.conf`.
Keep packaged defaults and user configuration intact. DRIRC_CONFIGDIR can
redirect the lookup. A user preference or explicit environment override can
change the result. Remove only the matching profile to revert and start a new
viewer process. No system service or kernel change is required.

## Raspberry Pi 5 measurements

Boardup3, V3D 7.1.10.2, V3DV b47f8edd, X11 through Xwayland on KDE,
immediate presentation mode, Studio One lean with Adaptive Graph throughput.
The diagnostic build 25d5b4e5 recorded the actual swapchain size.
Each run used the same 640×360 demo1 project at scale 1, baked lighting,
uncapped rendering and zero quality adjustments for six seconds after
eight seconds of warmup. Each duration is host time per present, averaged
over complete 512-present intervals fully inside the measured range.
FPS and p99 describe the entire measured range.

| Swapchain images | FPS | p99 frame time (ms) | Acquire (µs) | Fence waits (µs) | Present (µs) |
|---|---:|---:|---:|---:|---:|
| 3 | 350.63 | 7.555 | 975.72 | 0.00 | 46.84 |
| 4 | 488.79 | 5.318 | 130.45 | 57.77 | 50.73 |
| 4 | 474.78 | 5.511 | 144.13 | 42.35 | 52.24 |
| 3 | 280.25 | 13.772 | 1686.84 | 0.00 | 46.73 |

Acquisition time varied substantially even with the same settings.
Four images reduced the wait in both orders. This result concerns throughput.
An extra swapchain image consumes memory and can change input latency.
Neither latency nor image equivalence was measured. Do not extrapolate these
results to other games, display systems or resolutions.

A fresh process after installing the profile and removing the temporary
Mesa environment overrides verified immediate mode and four images at
640×360. It measured 487.86 FPS and p99 5.460 ms. In four complete
intervals, acquisition averaged 115.50 µs per present. No measured
frame exceeded 16.67 ms in that run.
