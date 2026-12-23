# Pi 5 X11 window back buffers

The [ES runs](../RESULTS-1221.md) showed substantial KWin texture
conversion time on the normal presentation path. The read-only probe in
`pi-updates/afesmods01` found both LINEAR and BROADCOM_UIF (0x0700000000000006)
in the DRI3 window and screen lists on the nested server at depths 24 and
32, both with 32 bits per pixel. The baseline score was 185. An advertised
modifier does not identify the actual allocation. The first isolated
trial f03edcd6 scored 184. The back-buffer trace 19ce0ae2 scored 185 in
afesback01 and showed the actual six accepted back buffers. All used
ARGB8888 (34325241) at depth 24, 32 bpp, stride 7680, zero offset and
linear layout. KWin accounted for 11.844 seconds of TFU activity during
the 51.26 second sampling interval.

The earlier rule only tried ARGB with 32-bit visuals. EGL permits a
32-bit config on a depth-24 RGB visual in platform_x11.c. The X11 visual
controls the visible RGB channels. Do not expect the alpha channel to
survive presentation on a depth-24 window.

## Implementation

In Mesa 5040b58efe, dri3_alloc_render_buffer passes SCANOUT even with
explicit modifiers. dri_create_image propagates it to PIPE_BIND_SCANOUT.
v3d_resource_create_with_modifiers then rules out tiling. This can leave
a shared linear image for compositors that sample from tiled resources.

Apply tile.patch only in an isolated Mesa tree after the private Pi
export. The same-screen allocation tries one explicitly shared UIF
back buffer if all of the following hold.

- The unprotected window uses DRI3 multiplane buffers on V3D 7.1.10.2.
- XRGB8888 matches depth 24 or ARGB8888 matches depth 24 or 32.
- The allocation is for a back buffer. A fake front shares this loader
  function but keeps its original flags.
- Both the window and the driver list UIF for this format. A screen-only
  offer is insufficient.

The trial omits the legacy scanout flag for this allocation. A failed
allocation reuses the original flags and modifier list. A subsequent
failure in X11 import or presentation is still an error. The patch does
not modify the kernel, KMS scanout allocation or any advertised limit.

The separate trace.patch applies after tile.patch for diagnostics only.
It reports the exported modifier after the pixmap and fence requests
succeed. Require a nonempty trace with known format, depth, one plane,
stride, offset, dimensions and modifier. Treat a missing or unexpected
line as insufficient evidence. Do not use instrumented builds for timing.

## ARM64 reproduction

Use the matched parent 5040b58efe5f8b3894ef58aafa6b9ea67698f25f
and export.patch de4ef02374f76eb69ad70fbd8f215482aed8a1b53ed455ae50cb00082d8e9234.
The M5 directory under command-build is `command-os/work/alpha21.AUCYGlIV`.
The commands in runner and display build the original stack, patch the
loader, rebuild, reverse both patches and verify the clean source tree.
The compiler also checks the same policy header in C++17. Verify tile.sha
and incoming.sha relative to that directory. The tile.sha digest is
a5f136148a7d3230f4d67704218bdc930c6cc38a714d6d2e0ec17598c21eeb70.
The tile.patch digest is
95d2d8d0838408f02c447229d25cf52fff51c9c30d64f8ab83d13db7bea8f45e.
The earlier export emits one
pre-existing whitespace warning on reversal.

| Object | Before | Trial | Reversed |
|---|---|---|---|
| Gallium | c6068867 | 4c6351b5, trace b2ded938 | c6068867 |
| EGL Mesa | 6ee60462 | 6ee60462 | 6ee60462 |
| GBM | a3647e20 | a3647e20 | a3647e20 |

For the allocation controls set MESA to the patched tree and run from
this directory with a clean scratch working directory for the objects.
Use the Mesa DRM headers from the same checkout. Keep assertions enabled.

```sh
src=$PWD
dri=$MESA/src/gallium/frontends/dri
test -n "$TMPDIR"
cd "$(mktemp -d "$TMPDIR/dri3.XXXXXXXX")" || exit 1
sed -n '/^   if (draw->dri_screen_render_gpu == draw->dri_screen_display_gpu) {$/,/^      free(modifiers);$/p' "$dri/loader_dri3_helper.c" > same-screen.inc
for name in policy fallback; do
    g++ -I. -I"$dri" -I"$MESA/include" -std=c++17 -Wall -Wextra -Werror -O2 "$src/$name.cpp" -o "$name" && "./$name" || exit 1
done
g++ -I. -I"$dri" -I"$MESA/include" -std=c++17 -O1 -fsanitize=undefined -fno-sanitize-recover=all "$src/fallback.cpp" -o checked && ./checked
```

The M5 r27 run used copies of the same inputs in private RAM.
`command-build/fps-window-1221/alphatest1/check.sha` on the host has digest
2a4a1451a2730c2d0b686a9041ade9a88224d6df158a44f3053db0e42600b7a3.
The policy accepted 18 of 7,680 combinations. The extracted same-screen
branch passed 25,600 routes with modeled replies and allocation calls,
including 40 UIF attempts and 20 forced allocation failures. The second
run with undefined behavior checks matched. The mock uses distinct flag
bits to check which flags the code selects. It cannot exercise real
allocation, scanout or XWayland import.

Keep the trial client separate. Require an independent mapping check for
the ES process, the original desktop stack, the unmodified swap workload,
health checks and a comparable pixel check before considering promotion.

## Pixel check

Build compare.cpp on ARM64 with the matching X11, EGL and GLES2 SDK.

```sh
g++ -std=c++17 -Wall -Wextra -Werror -O2 compare.cpp -lEGL -lGLESv2 -lX11 -o compare
./compare --selftest
```

The first r27 build lacked Xlib.h. The M5 command guest built the same
source with the existing GL SDK and passed the three-frame self-test,
21 mutations and five display refusals. The operator input is
`command-os/work/pixel21.sUGmpsSw/p1/compare`, digest
8ab44ac0f5b020523f38e201caaca36041c7c85f6b528ea32b552770c49ca4d7.
The run.sha digest is
83307f450226eaf102b7fa53da53c0088b30f5184eda80f798b15d8c089a3d37.

The hardware mode takes only `--nested`. Use an isolated positive X11
display in the guarded supervisor. Verify the display owner and driver
mappings externally. Require READY, then send G within eight seconds.
Enforce a separate wall timeout for the whole process. The child draws
three distinct 1920×1080 frames with 20 scissored triangles per frame.
For each frame it checks 2,073,600 exact RGBA pixels and two memory
guards before swap. It then checks the RGB channels from XGetImage on
its own window, allowing four polls for the swap to become visible.
Require three ordered FRAME lines, PIXELS_OK, clean diagnostics and
normal exit. The readback checks the X11 image. It does not measure
the physical panel, subsequent KWin composition or frame rate.
