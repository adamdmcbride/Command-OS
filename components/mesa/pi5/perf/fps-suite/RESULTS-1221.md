# Pi 5 installed driver comparison, 21 December 2026

The new driver is installed and active in Command OS. The benchmark results
split by workload. Every Vulkan scene was faster and every OpenGL ES scene
was slower. Keep the OpenGL ES performance issue open.

The [separate client-only buffer trial](#private-es-buffer-trial)
later reached a median of 320. The installed ES driver still scores 186.

| Case | Pi OS | Command OS | Change |
|---|---:|---:|---:|
| vkmark score, median | 217 | 392 | +80.6% |
| glmark2-es2 score, median | 428 | 186 | −56.5% |
| Studio Quake II demo1, mean rendered FPS | 511.63 | 546.90 | +6.9% |
| Studio p99, first pair, ms | 6.636 | 4.645 | −30.0% |
| Studio p99, second pair, ms | 6.759 | 4.720 | −30.2% |
| vkpeak FP32 scalar, GFLOPS | 7.950 | 58.320 | +633.6% |
| vkpeak FP32 vec4, GFLOPS | 8.170 | 63.850 | +681.5% |
| Thread round trip, ns | 4963 | 5370 | +8.2% |
| 16 MiB allocation and fill, ms | 3.143 | 4.349 | +38.4% |
| Sequential read, ms | 1.105 | 1.188 | +7.5% |
| Stride 4051 read, ms | 12.612 | 10.853 | −14.0% |

Lower times are better. CPU and bounded FP32 results are separate
from presentation. See afstockcpu01, afcmdcpu01 and the af-cpu,
af-scalar and af-vec4 reports. The FP32 medians cover six processes
per platform with the bounded 9e979790 client. The fill includes allocation
and first touch. These tests do not isolate memory bandwidth. This kit
does not include matched ARM64 Falcon or rebuilt SuperTuxKart Studio
results, external storage, USB or a separate Ethernet peer.

## Platforms and procedure

- Raspberry Pi OS boot 27dc8a11, 6.18.65+rpt-rpi-2712, Mesa 26.2.8,
  Vulkan 4ec9c053, labwc/XWayland, no Gamescope. Studio graph disabled,
  zero graph calls.
- Command OS boot 0492d1de, boardup3, Mesa 27.0.0-devel, corrected
  Vulkan 8bb810b7, Gallium c6068867. Patched Gamescope 2ad622fe ran
  borderless on CPU 3 under KDE. Studio used graph throughput with a call
  per draw. The [API record](../../khronos/CHECKS-1221.md) covers the
  installed draw and query validation and limits of the other checks.
- Same Pi, native 1920×1080 monitor at 60 Hz. Same ARM64 clients on CPUs
  0–1, nice 15. Five seconds per 1080p scene, separate process per list,
  three successful lists per API on each boot. Stock ran first. Include
  the first valid run, with no separate full warmup list confirmed.
  Treat the two earlier failed Command launch checks as unscored. See
  the [kit and guard corrections](WINDOW-1221.md).
- Studio used the regular 9857c3f2 player with the same 640×360 demo on
  both platforms. The two stock samples were 510.18 and 513.08 FPS. The
  Command samples were 544.98 and 548.82. No hidden or missed draws.
  These results include the OS, driver and compositor changes. No isolated
  driver speedup, physical refresh rate or end-to-end latency follows.

## Client-rendered frames per second

Each cell lists the median followed by the range over three processes.
The Vulkan scores were 217, 217, 218 versus 388, 393, 392. The ES scores
were 428 in every stock process and 186 in every Command process. The ES
context versions differed as expected, 3.1 on stock and 3.2 on Command.
Both reported 8/8/8/8, depth 32, stencil 0, no MSAA.

| Client | Scene | Stock | Command | Change |
|---|---|---:|---:|---:|
| vkmark | vertex | 243 (242–244) | 459 (457–459) | +88.89% |
| vkmark | texture | 247 (245–247) | 448 (429–448) | +81.38% |
| vkmark | shading | 249 (247–249) | 463 (461–465) | +85.94% |
| vkmark | cube | 247 (245–249) | 481 (476–482) | +94.74% |
| vkmark | clear | 241 (240–243) | 530 (523–534) | +119.92% |
| vkmark | effect2d | 98 (98–99) | 107 (106–107) | +9.18% |
| vkmark | desktop | 200 (199–201) | 261 (260–263) | +30.50% |
| glmark2 | texture | 751 (750–752) | 301 (300–302) | -59.92% |
| glmark2 | Phong | 652 (649–653) | 182 (182–182) | -72.09% |
| glmark2 | Bump normals | 758 (755–761) | 296 (296–296) | -60.95% |
| glmark2 | effect2d | 604 (603–605) | 295 (294–296) | -51.16% |
| glmark2 | pulsar | 707 (704–709) | 327 (325–328) | -53.75% |
| glmark2 | desktop | 78 (78–78) | 65 (65–65) | -16.67% |
| glmark2 | refract | 38 (38–38) | 31 (31–31) | -18.42% |
| glmark2 | terrain | 29 (29–29) | 19 (19–19) | -34.48% |
| glmark2 | jellyfish | 416 (416–417) | 216 (215–218) | -48.08% |
| glmark2 | shadow | 82 (82–82) | 67 (67–67) | -18.29% |
| glmark2 | ideas | 612 (611–614) | 262 (261–262) | -57.19% |

## GPU accounting

Use `rustc --edition=2021 -Dwarnings queues.rs -o queues` and
`./queues es afescmd01/log/out` from the operator's pi-updates directory.
Use `vk` for Vulkan. The program takes the first mapped sample through
completion and excludes setup. It checks the four process observations,
monotonicity, exit, completion and cleanup. Verify the parent hashes and
acceptance first. Engine durations overlap. The counters include all
GPU clients, and the interval extends past the timed scenes.

| Attempt | Elapsed s | Render jobs | Render s | TFU jobs | TFU s |
|---|---:|---:|---:|---:|---:|
| vk1 | 34.813 | 15446 | 30.940 | 12 | 0.002648 |
| vk2 | 34.719 | 15596 | 30.799 | 12 | 0.003295 |
| vk3 | 34.718 | 15576 | 30.813 | 12 | 0.002778 |
| es1 | 55.802 | 16761 | 53.489 | 3194 | 14.467072 |
| es2 | 55.693 | 16816 | 53.477 | 3215 | 14.561852 |
| es3 | 55.702 | 16773 | 53.456 | 3193 | 14.563547 |

The ES texture formatting unit (TFU) ran about 57 jobs per second in
every repeat. Vulkan recorded 12 such jobs per list. The separate
fullscreen ES diagnostic afesfull01 scored 187, within one point of
the borderless runs. Between ticks 36 and 196, total TFU time increased
11.204 seconds. The ES client increased 1.384 seconds. The captured
Gamescope and XWayland clients showed no TFU growth. No KWin client
reading was available. Leave the other 9.819 seconds unattributed.

The separate `finish1` control changes only the ES argument after
`--frame-end` from `swap` to `finish` before compiling window.rs. Its
[upstream frame loop](https://github.com/glmark2/glmark2/blob/2023.01/src/canvas-generic.cpp)
waits for GL completion and skips swap and flip. The resulting output is a
diagnostic with different synchronization and no presented frames. Exclude
it from the table. M5 reproduced the original launcher first, then tested
the diagnostic one and its original package and kernel refusals.

## Where ES time went

New observations include KWin. Each row is a separate diagnostic on
Command OS. Times are deltas of engine counters in seconds. They can
overlap and process samples can fall just outside the global samples.

| Record | Score | ES render | KWin render | ES TFU | KWin TFU | Gamescope compute |
|---|---:|---:|---:|---:|---:|---:|
| afesobserve01 | 185 | 40.083 | 13.100 | 1.413 | 13.045 | 0 |
| afescompose01 | 79 | 23.890 | 5.571 | 1.137 | 0 | 30.660 |
| afesfinish01 | 223 | 48.372 | 0.004 | 0.891 | 0 | 0 |

On the observed path KWin accounted for 90.2% of global TFU time
(14.458 s). Forcing Gamescope composition removed this activity but
added compute and reduced throughput. Skipping swaps also removed
it, while changing synchronization to finish every frame. Neither
diagnostic establishes how many frames the TFU work cost. Keep the
normal presentation path as the baseline and check the negotiated
buffer layout before testing a different allocation policy.

## Private ES buffer trial

The [DRI3 change and pixel check](dri3/README.md) address the shared
window buffers. Keep the installed Vulkan driver and existing desktop
libraries fixed. Load the private Gallium library only in glmark2-es2 or
the dedicated pixel client. Stock and installed columns below use the
same three lists per platform recorded above.

| Scene, median FPS | Stock | Installed | Private 4c6351b5 |
|---|---:|---:|---:|
| Texture | 751 | 301 | 631 |
| Phong | 652 | 182 | 250 |
| Bump normals | 758 | 296 | 575 |
| Effect2d | 604 | 295 | 522 |
| Pulsar | 707 | 327 | 632 |
| Desktop | 78 | 65 | 75 |
| Refract | 38 | 31 | 34 |
| Terrain | 29 | 19 | 19 |
| Jellyfish | 416 | 216 | 288 |
| Shadow | 82 | 67 | 76 |
| Ideas | 612 | 262 | 440 |

The isolated c6068867 control afesbase01 scored 184. The traced candidate
afesalpha01 scored 320, with the first back buffer linear and the next
five using UIF. The reason for that first linear buffer remains unknown.
Use only the uninstrumented scores 322, 319 and 320 from afesclean01–03.
Their median was 72.0% above installed and 25.2% below stock. Workload
and presentation settings matched. Stock ran earlier, so these samples
do not control for run order.

Each new window sample covered about 51 seconds. KWin's measured TFU
delta fell from 11.801 seconds in afesbase01 to zero in each clean trial.
ES client TFU time accounted for the entire 1.489–1.521 seconds measured.
KWin still used 12.178–12.321 seconds of render time. This leaves room
for further work on presentation costs as well as shader throughput.

The baseline, traced candidate and clean candidate in afpxbase02,
afpxalpha01 and afpxclean01 each matched all 6,220,800 RGBA pixels before
swap and 6,220,800 RGB pixels read through X11 after swap, over three
distinct frames. All three traced buffers in the pixel test used UIF.
Keep afpxbase01 as a failed health gate before the workload. Both the
trace and pixel checks are diagnostics. No private library replaced an
installed system file.

## Reproduction

In pi-updates use afvkstock03–05, afvkcmd03–05, afesstock01–03 and
afescmd01–03 in ascending order. Studio used afstockstudio01–02 and
afcmdstudio01–02. Check each actual.sha and verified.sha relative to its
own directory. Keep the failed afvkcmd01–02 records. The M5 Linux ARM64
replay in command-build/fps-window-1221/queues1 checked the six queue
records, 30 deliberate changes and both matrix tables. The tables match
the operator's af-vk.tsv and af-es.tsv byte for byte. The result.sha digest
is `e1f9167c31a2f407bae5434e67705fe4869b095e9ea49d9d4711a2b84cd7b93b`.

## Follow-up and final state

The separate [Phong experiment](phong/README.md) reduced the compiler's
full fragment count by four instructions. It has no physical score. The
affinal01 record still identifies 8bb810b7 as the selected Vulkan driver,
3341efa8 as rollback and c6068867 as the installed Gallium library.
It closed both leases with the desktop healthy, automatic cooling,
50.7°C and zero faults across 725 kernel rows.
