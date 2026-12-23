# V3DV host allocation transfer

Private source for the isolated ARM64 operator. This directory alone does
not authorize any hardware work. Use the same reviewed staging, dependency,
boot, reset, cooling, lock and independent restoration checks as dynamic
texel. The existing /run/command-clear40 mount is exclusive to one client.

## Rebuild and negative checks

Start in this directory on an isolated ARM64 Linux builder without DRM.
Use the pinned libvulkan1 and libvulkan-dev 1.4.309.0-1 packages.

```sh
set -eu
sha256sum -c source.sha256
scratch=$(mktemp -d)
mkdir "$scratch/uapi"
while read -r digest file; do
    case "$file" in
        */uapi/*) cp "$file" "$scratch/uapi/" ;;
        *) cp "$file" "$scratch/" ;;
    esac
done <source.sha256
cd "$scratch"
c++ -std=c++17 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers -I/usr/include/libdrm device.cpp probe.cpp -pthread -l:libvulkan.so.1 -ldl -o device
c++ -std=c++17 -O2 -Wall -Wextra -Werror read.cpp -o reader
./reader --test
./reader --expected > expected.bin
./reader expected.bin
rustc --edition=2021 --test receipt.rs -o receipt_tests
./receipt_tests --nocapture
rustc --edition=2021 -O receipt.rs -o receipt
sha256sum device reader expected.bin
test ! -e /dev/dri
rc=0
./device || rc=$?
test "$rc" = 64
```

Require 332 mutations refused. The CPU oracle uses explicit little-endian
packing and additive progressions. This covers the expected stream only.

## Runtime contract

Use the matching protected client, private clean driver and icd.json
as independently hashed and pinned by the operator. No other client,
interposer, instrumentation, feature override or layer may be present.
Require a fresh empty writable cwd, read-only stage, UID and GID 1000,
VK_DRIVER_FILES=/run/command-clear40/icd.json and only the V3D render node. The isolated process must also be able to
open /dev/udmabuf read-write. The driver uses it to determine availability
of memory type 2. Stop if that access cannot be provided within the
approved isolation.
The host extension requires a compatible kernel and cached memory type.
An unavailable extension or an incompatible mask stops before import.
A no-device shim cannot establish these properties.

The host allocation path uses bit 2. The coherent path uses bit 0.
Both compare maintenance4 and actual buffer requirements including the
64-byte TFU readahead. Host allocation rounds the padded requirement up
to the confirmed page size. Both mappings remain live until all fences
complete. Each destination begins with the bitwise inverse of the data.
The return transfer inverts the actual preceding coherent readback.
Both directions clean the host mapping before transfer. After a transfer
into imported pages the client invalidates that mapping before reading.
Each of ten fences has a three-second timeout. The whole process has a
45-second alarm.

Observe both two-second CLEAR_READY and CLEAR_OBSERVE windows. Require
TFU time growth on the logical client, unchanged TFU on the original
physical client, 33 ordered HOST_TFU rows, 31 accepted zero RESET_CHECK
rows for one logical client, ten HOST_COPY rows, HOST_PASS and exit zero.
Retain all diagnostics. Check words.bin with the independent reader and
compare to expected.bin. The expected size is 655360 bytes, five pairs of
65536-byte transfers. A reader pass alone cannot establish real execution.

The separate transcript verifier requires the following arguments. Use
externally observed identifiers, lower and upper monotonic times in
microseconds and the unmodified stdout, stderr and status files.

```sh
./receipt stdout stderr rc "$physical_id" "$logical_id" "$lower_us" "$upper_us"
./reader words.bin
cmp expected.bin words.bin
```

The pinned 4 KiB profile expects 65,792 bytes for each buffer, rounded
up to 69,632 bytes for the host allocation. The coherent buffer must
offer mask 5 and the imported buffer must offer mask 4.

## Provenance

Sources from Command-OS 0ec2d1c8c97c2821ac582f4cfbf2d5de24ec334c under
components/mesa/pi5. The hardware guards and stage derive from
vk14/regressions/uniform-buffers/readback and
perf/bundle/standards-1219/focus/texel. The local observer and probe read
drm-engine-tfu instead of the compute counter because these commands
use the 7.1 raster copy path. Keep the production guard sources intact.
The host property checks and round trip derive from focus/defaults/vk/
host_gate.cpp, host.patch and vk14/tools/hostptr.c. Use only the corrected
host path after separate kernel and driver review.
