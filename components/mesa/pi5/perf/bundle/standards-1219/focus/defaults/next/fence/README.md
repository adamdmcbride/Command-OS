# What blocks presentation on the Pi?

**Offline diagnostic only.** No player, Mesa selection, queue depth, Gamescope
setting or pacing policy was changed on hardware. Only the Pi owner can
schedule a test. For the scored comparison use [the ordinary player](../LIVE.md).

## Existing evidence

The M5 reader replayed two archived logs of timing player 25d5b4e5. Both
had a four-image 640×360 immediate swapchain. These are average microseconds
per present in complete 512-present windows on thread 1. Omit the first
window ending after Q_START because it can include warmup.

| Receipt | Driver | Presents | Blocking calls | Wait | Acquire | Wait + acquire | Interval |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| gswsi01, nested Gamescope | 3341efa8 | 2,048 | 647 | 503.078 | 38.605 | 541.683 | 2,604.000 |
| grviewer41, direct X11 | b47f8edd | 2,560 | 508 | 55.211 | 127.256 | 182.467 | 2,081.535 |

Wait plus acquire increased by 359.216 µs against a 522.465 µs longer
interval. Queue mutex acquisition changed by just 0.060 µs. Different
boots and drivers prevent isolating a Gamescope effect. These host timings
cannot establish the cause of a wait or measure how long a frame took
to reach the display.

## Diagnostic

The existing WSI timer counts only vkWaitForFences after VK_NOT_READY.
It combines frame reuse with waits for transfer workers. [The patch](fence.patch)
tags the two RenderingDevice call sites using a scoped thread-local value.
[The header](fence_window.h) counts calls, blocking waits, sum and peak in
each group, and tracks status and reset time separately. No extra Vulkan
calls, changed timeout, skipped wait or new GPU synchronization is required.
Only activity on the presenting thread goes into these totals. Other
threads' work is outside this measurement.

The Vulkan driver prints its initialized frame count alongside the
existing WSI sample. The two versions of the project share one ARM64
executable. Q2 retains the original override.cfg. Q3 appends
`rendering_device/vsync/frame_queue_size=3` under the existing rendering
section. The swapchain image count is independent of that setting.
The additional slot can postpone a reuse wait, delay reclamation and
readback, increase memory use and add input latency. Treat Q3 only as
an optional comparison after separate review.

Source anchors in the exact timing fork are core/config/project_settings.cpp
1874, servers/rendering/rendering_device.cpp 8115, 9198, 9345–9354 and
9428–9479, and drivers/vulkan/rendering_device_driver_vulkan.cpp 2129,
3377–3395 and 3708.

## Reproduction and checks

M5 private root `~/Developer/command-build/fence1220.XjVSorun`.
The fork is under `~/Developer/command-build.noindex/studio-dispatch.EldBxH/next/join19/matrix28/wsi-arm`.
[Remote manifest](release.sha) resolves from the private root. Run
`shasum -a 256 -c release.sha` there. The [board receipt hashes](board.sha)
resolve separately from the Pi owner's pi-updates folder.

* Apply fence.patch with `git apply --no-index --unidiff-zero` to private
  copies of the two pinned files. Copy fence_window.h into the fork root.
  Use the original relative include layout and COMMAND_GRAPH_WSI_TIMING.
  The source patch was applied, compared to both compiled inputs, reversed,
  and compared to the originals.
* build.match3 records the exact build. The first archive substitution
  replaced the wrong member of two named rendering_device and failed to
  link. The second used absolute include paths, producing 9db2481b.
  Neither is a test input. The successful build replaced only the second
  occurrence, retained member order, checked both objects stripped of
  debug data, and reproduced 25d5b4e5 before and after 87758528. The ARM64
  [library list](probe.deps) matched. The instrumented player has not run.
* build.read1 compiles reader.cpp and fixture.cpp in C++17, with
  COMMAND_GRAPH_WSI_TIMING for the fixture. [Results](read1.log) include
  two historical traces, two synthetic depth controls and 24 refusals.
  The equal fixture timings are synthetic. Never use a fixture or this
  instrumented player to credit a performance gain.
* For separately reviewed evidence, use the full command.log. First require
  the owner's normal host, loader, session, graph, display and postflight
  checks and the original accept.in. Then use `./reader 2 command.log` or
  `./reader 3 command.log` on M5. The reader checks the depth, matching
  thread and clock, exact blocked totals, counts and time budget. The
  `legacy` option accepts only the original format.

[Input hashes](source.sha) resolve from the timing fork's parent wsi-arm.
[Control digests](controls.sha) are historical. Identical player copies,
temporary engine archives and the first trial tar were retired on the
M5 after verification. Keep the original v2/timed as the control.
The first packaging check used a string comparison on a padded line
count and stopped. The corrected numeric check verified 13 entries per
archive, compared every entry after streaming extraction and confirmed
the same eleven non-override inputs across both variants.

| M5 archive | Bytes | SHA-256 |
| --- | ---: | --- |
| q2.tar | 90,019,840 | `59172bb81df8bfed0d962e5d53b667c15319d5cdc18e0f2852ff15616f7a97bf` |
| q3.tar | 90,019,840 | `1d76313793d04ba1e519f18cced4f27c8370cec4eb6862ba65ffa89c59c9bcb4` |

The common player SHA-256 is
`87758528dffcff19558b92ba2d03810b11732ebaea5c24b9d7e966a03fe47f07`.

## Operator review

Use gswsi01 only as a template. Preserve the current Gamescope, player
name, four-image profile, Adaptive Graph throughput, telemetry, cooling,
reset and cleanup checks. Pin the new player in the outer checks. Supply
the exact reviewed archive hash and byte count. Revalidate boot, path
and provider identities on the intended system. The inherited child.in
remains an input template for the operator's verified transformation
to auto.in. It contains earlier boot and driver pins and cannot run as-is.

Start with Q2 alone if approved. If its frame waits dominate and a queue
comparison is later authorized, use alternating fresh processes in order
2, 3, 3, 2 under matching conditions. Examine total interval and p99,
worst frame, acquire, waits, present and submit together. A shift in
stall location is insufficient. Confirm any benefit separately with
the ordinary player 9857c3f2 before deciding on defaults.

See the [follow-up on upload buffer reuse and independent queue controls](choice/README.md).
