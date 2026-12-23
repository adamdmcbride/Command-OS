# Pi 5 r28 with standalone V3D USERPTR

The r28 image identified in the [driver notes](../README.md) lacks the
private V3D host pointer interface. This experiment isolates the existing
kernel patch from the separate scheduler and board changes. It gives the
candidate a unique module release. No installed files or boot selection
were changed.

## Build inputs

* Start with a disposable copy of plain r28. Check the six paths in
  `base.sha` at the Linux source root. Five are patched and the sixth
  guards the unmodified scheduler.
* Apply only `components/mesa/pi5/hw/kernel/0003-v3d-userptr-r28.patch`
  from Command OS with `patch --batch --fuzz=0 -p1`. Its SHA-256 is
  `19f54fff0b088b620cdf99d9d50ab174d5cc5db672c6503b80d6bb254c99c46c`.
* Start from r28.config SHA-256
  `31221eb3125018a977306bc1568f91ad30052b6f7f5e5c751d230aa37947bff4`.
  Change only CONFIG_LOCALVERSION to `-command-pi5-r28-userptr1`.
  Require olddefconfig and the finished build to preserve that file.
* Use an empty output directory, ARCH=arm64, LLVM=-19,
  KCFLAGS=-mtune=cortex-a76, KBUILD_BUILD_USER=command,
  KBUILD_BUILD_HOST=pi5-arm64 and KBUILD_BUILD_TIMESTAMP set to
  `Sun Dec 20 00:00:00 UTC 2026`. After olddefconfig build
  `W=1 drivers/gpu/drm/v3d/` then `Image.gz dtbs modules` with nine jobs.
  Check the V3D warnings, the ioctl symbol in System.map, both Pi 5 DTBs
  and each module's vermagic. Reverse the patch and verify base.sha
  against both the disposable copy and the untouched source.

## ARM64 capability reader

Copy the patched include/uapi/drm/v3d_drm.h to r28_userptr.h beside a
scratch copy of caps.cpp. Its header SHA-256 must be
`a83a68d8ca2b01a7efdb20e6b178a83c386dbeb11c1505256e57d2adb2302250`.

```sh
g++ -std=c++17 -Wall -Wextra -Werror -O2 -I/usr/include/libdrm caps.cpp -o caps
./caps selftest
```

M5 `binary1219.pHGnNBwD/cap1.captest` produced caps SHA-256
`2439baa5dd4a54a0facbcf1a138af1dfc24974ac5a784a50d91853550d612b06`.
With /dev/dri absent, the self-test accepted both synthetic profiles,
rejected 60 damaged readings and rejected the opposite profile in each
case. An unknown command returned status 2. The live modes have not run.

For a later operator check, verify the actual boot image independently.
The plain profile expects EINVAL at parameter 256. The userptr profile
requires a successful response with value 1. Both modes require V3D on
renderD128, inspect 15 parameters including reset counters before and
after, and submit no GPU jobs. The priority mask at 4096 is independent
of USERPTR. A successful query alone cannot qualify a buffer import.

## M5 results

The isolated r27 builder produced release
`7.4.0-rc6-command-pi5-r28-userptr1` at
`~/Developer/command-build/pi-kernel-r27/userptr1220.Es9VnTpJ/results`.
The only config difference was CONFIG_LOCALVERSION. The 27,279,678 byte
image passed gzip verification. System.map had one v3d_userptr_ioctl.
All 123 module version strings matched. V3D produced zero warnings.
The full build reported six C23 warnings in unaligned_atomic.c and two
unused-code warnings in vrterminal.c. The W=1 pass also reported that
rustfmt was unavailable three times. Both source checks passed after
reversal, the disposable tree was removed and the VM remained running.

Verify the two manifests in the parent directory and the six outputs
inside results. SHA-256 digests follow.

```text
e0c1340ad7c6b3bb421e1a0e0e1b8b3d53900a8f554f6ecd323d018c91884fe7  Image.gz
54b537ebdcae9b53914072824ed39beab52c4a78031f08d45c429f0c516d7521  bcm2712-d-rpi-5-b.dtb
06e818382f6996ba3a83da5f7e482506471ee565e60f52e17b7368daa11feb29  bcm2712-rpi-5-b.dtb
37c698748b564cc9197ccaa556fb11c2b4306f89ac49fe8d01f941e6d4329619  config
cb19920a694f9b8fa294bf06714f6b84b806ef072b6bf372c8cd64dee769ae29  kernel.release
904cdd805b41c6835a4b1a998ae0c9a436547cdafb7f5a8e2e43de05d0ab3482  modules-build.tar.gz
9af1a1ff2593fecab208445368a4049fabfab0fcf5ed8bf2e1aeb93ce9749d4d  results.sha
54280c57c3dcfcb4fa226f03e9c1327b0b9c3c74a385d063bc77e2ddfb68e468  inputs.sha
```

These are build outputs. The module archive contains the original .ko
files from the build tree. It has not gone through module installation,
signing or integration with an initramfs. No hardware test used them.
Before a trial, review the combined board changes separately, including
CPU mappings of shared objects, read-only destinations, failed mappings
and cache synchronization. Package for the exact release and verify the
recovery path with the operator.

A later runtime test needs the checked kernel identity and capability
profile, a real V3DV extension query, and both CPU-to-GPU and GPU-to-CPU
transfers on imported pages. Compare the required padded allocation,
actual bytes after cache maintenance and fence completion, reset counters
and cleanup. Keep indirect usage excluded by the driver policy.
