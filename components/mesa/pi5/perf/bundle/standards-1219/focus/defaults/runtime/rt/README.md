# Private V3DV ray traversal check

The shader triplet is byte-identical to the offline pipeline check in
../../vk. The triangle geometry and single identity instance follow the
approach in Command-OS components/mesa/pi5/vk14/tools/rtpipe.c. The protected
client uses the unchanged provider and reset guards from the uniform readback.
No executable requests feature or version overrides. Preserve the existing
hardware hold and separate admission and cleanup review.

## Build in a fresh ARM64 Linux scratch directory

Start in this directory with the libdrm SDK, libvulkan-dev and libvulkan1
1.4.309.0-1, and the default-enabled private candidate.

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
for s in rgen rmiss rchit
do
    glslangValidator -V --target-env vulkan1.2 --vn "code_$s" -o "$s.h" "test.$s"
done
flags="-std=c++17 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers"
g++ $flags -I. -I/usr/include/libdrm device.cpp probe.cpp -pthread -l:libvulkan.so.1 -ldl -o device
g++ $flags -I. trace.cpp -pthread -l:libvulkan.so.1 -ldl -o trace
g++ $flags -I/usr/include/libdrm pintest.cpp -pthread -o pintest
./pintest
rustc --edition=2021 --test receipt.rs -o receipt_tests
./receipt_tests
rustc --edition=2021 -O receipt.rs -o receipt
rustc --edition=2021 -O read.rs -o reader
./reader --selftest
./reader --expected >expected.bin
```

## Evidence

Only use trace in an isolated no-device Linux environment with the pinned
V3D no-op shim and an absolute private loader manifest. It records ten command
buffers, including two acceleration structure builds in the first one.
It never submits work. Require ten RECORDED rows with submitted=0 and the
SHIM_RECORD_ONLY terminator. It cannot produce words.bin. The previous
driver with opt-in RT should refuse before recording when defaults are used.

The hardware executable uses /run/command-clear40/{device,driver.so,icd.json}
with the existing read-only identity checks and requires renderD128.
An independent parent must verify hashes, loader and providers, absence of
layers and overrides, the staging directory, custody, thermals, memory,
external counters, kernel events and cleanup. Never stage the shim or trace.
The first command builds the BLAS and TLAS with explicit barriers, then
traces. All ten commands must complete with a signaled fence within 3 seconds
each. Retain the 45-second outer client alarm. Require ten CASE records and
31 successful reset checkpoints for the same submitting DRM client.
Check both the transcript and the binary artifact independently.

```sh
./receipt stdout stderr rc "$submitting_id" "$lower_mono_us" "$upper_mono_us"
./reader words.bin
cmp expected.bin words.bin
```

Ten rows each have 192 little-endian 32-bit words. The middle 64 words
alternate four hits and four misses, repeated eight times. At y=1/4 the
triangle interior is -1/16 < x < 7/16. Every eighth-unit x sample is away
from the edges. Both 64-word guards must retain the per-row sentinel.
These checks cover one opaque triangle, a primary ray, one hit shader
and one miss shader. They do not establish general RT conformance.
