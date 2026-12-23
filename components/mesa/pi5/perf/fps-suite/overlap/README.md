# V3D tile store overlap trial

The private G library uses Mesa's existing V3D double-buffer path to let the
tile renderer start another tile while the GPU writes the last one. Its
extra binning cost could also make performance worse. Real scene eligibility
and FPS need measurement. The [last measured build](../lift/PAIRED.md)
scored 335 against 428 stock.

## Scope

Apply [tilestore.patch](tilestore.patch) after the [F build](../compact/README.md).
Only the diagnostic build adds [tileseen.patch](tileseen.patch). Reverse in
the opposite order. Do not combine this with another full Mesa export.

The C++ predicate selects a 7.1.10.2 device, one cleared tiled 2D
color target with 8-bit UNORM RGB and A/X, each dimension from 512
through 4096, and a color-only store. It excludes multisampling,
loads, transform feedback, windowed tiling and excess geometry.
The draw code checks the 2048-vertex per-draw cap including instances,
the existing shader restrictions and indirect draw exclusion. The
aggregate cap is 64 draws and a geometry score of 200000. For these
jobs only, a positive fragment score can qualify. Existing explicit
Mesa debug behavior remains separate. No debug option is needed here.

The policy changes tile dimensions before command list submission via
the existing Mesa helper. No shader source, swap interval or workload
edits. A depth store or large mesh can prevent activation, even when
the same shader in a one-triangle probe takes the new path.

## ARM64 evidence

Under M5 command-os/work/improve21.JS9JNtYM, the tilestore.sha digest is
`3b4c09da06b0d606ea589725d1893fd90fc99e2f2bbeeb89563726920007ec47`.
d26 has the three libgallium-27.0.0-devel.so builds.

| Directory | Role | SHA-256 |
|---|---|---|
| compact | F control | 94d3d6e049fa1ab4a5c8405a1d882e54105f03214d820bdc7b816b59d06df659 |
| overlap | G | faafc5714d73c5439b6c2b327dfb8928a93a977957108b7d8b11a3f59deacd6b |
| observe | G with stderr trace | e5a30907251f3db65af5f16b5684a061c69e336577d07030308b8588662daa1d |

All three used the same 16 dependencies. EGL and GBM stayed unchanged.
The build reproduced F, then reversed to 94323c63 and c6068867.
d27/d28 passed selection and simulated submissions, then stopped on
software provider setup. d29 used the separate verified Debian software
libraries in a temporary mount namespace and completed the reference.
The VM was left running with private mounts removed.

* Apply tileprobe.patch to ../roots/probe.cpp. All 28 compiler probes
  at 1080p picked 64×32 tiles in the trace. After separating that line,
  compiler statistics were identical for F, G and the trace. The probes
  draw one cleared triangle per program using the no-device shim.
* d29/sweep (75496 bytes, SHA-256
  `57476900ffe907b13a8701b562a2816e994d6812cacef6406281823f05bddddd`)
  is the only new client for supervised nested display use. It adds
  color clears and flushes halfway through frame three. The candidate
  must preserve the first ten rectangles across that split.
* storelab.patch is a separate off-device comparator. Never deploy it.
  Its --packets run only submitted commands to a mock and checked the
  driver's choice. The trace recorded 20, 20, 10 draws and no extra
  overlap on reload. Its --reference run used llvmpipe 25.0.7 with
  LLVM 19.1.7 and matched all 6,220,800 RGBA pixels with guards.
  This does not prove V3D output.
* The log reader rejected a missing trace, wrong pixel count, wrong
  ioctl, nonzero load, swapped evidence type and failed exit code.

## Replay

In a fresh folder, set SRC to this folder, TREE to the patched Mesa
tree, and D26 and D29 to the two retained result directories.

```bash
set -eu
c++ -std=c++20 -Wall -Wextra -Werror -O3 -I"$TREE/src/gallium/drivers/v3d/patches" "$SRC/storetest.cpp" -o select
./select
rustc --edition 2021 -Dwarnings --test "$SRC/store_read.rs" -o checks
./checks
rustc --edition 2021 -Dwarnings "$SRC/store_read.rs" -o read
./read "$D26" "$D29"
cp "$SRC/../dri3/compare.cpp" "$SRC/../roots/"{inspect.cpp,reference.hpp} "$SRC/../refine/sweep.hpp" .
git apply "$SRC/../refine/sweep.patch"
mv compare.cpp check.cpp
git apply "$SRC/storecheck.patch"
g++ -std=c++20 -O3 -Wall -Wextra -Werror check.cpp -lX11 -lEGL -lGLESv2 -o sweep
./sweep --selftest
```

Use the owner's isolated display, process mappings, timeout, READY/G,
and health checks. Require all three RGB/X11 and RGBA reads, the
65,536-word arithmetic test and all 67,108,864 sweep words before
timing. Trace only under separate review. Keep the installed desktop
provider. Compare F and G with the same boot and unchanged [11
scenes](../es.argv) using clean libraries, and retain all scene losses.
No device installation is part of these controls.
