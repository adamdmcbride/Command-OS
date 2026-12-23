# Host transfer accounting and OpenCL rebuild recovery

These private development tests ran on the M5 in an isolated ARM64
Linux guest without a DRM device. They add evidence for the
[existing host test](../host/README.md) and
[Rusticl changes](../../README.md). Neither the operator payloads nor
the selected driver changed. No test here authorizes a Pi boot.

## What to collect on the Pi

If the host test is admitted, preserve the raw V3D fdinfo counters in
both held windows for every descriptor of both identified clients.
Keep the original observations and add the job count in jobs alongside
the TFU time in ns. The [Rust reader](transfer/README.md) checks that
only the logical client gained ten completed TFU jobs. It supplements
the existing reset, mapping, timing and 655,360-byte readback checks.
Any discrepancy needs inspection before interpreting a hardware result.

## What the M5 checked

* [Vulkan recording](transfer/transfer.cpp) used the same copy order,
  offsets and barriers with two ordinary coherent buffers. Ten 65,536-byte
  copies generated ten jobs. At 65,540 bytes each copy gained one more
  job at offset 65,536. Both shapes required 65,792 bytes per buffer.
  Two recordings of each shape matched byte for byte. The C++ reader
  rejected 418 altered records or incorrect shape selections. These
  were command recordings only, with no host import or submission.
* [Counter replay](transfer/jobs.rs) passed four test groups. The existing
  receipt reader and the new reader accepted the same synthetic 49-line
  transcript, three aliases across two clients, 31 clean reset samples
  and a 130 ns logical TFU time increase. Replacing the ten-job increase
  with 9, 11 or 20 failed. These are synthetic numbers.
* [OpenCL rebuild](rebuild/README.md) recovered twice on the same-program
  sequence after a simulated export failure. The program published no
  kernels during the failure. Each third build published only the new
  one-argument kernel. No GPU dispatches or readbacks were performed.

## Reproduction records

On M5 use the private directory
`~/Developer/command-build/command-os/work/binary1219.pHGnNBwD`.
Verify each manifest below with `shasum -a 256 --quiet -c FILE` in that
directory. Each recipe needs fresh private output paths, the normal
shared build lock and the existing isolated SDK. Keep the recorded
paths read-only. The guest was left running as found with temporary
mounts removed. The 118 entries are receipt checks, not graphics cases.

| Manifest | Entries | SHA-256 | Recipe and results |
| --- | ---: | --- | --- |
| tfu20a.receipts | 40 | 7eb33bcfa6c20be4de2a4cce3c8ef9316d3dbedc5a1521b4a636c38417b90b8c | tfu20a/route, tfu20a-run.route |
| jobcount20.receipts | 7 | 277e7dd22dc20ddebb4590708ab2f4baf0ce69665f9978a529fd780ce7938fc6 | hostjobs/counters, jobcount20.counters |
| reuse20a.receipts | 71 | f5afc249ac955ad5d79a6d18604e4233ec7ea44ce6a12cc4936ff076efbbad6c | rebuild20a/same, reuse20a.same |

Run `shasum -a 256 --quiet -c SHA256SUMS` here to verify these sources.
See `sources/pi5-hardware-2026-12-20.md` on the integrated OS branch
for the separate r28 physical tests.
