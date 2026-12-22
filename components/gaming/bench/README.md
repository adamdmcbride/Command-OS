# Command OS session comparison

Measure one replay on the same Pi in four **separately prepared** sessions. This
Rust tool reads Linux counters and compares externally captured presentations,
input-to-photon events and pixels. It never starts a game or compositor, changes
a clock, switches sessions, or installs software. It cannot establish a winning
desktop from existing menu tests or partial replays.

| Argument | Required compositor processes during capture | Check independently |
| --- | --- | --- |
| `kde` | KWin Wayland alone | KDE, KWin driving HDMI, game directly in KDE |
| `omarchy` | Hyprland alone | Standalone Omarchy with the same display |
| `kde-gamescope` | KWin Wayland and Gamescope | Game inside nested Gamescope, same KWin output |
| `gamescope` | Gamescope alone | Dedicated Gamescope driving HDMI |

The census checks `kwin_wayland`, `Hyprland`, `gamescope` and `gamescope-wl`
in visible process stats. Each selected PID and start time must persist. Use an
unfiltered host process view. The census cannot prove physical display ownership,
focus or a game's route. The [Pi session layout](../pi5/README.md) can run
Hyprland inside KDE. That combination falls outside these four trials.

[desktops/](desktops/README.md) automates a first pass on the Pi: the same native
benchmark under each setup, with host counters and a safe return to KDE.

## Build and offline test

Use a private build directory and a Rust compiler with the standard library.
No Cargo downloads, special privileges or external hashing tools are needed.

```sh
out=$(mktemp -d)
rustc --edition=2021 -D warnings -O main.rs -o "$out/command-bench"
rustc --edition=2021 -D warnings --test main.rs -o "$out/tests"
"$out/tests"
```

The tests use disposable fixtures and three archived Pi counters. Collection
requires 64-bit Linux. Analysis also runs on macOS.

## Freeze the comparison

Prepare one UTF-8 file of LF-terminated `key=value` lines. Each key below must
occur exactly once. Values are printable ASCII without spaces. Use byte-identical
copies for every arm. Preserve the actual files and independent evidence behind
each digest. All hashes in this protocol use lowercase hexadecimal SHA-256.

* `machine`, `build`, `driver`, `workload`, `replay`, `inputs`, `settings`,
  `instruments` are hashes of the board and display inventory, game build, active
  graphics stack, content and replay boundaries, recorded commands, timed input
  sequence, effective settings, and instrument versions and calibration,
  respectively. Include the collector version and exact game, driver and
  compositor binaries in these records. Pin a common inventory of all session
  binaries and keep the actual selection in the route evidence.
* `reference` is the hash of the common raw reference image.
* `cache` is `cold` or `warm`. Run separate four-way blocks for each.
* `width`, `height`, `refresh_mHz` describe the capture and output. Use a
  single refresh rate, for example `60000` for 60 Hz. Pin the internal render
  dimensions, color transfer, camera, HUD, HDR state and AA in `settings`.
* `quality`, `limiter`, `scaling` and `clocks` name the fixed policies. Use one
  limiter and one scaling decision. Check effective settings and throttling
  separately. Adaptive changes invalidate a fixed-quality comparison.
* `frame_method`, `latency_method`, `image_method` identify the measurement
  methods. `checkpoint` identifies the exact replay state and camera used for
  the image. `input_count` is the planned number of physical events, 1–100000.

## Capture

With the approved session and instruments already prepared, use a new directory
under a private writable parent. Give the replay lead-in and tail room. The
collector runs for 10–3600 seconds, sampling once per second including both
endpoints. Keep the compositors up until collection ends.

```sh
"$out/command-bench" collect kde plan.txt 180 "$trial"
```

Wait for `READY` before the measured window. The operator controls the replay,
captures and recovery separately. `COLLECTED` supplies the SHA-256 of the copied
`plan.txt` followed immediately by `host.tsv`. This also appears in
`complete.sha256`. Keep interrupted directories as failed attempts. A complete
host trace alone gives no presentation, input latency or image results.

The host trace records boot ID, process identities, kernel, sensor sources,
CLOCK_MONOTONIC nanoseconds and raw counters. CPU busy uses the first eight
aggregate /proc/stat columns less idle and iowait, avoiding a double count of
guest time. Memory is whole-system MemAvailable and CMA, in KiB. Temperature
is thermal zone 0, with its type recorded. CPU clock is policy0's reported
frequency. GPU clock uses V3D devfreq or an already readable firmware clock.

On r26, the V3D driver exposes `gpu_stats` with queue, timestamp, jobs and
runtime. Use the render runtime delta divided by its own timestamp delta.
Other queues may overlap. Never sum them or equate this value to whole-device
utilization. On a GPU exposing `gpu_busy_percent`, the tool reports the sampled
mean in its own column. Optional counters show `NA` when absent. Multiple
ambiguous sources or sensor loss reject a comparison.

## Add genuine external observations

Store the following five run-specific evidence files in the trial directory.
Each must be a separate nonempty regular file up to 16 MiB. A receipt may
reference a larger independently archived raw recording by path and hash.
Check all referenced bytes before accepting a trial.

| File | Required review |
| --- | --- |
| `route.proof` | Boot, collector ID, process mappings, compositor route, display mode, visible game, effective plan, complete command sequence and final state |
| `frames.proof` | Raw successful unique real-frame presentation events, clock conversion, capture boundaries and drop checks |
| `events.proof` | Raw paired input and display response observations from a calibrated sensor or synchronized camera, timebase mapping and uncertainty |
| `image.proof` | Raw capture identity, reference, replay state, dimensions, crop and RGB conversion |
| `exit.proof` | Game exit status, no extra clients, clean desktop or session return and independent recovery checks |

Add `reference.rgb` and `capture.rgb` as top-down RGB8, three bytes per pixel,
no header, alpha, padding or resizing. Use matching capture points and color
spaces. A framebuffer readback cannot establish physical scanout quality.

Write `observed.tsv` with literal tabs between columns, one LF per row, in this
order. Bracketed items are fields. All times use host CLOCK_MONOTONIC nanoseconds.

```text
measured-v1	[mode]	[collector digest]	[number of presentations]
sources	[route.proof SHA]	[frames.proof SHA]	[events.proof SHA]	[image.proof SHA]	[exit.proof SHA]
present	[ordinal]	[presentation ns]
photon	[ordinal]	[input ns]	[response ns]
image	[checkpoint]	[capture ns]	[capture.rgb SHA]
finished	[canonical terminal state SHA]	0	restored
```

Repeat `present` once per presentation, then `photon` once per planned input.
Each sequence starts at 1. Use 101–4000000 presentations. Preserve original
source IDs in the proofs. Verify the full replay before assigning ordinals.
Exclude generated frames, duplicate refreshes, synthetic observations and
inferred timings. A game callback, FPS estimate, GPU submission, test marker
or log arrival time cannot substitute for measured presentation or photon time.
Every event and image must lie inside the measured interval, which must itself
fit the host capture and include at least five host samples.

## Review and compare

```sh
"$out/command-bench" inspect "$trial"
"$out/command-bench" compare "$kde" "$kde_sha" "$omarchy" "$omarchy_sha" \
  "$nested" "$nested_sha" "$dedicated" "$dedicated_sha"
```

`inspect` returns one descriptive row and a review digest over the 64 ASCII
characters of the collector digest followed by the exact observed TSV. It checks
the referenced image and proof bytes. Review raw evidence independently, keep
the accepted digest outside the trial and supply that exact digest to
`compare`. Never automatically feed an unreviewed digest back into comparison.
The program cannot authenticate the operator, prove provenance claims inside
an opaque file or detect a deliberately fabricated bundle with matching hashes.

Comparison requires all four reviewed runs in the order shown. It checks the
plan, kernel, sensor set, RAM and CMA configuration, terminal replay state,
distinct provenance and non-overlapping measured windows per boot. Any failure
exits 2 with `HOLD` and no comparison table. Output remains in fixed mode order
and never computes a combined score. If an optional metric shows `NA`, leave
that metric unclaimed.

Hz is interval count divided by elapsed presentation time. P50 is the median,
P95 and P99 are nearest ranks. Image metrics are mean absolute channel error
in byte values and percentage of pixels with any absolute channel error above
8. Host statistics use samples inside the replay. CMA allocation failures use
the bracketing samples to include edge intervals. A positive count needs review.
Disclose sample counts and experimental uncertainty. Repeat balanced blocks
with reversed order before drawing conclusions about session costs.
