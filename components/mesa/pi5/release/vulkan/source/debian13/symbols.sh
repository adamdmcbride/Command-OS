#!/bin/sh
# symbols.sh LIBDIR > symbols.txt     the exported names of Debian 13's arm64 libraries. LIBDIR: usr/lib/aarch64-linux-gnu of the unpacked packages (sources.txt); NM=llvm-nm where nm can't read ELF
for l in libdrm.so.2 libz.so.1 libzstd.so.1 libxcb.so.1 libX11-xcb.so.1 libxcb-dri3.so.0 libxcb-present.so.0 libxcb-xfixes.so.0 libxcb-sync.so.1 libxcb-randr.so.0 libxcb-shm.so.0 libxshmfence.so.1 libwayland-client.so.0 libudev.so.1 libexpat.so.1 libstdc++.so.6 libm.so.6 libgcc_s.so.1 libc.so.6 ld-linux-aarch64.so.1 libdisplay-info.so.2; do
 [ -e "$1/$l" ] || { echo "no $l" >&2; exit 1; }; echo "$l -"; ${NM:-nm} -D --defined-only "$1/$l" | awk -v l=$l '{print l, $NF}' | sed 's/@@/@/' | LC_ALL=C sort -u; done
