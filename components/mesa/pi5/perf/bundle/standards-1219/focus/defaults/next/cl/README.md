# Two-queue OpenCL regression on the installed Rusticl stack

A separate hardware process uses the normal boardup3 ICD and the system
OpenCL loader. Earlier command-cl31 builds used an isolated driver.so.
Those binaries are incompatible with this test. The new client requires
the installed entry library, the Rusticl implementation and seven support
objects at their original paths. Use only the matching device-default.cpp.

## Rebuild

Set GUARD to standards-1219/focus/physical-cl in the same OS tree and use
a Linux ARM64 SDK with OpenCL 3 and libdrm headers.

```bash
set -eu
(cd "$GUARD" && sha256sum -c source.sha)
c=(g++ -std=c++17 -O2 -Wall -Wextra -Werror -I"$GUARD" -I/usr/include/libdrm)
"${c[@]}" guards.cpp -o guards
./guards
"${c[@]}" device-default.cpp -pthread -l:libOpenCL.so.1 -ldl -o cl-default
"${c[@]}" -DCLCHAIN_SOFTWARE software.cpp -l:libOpenCL.so.1 -o reference
rustc --edition=2021 -O --test read.rs -o check-reader
./check-reader
rustc --edition=2021 -O read.rs -o read-chain
rustc --edition=2021 -O cpu.rs -o cpu
```

Use a private CPU-only ICD in a no-DRM fixture for the software check. The
M5 used the Debian Rusticl and LLVM builds pinned in nextgc1-run.root,
RUSTICL_ENABLE=llvmpipe and LP_NUM_THREADS=2. Require clean stderr on two
successful runs, then check both complete outputs with ./cpu cpu1 cpu2.
The software reference shares the actual kernel and four-event chain with
the device. It exercises neither device queue modes nor GPU reset counters.

## Hardware contract for the operator

* Independently pin each path and digest before and after the run, including
  the native OpenCL loader 146ae024, ICD manifest 60d4f6fb, command-rusticl.so
  b8f4214d, libRusticlOpenCL.so.1 c309f765 and every supporting library. Use
  the full owner records b3default01/body.in and the live system inventory.
  Preserve UID 0 visibility in the isolated process. Do not reinterpret
  unmapped owners as root. Check all system dependencies separately.
* Stage only the client as /run/command-cl31/device, UID 1000 mode 0555 on
  an executable read-only mount in a nonwritable directory. Require real and
  effective UID/GID 1000, renderD128, empty writable working directory and
  the original root-owned read-only mounts. Set MESA_SHADER_CACHE_DISABLE=true
  in a clean environment. Do not set LD_, RUSTICL_, OCL_ or version overrides.
* Expect the loader before discovery and all nine private objects after it.
  The entry has no code and needs a readable mapping. Check its identity and
  the executable segments of the other eight. Check one GPU client with
  independently increasing CSD, fresh telemetry and no resets or kernel faults.
* Allow the four queue modes twice before READY. For each of ten tags, queue A
  runs a 64-item kernel and queue B writes a nonblocking 320-byte pattern.
  B copies 288 bytes after both events. A reads the complete destination
  after the copy. Both producers flush before cross-queue consumption.
  Every event must have the correct queue, context, type and completion.
  This does not measure concurrency.
* The two 2-second sampling windows begin at CL31_READY and CL31_OBSERVE.
  Counts of stdout/stderr lines are 9/0, 30/30 and 31/31 on exit. Keep the
  45-second client alarm and an independent supervisor. Require a successful
  exit, exact 800-word readback including 160 guard words and 31 zero resets.

```sh
./read-chain words stdout stderr status "$drm_id" "$begin_us" "$end_us" "$first_csd_ns" "$last_csd_ns"
```

The status file must contain 0 and LF. The device reader rejects CPU records.
map.cpp is restricted to no-device ELF checks in a disposable Linux root.
It never qualifies the board's OS loader or GPU. Do not stage it.
