# X11 back-buffer review on the Pi 5

**The first tiled-layout trial skipped the real format pair.** The
benchmark requested ARGB8888 on a depth-24 X11 window. Both the window
and the screen advertised linear and Broadcom UIF. All six accepted
pixmaps in afesback01 were linear.

The [operator manifests](modifiers.sha) are relative to pi-updates.
The [trial source pins](trials.sha) are relative to fps-window-1221.
For independent source review the M5 workspace under
fence-kit.yZSFd6qn/es/src was populated from Mesa 5040b58efe and
the de4ef023 export. [Source digests](review.sha) include the loader
whose hash matches tile/base.c exactly.

## Why this happens

1. egl/drivers/dri2/platform_x11.c accepts a 32-bit EGL config with
   alpha on a 24-bit RGB visual. This lets an application keep
   destination alpha for drawing without needing a translucent window.
2. In gallium/frontends/dri, dri_screen.c records the pipe format on
   the visual. dri_drawable.c linearizes the color encoding, and dri2.c
   passes that format to the loader. loader_dri3_helper.c converts it
   to a FOURCC. Window depth comes from the X geometry independently.
3. The normal same-GPU loader requests a shared scanout image.
   dri2.c maps this to PIPE_BIND_SCANOUT, which forces linear layout
   in gallium/drivers/v3d/v3d_resource.c even when UIF is offered.
   The first isolated change removed that flag only for XRGB/24 and
   ARGB/32. A probe after both XCB checks reported 34325241 (ARGB),
   depth 24, 4 bytes per pixel, 1920×1080, one plane, stride 7680
   and offset zero, with modifier zero in all six cases.
4. The narrower follow-up distinguishes front and back allocations,
   including the second caller for an unallocated back buffer. Retain
   same GPU, unprotected window, explicit window modifier list and
   renderer support checks. Permit ARGB/24 for a shared **back**
   buffer only. Preserve the original path on allocation refusal.
   Do not infer support for direct scanout.

A trial counts as tiled only if the exported modifier is
0700000000000006 and both pixmap and fence requests succeeded. Confirm
pixel output, repeated swaps and resize independently before changing
selection. No visual correctness claim follows from an accepted pixmap.

## Matched private launcher

The installed library c6068867 scored 184 under the same private
launch method (afesbase01). The first private change f03edcd6 also
scored 184. The back-only trace variant 19ce0ae2 scored 185.
Advertising tiled support alone did not change those six allocations.

## Explicit ARGB/24 trial

The b2ded938 diagnostic in afesalpha01 logged the original visual,
size and format, first with one linear pixmap and then five successful
UIF pixmaps. All six had one plane, zero offset and stride 7680.
The log shows the accepted modifier only. It does not distinguish a
missing first window offer, an unsupported format query, or a refused
allocation. The initial linear path must remain available.

The score rose from 184 to 320 (73.9%) across a single pair. Ten of
eleven scenes improved, with terrain unchanged at 19 FPS. This remains
25.2% below 428 on the stock platform. The [independent counter
replay](alpha.txt) used ticks 4 through 180 from each operator log.
KWin's observed TFU time dropped from 11.801 seconds to zero. Each
snapshot covered nine clients. These are cumulative engine times,
not a measurement of time saved per frame. The timed applications
used different private Gallium objects. The compositor did not.

## Pixel proof

The first base harness afpxbase01 stopped at the health check before
rendering. Its replacement afpxbase02 and the traced afpxalpha01
both verified three 1920×1080 frames. For each frame, the client
compared 2,073,600 GL RGBA pixels before swap and 2,073,600 X11 RGB
pixels after swap against generated patterns. Both logs matched
byte for byte. All three recorded back buffers in the traced check
used UIF. Both supervisors recorded closed locks. This covers the
X11 drawable, not physical panel capture or a resize sequence.

## Without instrumentation

The three uninstrumented runs on 4c6351b5 scored **322, 319 and
320**. The median was 72.0% above the installed median of 186 and
25.2% below the stock median of 428. Against the single matched
private control at 184 the median was 73.9% higher. Ten scenes
improved in each comparison with that control. Terrain was unchanged.

Use the reported glmark2 score. A cross-check using the integer part
of the mean of the eleven truncated reciprocals of frame times in
seconds reproduced all four reported scores. Averaging the displayed
per-scene FPS directly gave different values.

| Run | Score | Phong FPS | Terrain FPS | Client TFU seconds | KWin TFU seconds |
| --- | ---: | ---: | ---: | ---: | ---: |
| afesbase01 | 184 | 182 | 19 | 1.389 | 11.801 |
| afesclean01 | 322 | 251 | 19 | 1.503 | 0 |
| afesclean02 | 319 | 249 | 19 | 1.521 | 0 |
| afesclean03 | 320 | 250 | 19 | 1.489 | 0 |

For each [clean run](clean.txt), replay activity.rs on log/out with
arguments 4 and 180. The nine sampled clients accounted for the
entire TFU delta. Only the benchmark's counter advanced. The traced
run establishes the layouts actually used for that run.

The uninstrumented afpxclean01 pixel log matched afpxbase02 and
afpxalpha01 byte for byte. Each checked 6,220,800 RGBA pixels and
6,220,800 window RGB pixels across three frames. The [final
records](postflight.sha) reference the operator's 151-entry report
manifest and the checks on the installed stack. The final health
check recorded zero kernel faults, no failed units, 498,316 KiB
free CMA and both leases closed.

## Remaining work

Keep this path private pending resize, reallocation and fallback
tests. The installed driver scores remain separate. Phong reached
a median of 250 FPS versus 652 on stock. Terrain stayed at 19 versus
29. Measure rendering separately from presentation in further work.

## Rechecking the receipts

Check modifiers.sha and postflight.sha from pi-updates. Also check
benchmark/af-results.sha256 from pi-updates. The individual run
manifests actual.sha and verified.sha use the run's own directory.
