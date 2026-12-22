# Bounded read comparison on ARM64

Use this with the [boardup2 CPU and memory probe](../combined/internal-index/README.md).
These tools do not install anything. The C++ program only opens one existing
regular file read-only. The Rust generator sends the test pattern to stdout.
On the Pi only run the read client, under the existing hardware owner.

## Reproduce in a disposable Linux guest

Use an unprivileged ARM64 account, a new private workspace with enough
space, and an ext4 filesystem that reports direct-I/O alignment.
`D` is the absolute source directory. Keep stdout and stderr separate.

```bash
set -euo pipefail
umask 077
(cd "$D"; sha256sum -c SHA256SUMS)
g++ -std=c++20 -Wall -Wextra -Werror -fstack-protector-strong -D_FORTIFY_SOURCE=3 -fPIE -pie -Wl,-z,relro,-z,now -O2 -mtune=cortex-a76 -s "$D/aligned.cpp" -o reads
rustc --edition=2021 -O -C strip=symbols -Dwarnings "$D/stream.rs" -o stream
set -C
./stream fixture >file
chmod 0400 file
echo 'f54dc26e7c49af1523af56f1573a7d8d4655e5d98200046def6fb05d9ef68550  file' | sha256sum -c -
sync -f file
dev=$(stat -c %d file)
ino=$(stat -c %i file)
for mode in buffered direct; do
  timeout 18 ./reads "$mode" file "$dev" "$ino" >"$mode.out" 2>"$mode.err"
  test ! -s "$mode.err"
  ./stream "$mode" "$mode.out"
done
```

For a sanitizer run use `-O1 -fsanitize=address,undefined -fno-sanitize-recover=all`
in place of the optimization, tuning and strip flags. Keep those timings out
of comparisons. On the M5, io.U7Z498yG/io2 passed both paths with GCC 14
and again with sanitizers. Negative cases covered nine bad inputs, fourteen
bad reports and the tmpfs direct-I/O refusal. The first prototype allowed
tmpfs to accept O_DIRECT. The current client requires STATX_DIOALIGN and
checks address, offset and length alignment. Actual RAM and drive caches
underneath a filesystem remain possible. A direct read does not prove
that bytes reached physical media.

The retained private M5 directory under ~/Developer/command-build/pi-kernel-r27/
is io.U7Z498yG. Its 26 records have manifest SHA-256
`01863e79fd4b8d3b220d13d5a28177a20351598763ffdf8e0f6bf64c53616fda`.
Use io2.out/reads SHA-256
`38e09444dbe9e7179832a2f2225e23c8e47ddda17a062e2cb6548bfa276d09c6`
only after independent review of the executable and the target.

## Device comparison

* Require independent approval and an existing dedicated 16 MiB fixture
  with that digest, one hard link, owned by the unprivileged worker in
  mode 0400. Verify the mount, backing device and exact device/inode pair
  externally before and after. Keep unrelated files, raw devices, boot
  and recovery media, home images and cloud data out of the test.
* For USB, record RP1 controller, port, cable, receiver, negotiated speed,
  protocol (UAS or bulk-only), max packet and storage cache settings.
  Keep those fixed. For local storage label each filesystem and any loop
  backing separately. An external USB result cannot establish SD speed.
* Compare stock r28, boardup2, then stock r28 under identical conditions.
  This needs separate approved boot windows. Both have stock USB code.
  A USB optimization requires a distinct matched kernel differing only in
  USB code and the required release identity. Keep the same desktop,
  memory pressure, clocks, cooling, idle CPU, I/O and power conditions.
* One witnessed client at a time. Use an external 18-second limit in
  addition to the 15-second internal deadline. A kernel I/O wait may
  block cancellation. Stop on timeout, device or mount changes, alarms,
  disconnects, resets, I/O errors or nonzero exit. Preserve the trace
  and require verified cleanup. Never clear caches or change policy.
* Each process checks every word on three sequential passes over the same
  file, at 4 KiB, 64 KiB and 1 MiB per request, queue depth one. For each
  mode record at least three complete processes per arm. Separate direct
  and warmed buffered readings. Digest verification already warms cached
  files. Keep raw transcripts for the Rust reader and independent identity
  records for the controller. Report median bytes/read time, elapsed time,
  process CPU including validation, p50 and p99 request latency and worst
  time. With only sixteen 1 MiB reads per process p99 equals maximum.

## Other board checks

The CPU probe uses 12,288 thread handoffs and six pairs of linear and
permuted 16 MiB reads. Compare complete adjacent runs and include kernel
identity and load. On the M5 the [original helper study](../README.md)
measured the SD clock selection and scheduler arithmetic at −95.37% and
−27.00% time. These measurements cannot predict card or scheduler speed.
[Follow-up](../queue-integration/README.md) results for mixed Ethernet
descriptor counts were −37.78% GCC and −42.96% Clang. The queue experiment
also lowered the time for memory fullness classification by 14.42% and
33.83%. Those two changes are absent from boardup2.

Ethernet needs an approved, isolated wired peer with spare capacity.
Check the same physical link, route, MTU, duplex and negotiated speed
on both ends. Use a single stream in each direction in separate bounded
windows. Capture delivered bytes, CPU, retransmits, errors, drops and
latency under load. Keep control traffic independent. Do not substitute
loopback for the NIC. Compare pressure stalls, reclaim, swap and CMA
counters passively around the same workload. Avoid induced memory pressure
on the user system. The memory probe alone cannot exercise compressed swap.
