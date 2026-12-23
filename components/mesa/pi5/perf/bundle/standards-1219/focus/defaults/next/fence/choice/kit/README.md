# ARM64 upload buffer comparison

See the [physical Pi test](PI.md) for the regular player comparison.
The M5 build produced two private Studio players. Neither replaces a
system library. Test in a temporary root under the Pi coordinator.
The [baseline scores](../../../LIVE.md) used neither player.

## Reproduce the build

On M5, use `~/Developer/command-build/fence-kit.yZSFd6qn`.
[kit.sha](kit.sha) covers 48 archived inputs, recipes, outputs and logs.
Verify with `shasum -a 256 -c kit.sha` in that directory. Keep the
originals and perform new builds in a fresh workspace.

1. Start from matrix28/wsi-arm/fork with the unmodified Vulkan source.
   Check all four sources against the before image for [ready.patch](../ready.patch).
   Use the resolved command-build.noindex tool paths. The first dry run
   counted the absent Godot executable as an object and marked the
   compiler path as changed. Keep that failed plan for diagnosis.
2. Follow run.exact and run.rebuild2. Request all [75 engine link inputs](link.inputs)
   from SCons for linuxbsd ARM64 template_release. An inherited timing
   object initially survived source restoration. Recompile the Vulkan
   unit before establishing the control. Require a second dry run with
   no compilation or archiving, the expected two stripped object files,
   and the same 2,516 archive members in order. The six
   [external archives](runtime.sha) had no RenderingDeviceDriver symbol
   references. Use the [original flags and provider](provider.sha).
3. Apply ready.patch using git apply --no-index --unidiff-zero.
   It changes a virtual interface. Rebuild all dependents. SCons
   compiled 136 C++ files and recreated nine archives for the changed
   player. The diagnostic adds [observe.patch](observe.patch) and
   defines STUDIO_FENCE_DIAGNOSTIC only in the renderer and Vulkan
   implementation files. The uninstrumented outputs contain no
   STUDIO_FENCE markers.
4. Reverse both changes and rebuild. The [build log](rebuild2.log)
   records the original and restored SHA-256 beginning 9857c3f2.
   Both files matched the original regular player byte for byte.
   All four players had identical [direct ELF dependencies](reference.deps).
   Verify each tar entry against its source and check the manifest.
   The only changed payload files are player and its hash in child.in.

## Physical comparison contract

The [regular archive](rebuild2.log) is tested.tar, 90,017,792 bytes,
player 13b649c4. The [diagnostic archive](seal.log) is observed.tar,
90,022,400 bytes, player 5d912614. The full hashes are in those logs.
The archived child.in is a historical template for boardup2. It cannot
be run as-is. Use the coordinator's current supervisor, verifying the
actual boot, kernel, ICD, live player mappings, compositing mode, runtime
environment, output integrity, cooling and cleanup. Pin the exact archive
and player for each arm. Hash the derived launcher after the final edit.
Keep the installed driver and the previous player available for rollback.

- Compare 9857c3f2 with 13b649c4 using the same Command OS game,
  display mode, CPU placement, priority and Adaptive Graph throughput.
  Count graph calls and draws, check frame times and record thermals.
  Alternate order when possible. A timing result alone cannot prove
  the new selection path ran.
- For the separate forced upload test, run the observed player in two
  fresh processes. Set COMMAND_STUDIO_FENCE to control then candidate
  inside the clean child environment. Preserve stderr for each. This
  deliberately holds a worker while acquiring a second, verifies two
  ready fences and checks the third upload with both original buffers.
  A failed precondition or exit 78 disqualifies that run. Keep all
  failed attempts. Do not use this binary for frame rates.
- Build `rustc --edition 2021 read.rs -o read` and run
  `./read control.stderr candidate.stderr`. The [reader](read.rs)
  requires matching worker limits, exactly one start and success per
  process, eight submissions and resets, 122,880 verified bytes,
  one reuse wait, no blocking wait during reuse, and one buffer growth
  in the control versus zero in the candidate. The [offline reader
  checks](reader.log) use synthetic data. Independently require clean
  process exits, no Vulkan errors and a healthy postflight.

## Graphics engine time

[activity.rs](activity.rs) uses common endpoints and computes V3D client
deltas separately for each engine. It verifies monotonic counters,
rejects inconsistent duplicate identities and refuses changing endpoint
populations. Compile with Rust 2021. Use unmodified operator log/out files
after checking the [receipts](current.sha).

- [afesfull01](fullscreen.txt) misses Gamescope at tick 20 and the
  player at 164. For matched endpoints, run activity with 36 and 100,
  then 36 and 196. Only seven clients are visible. Do not assign
  the 9.82 seconds of unaccounted texture formatting to the player.
- [afesobserve01](observed.txt) covers nine clients including KWin
  (PID 719, client 3) and glmark2 (PID 38876, client 194). Use 4 and
  100, then 4 and 196. KWin accounts for 13.045 of 14.458 seconds of
  texture formatting, the player for 1.413 seconds. The global count
  agrees with the sum to the nanosecond on this interval. The render
  totals differ by 19 ms, consistent with staggered sampling.
  Individual engines can overlap in time.
- In the earlier interval through tick 100, KWin accounted for all
  7.855 seconds of texture formatting. glmark2's counter did not
  advance. This localizes the work without establishing the frame-time
  effect. Compare direct presentation or offscreen rendering with
  equivalent settings before proposing changes to the driver.

The X11 DRI3 swap path in the base de4ef023 export
(src/gallium/frontends/dri/loader_dri3_helper.c, line 1058) explicitly
blits to a linear back buffer when the render and display screens
differ. The V3D blit order for 1080p in v3d_blit.c is fast tile
buffer, TFU, general tile buffer and then render fallback. A full
same-format copy can reach the TFU. The source paths alone cannot
identify KWin's call site.

## Launcher rehearsal

[launcher.sha](launcher.sha) records the child template, intermediate
edit (.1) and final (.final) for each archive. For boot 0492d1de and
8bb810b7 only, the two substitutions in afcmdstudio01/body.in at lines
377 and 519 reproduce the actual 5a091437 control launcher hash. They
produce 3a7de331 for the timed candidate and 1e2985d9 for the separate
probe. The outer player pin must match and the clean environment at
line 532 must carry the explicit diagnostic mode for the probe. These
are offline checks. The owner must revalidate current pins before use.

The [Vulkan subset](subset.sha) covers afsmoke01 (4 passes), aflocal01
(7) and afdesc01 (5) on the later stack. All 16 status rows passed.
No full conformance run is implied.

## Composition control

In [afescompose01](compose.sha) the owner forced Gamescope composition.
With nine clients and the same endpoint checks at ticks 4 and 196,
[device TFU time](compose.txt) dropped to 1.137 seconds, all on the
benchmark. Gamescope accumulated 30.660 seconds on the compute engine.
The score fell from 185 to 79. Keep automatic composition. Removing
KWin copy work by adding this compute stage was slower.

Run the four parser tests with `rustc --edition 2021 --test activity.rs`.
All three captures also replayed with exact text output. A mismatched
population at tick 20 in afesfull01 was rejected as expected.

The [finish control](finish.sha) completed rendering without swapping
frames. Its 223 score is diagnostic only. KWin used about 4.3 ms of
render time over the measured interval and the benchmark accounted
for all [0.891 seconds of TFU activity](finish.txt). The glFinish path
introduces different synchronization, so comparison with a presented
frame rate cannot isolate the cost of a swap.

See the [X11 layout review](MODIFIERS.md) for the subsequent, separate
OpenGL ES presentation experiments.
