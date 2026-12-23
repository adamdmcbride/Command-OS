# Headless GL and ES pixel comparison

Use the M5 private Linux ARM64 SDK with C++17, GL/glcorearb.h, EGL and GLVND libGL/libEGL. Set GUARD to the unchanged standards-1219/focus/physical-gl source directory from Command-OS. Keep its sources.sha files together including uapi/v3d_drm.h. DEVICE also needs libdrm headers, pthreads and the original probe.cpp. Add the SDK library search flags if required.

```bash
set -eu
(cd "$GUARD" && sha256sum -c sources.sha)
for es in 0 1; do
  c=(g++ -std=c++17 -O2 -Wall -Wextra -Werror -DTEST_ES=$es)
  "${c[@]}" -DREFERENCE next_gl.cpp -lGL -lEGL -o ref$es
  "${c[@]}" -DDEVICE -DVOTE_STAMPS=121 -I"$GUARD" -I/usr/include/libdrm \
    next_gl.cpp "$GUARD/probe.cpp" -pthread -lGL -lEGL -o device$es
done
export LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe MESA_SHADER_CACHE_DISABLE=true
for es in 0 1; do
  timeout -k 2s 25s ./ref$es >ref$es.out 2>ref$es.err
  test ! -s ref$es.err
  grep '^DRAW ' ref$es.out >rows$es
  test "$(wc -l <rows$es)" -eq 121
  grep -E '^PIXEL_PASS reference (gl46|es32|gl45-control) draws=121 pixels=102971 hash=1b7771e3$' ref$es.out
  for fault in flip stale clear; do
    rc=0
    timeout -k 2s 25s ./ref$es --$fault >$es.$fault.out 2>$es.$fault.err || rc=$?
    test "$rc" = 3
    grep '^MISMATCH draw=2 ' $es.$fault.err
    if grep -q '^PIXEL_PASS' $es.$fault.out; then exit 1; fi
  done
done
cmp rows0 rows1
```

Profile 0 requests GL 4.6 core. Profile 1 requests ES 3.2. If llvmpipe only supports desktop GL 4.5, retain the refusal and add -DREF45 to the desktop reference compile only. This changes its GLSL version to 450 and labels it gl45-control. Never override driver capabilities.

The integer texture, draw base, uniform, bit extraction and popcount feed an RGBA8UI target with scissor and fragment discard. Each draw reads all 37 × 23 texels as four unsigned words. The CPU checks every component. Expect 68,516 shaded and 34,455 clear pixels in total. The cumulative hashes at draws 1, 2 and 121 are 62688093, 4a5c7bad and 1b7771e3. Negative runs alter the second readback only. Expect flip at (36,22) channel 2, stale at (4,4) channel 0 and clear at (2,2) channel 0.

DEVICE builds take no arguments and refuse software. For a separately authorized operator only, use one fresh unprivileged process per profile without the reference environment. Require the matching V3D Mesa identity, renderD128, /proc/thread-self/fd and fdinfo, unshare(CLONE_FILES), 364 successful ordered RESET_CHECK lines on one client, and identical DRAW records. Each client sets a 20-second alarm. Keep the outer timeout and independent supervision. READY starts the first two-second observation interval. The last follows final_finish. Check real library mappings, advancing render counters, kernel events and cleanup separately. These are targeted checks only.

## Evidence reader

Compile read.rs using Rust 2021. Its test build exercises corrupted records.
For software reference checks the status file contains a single zero and LF.
The exact Debian ARM64 reference produced ES 3.2 and GL 4.5 core. Preserve
the EGL refusal of the 4.6 request. For either separately supervised Pi run,
supply the actual DRM client number and independent monotonic bounds.

```sh
rustc --edition=2021 -D warnings -O --test read.rs -o test-gl
./test-gl
rustc --edition=2021 -D warnings -O read.rs -o read-gl
./read-gl reference es32 stdout stderr status
./read-gl device gl46 stdout stderr status "$id" "$begin_us" "$end_us"
```

Use es32 for the ES device, gl45-control for the lower desktop reference.
The reader reconstructs every expected cumulative digest, including clear pixels.
The client itself compares each channel. A terminal digest alone is insufficient.
The Pi worker must use normal installed EGL discovery, no profile overrides,
a hardware-only context and a fresh working directory. Log the display provider
and Gallium library by mapped inode as well as renderer string.

For the no-device comparison only, apply trace.patch with patch -p1 to a fresh
copy of next_gl.cpp and compile that copy with -DCOMMAND_EGL_TRACE_ONLY,
-DTEST_ES=0 or 1, GL and EGL. This separate executable requires the DRM shim.
Compare the two sets of 121 numbered traces per profile. On the M5 the shim
reported one unknown DRM parameter 4096 and 122 export failures on each run.
The trace therefore covers shader compilation and GL calls only. No export,
pixel or hardware success can be inferred from it. Stop on any such error on
hardware. Never stage the trace or shim.
