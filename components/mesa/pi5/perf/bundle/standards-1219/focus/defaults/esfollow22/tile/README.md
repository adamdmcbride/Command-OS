# Pi DRI3 tiled buffer metadata check

Use checked.patch immediately after fps-suite/dri3/tile.patch in a
private Mesa copy. Keep this experiment separate from the installed
driver and any runs using the earlier patch alone.

The loader source in the clean 5040b58efe readback and the M3
claude-vk14-ref/mesa-main tree had the same SHA-256, 189df1e6de2836661527ce6c02807892bdf5b20b70f73ce741ed9d6f8c6f028d.
The file after tile.patch had digest e6a7ccf645bf77afe720c00d191ad593a9572669e963046280adf5bb8bdabad5.
The revised file had digest fa4f60955228ae985bdaf79b4c667aebac4598bf928bfccc62c1e22804961ee9.
Reversing checked.patch restored the earlier tiled file exactly and
reapplying reproduced the revised digest.

## Problem

The earlier tile selection falls back if creation returns null.
After successful creation, a failed modifier lookup later sets the
modifier to INVALID and selects the legacy X11 pixmap call. That call
cannot specify explicit UIF. The old modifier helper also assumed the
second driver enumeration succeeded. In the current V3D code, the
normal resource_get_param path returns the expected metadata. No real
driver query failure or incorrect physical pixel has been observed
in this review.

The new path verifies the actual plane count and both modifier halves
before producing file descriptors. On success it uses that confirmed
layout for the unmodified export and X11 submission code. It performs
a single set of queries. On failure it releases the new image while
the original flags and modifier list remain available, then attempts
the ordinary allocation once. A failed or inconsistent capability
query supplies no evidence of support. That check also applies to the
original modifier selection on other GPUs. The modifier reader now
checks the high word before consuming it, and checks the low word only
after a successful high word. It preserves the implicit path for
ordinary buffers with unavailable metadata.

## Build the control from a disposable patched Mesa tree

Use a clean working directory. Set SRC to the directory with checked.cpp
and MESA to the reviewed source tree after applying both patches. Keep
the existing policy.cpp and fallback.cpp tests on the original tile
patch separately. checked.cpp supplies new mocks for the additional
query and destruction calls. These are the exact extraction commands.

```sh
set -eu
dri=$MESA/src/gallium/frontends/dri
H=$dri/loader_dri3_helper.c
sed -n '/^has_supported_modifier(struct loader_dri3_drawable /,/^\/\*\* loader_dri3_alloc_render_buffer/{ /^\/\*\* loader_dri3_alloc_render_buffer/!p; }' "$H" > modcheck.inc
sed -n '/^   if (draw->dri_screen_render_gpu == draw->dri_screen_display_gpu) {$/,/^      free(modifiers);$/p' "$H" > same-screen.inc
sed -n '/^   if (explicit_uif ||$/,/^      num_planes = 1;$/p' "$H" > planes.inc
sed -n '/^   buffer->modifier = explicit_uif ?/,/dri3_export_modifier(pixmap_buffer);$/p' "$H" > modifier.inc
c++ -std=c++17 -I. -I"$dri" -I"$MESA/include" -Wall -Wextra -Werror -O2 "$SRC/checked.cpp" -o checked
./checked
c++ -std=c++17 -I. -I"$dri" -I"$MESA/include" -Wall -Wextra -Werror -O1 -fsanitize=address,undefined -fno-sanitize-recover=all "$SRC/checked.cpp" -o sanitized
./sanitized
```

The fixture models ARGB on depth 24. Expect 20,480 routes, 6 explicit
successes, 60 retries including 30 failed fallbacks, 24 denied
capability probes and 320 null replies. The original list and flags
are compared even when the second attempt fails. Destruction order,
query counts, and disposal of modeled replies and arrays are checked.
UIF-only offers need not yield a usable ordinary scanout image.
The controlled scanout failure covers that result. A successful mock
allocation does not imply the V3D allocator accepts a UIF-only scanout.

Keep real FD export, pixmap creation, presentation, EGL pixel readback
and performance as separate physical gates. No attempt is made to retry
once any FD has been exported or X11 requests have been sent.
