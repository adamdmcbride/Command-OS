# Pi 5 r28 board and USERPTR comparison

This is a private kernel experiment. Nothing in packaging or boot
selection reads this directory. The intended release string is
`7.4.0-rc6-command-pi5-r28-boardup1`. Do not substitute modules from r28,
the standalone USERPTR control, or the earlier offline board build.

## What is being compared

1. Plain r28 is the baseline for the storage, scheduler and queue work.
2. Apply [0003](../../../../../../mesa/pi5/hw/kernel/0003-v3d-userptr-r28.patch)
   with SHA-256 `571c142ee0aa7667f8191b069a76004319bdb208d67697c3d8de9f443cff3545`
   and [board.patch](../board.patch). This is the unmodified combination
   for the CPU comparison. No device job is run with this combination.
3. Apply [joint.patch](joint.patch) last to get the candidate. It depends on
   both inputs. It does not add the independent progress, scanout, Ethernet,
   USB or zsmalloc experiments.

The combined change keeps the existing scheduler and Linux C driver interfaces.
For pinned indirect counts it copies up to 12 bytes from one or two pages,
then rewrites selected 4-byte uniforms. Even an unaligned count crossing
a page is snapshotted before any aliased output. The calculations and bounds
are in bytes for the source and words for the destinations. Distinct objects
release the input before acquiring the output. An aliased object retains
one ownership interval. No extra output mapping is needed for zero dimensions
or all-skipped uniforms.

The kernel still synchronizes the entire pinned scatterlist in both directions.
See the Linux [DMA guide](https://docs.kernel.org/core-api/dma-api-howto.html)
and [page helpers](https://github.com/torvalds/linux/blob/v7.4-rc6/include/linux/highmem.h).
This saves virtual mappings, with no reduction assumed in cache maintenance.
The original non-USERPTR mapping type is preserved. Timestamp copy maps a
shared object once. The submission checks reject read-only query outputs and
active uniform destinations. Failure to map a buffer unwinds cache ownership
and sets the CPU job fence error. The following job observes that error
through r28's existing previous-fence check.

## Reproduce offline

Set `OS` to the Command-OS source root, `K` to a disposable copy of the
private Linux source, `OUT` to an empty build folder, `CONFIG` to r28.config
and `P` to a fresh test folder. Use absolute paths. Require the original
r28 config with SHA-256 `31221eb3125018a977306bc1568f91ad30052b6f7f5e5c751d230aa37947bff4`.
Use ARM64 Linux with Clang/LLD 19, G++ 14 and Rust 1.85.1.

```sh
set -eu
B="$OS/components/pi5/kernel/board/r28/board-io"
D="$B/combined"
U="$OS/components/mesa/pi5/hw/kernel/0003-v3d-userptr-r28.patch"
(cd "$D"; sha256sum -c SHA256SUMS)
cd "$K"
sha256sum -c "$B/base.sha" "$D/gpu.sha"
rustc --edition=2021 -Dwarnings -O "$B/extract.rs" -o "$P/original"
"$P/original" "$K" > "$P/stock.inc"
patch --batch --fuzz=0 -p1 < "$U"
patch --batch --fuzz=0 -p1 < "$B/board.patch"
cp "$B/command_io.rs" lib/
rustc --edition=2021 -Dwarnings -O "$D/extract.rs" -o "$P/extract"
"$P/extract" "$K" > "$P/before.inc"
patch --batch --fuzz=0 -p1 < "$D/joint.patch"
sha256sum -c "$D/changed.sha"
"$P/extract" "$K" > "$P/after.inc"
cd "$P"
sed '/^namespace stock {/,$d' "$B/verify.cpp" > types.inc
for name in compare queues; do
    cp "$D/$name.cpp" .
    set -- -std=c++17 -fno-strict-aliasing -Wall -Wextra -Werror -Wno-sign-compare -Wno-unused-function -mtune=cortex-a76
    g++ "$@" -O2 "$name.cpp" -o "$name"
    "./$name"
    g++ "$@" -O1 -fsanitize=undefined -fno-sanitize-recover=all "$name.cpp" -o checked
    ./checked
done
rustc --edition=2021 -Dwarnings -O "$D/pairs.rs" -o reader
sed 's/^CONFIG_LOCALVERSION="-command-pi5-r28"$/CONFIG_LOCALVERSION="-command-pi5-r28-boardup1"/' "$CONFIG" > pin
cp pin "$OUT/.config"
"$K/scripts/config" --file "$OUT/.config" --enable COMMAND_PI_IO
export KBUILD_BUILD_USER=command KBUILD_BUILD_HOST=pi5-arm64
export KBUILD_BUILD_TIMESTAMP='Sun Dec 20 00:00:00 UTC 2026'
set -- -s -C "$K" O="$OUT" ARCH=arm64 LLVM=-19 KCFLAGS=-mtune=cortex-a76
make "$@" olddefconfig
grep -qx CONFIG_COMMAND_PI_IO=y "$OUT/.config"
grep -v COMMAND_PI_IO "$OUT/.config" | cmp pin -
make "$@" -j9 W=1 drivers/gpu/drm/v3d/
make "$@" -j9 Image.gz dtbs modules
```

Check the release, module vermagic, both Pi 5 DTBs, linked symbols and
compressed image integrity before archiving. Reverse joint, board and 0003
in that order, remove the copied Rust file and check both original manifests.
The original source tree must still match. Keep all artifacts outside Git.

## What the tests establish

The Rust extractor takes the actual C functions from each tree. The C++17
harness supplies CPU models of kernel page mappings, DMA ownership, fences
and buffers. It checks the complete 8 KiB inputs and outputs, including
bytes outside the requested ranges. Faults are injected only in this model.
The test does not exercise pinning, cache hardware, MMU behavior, scheduling,
device interrupts or physical transfer bandwidth.

The separate C++ queue prototypes compare against original r28 routines.
Ethernet first tries a conservative ring bound and falls back to an exact
count when space is tight. USB reuses the endpoint and total packet count
over a multi-TRB transfer. Memory classification collapses two integer
divisions using the existing eleven occupied groups. These are isolated
experiments. Run `./queues --bench > pairs` and `./reader < pairs` in an
exclusive timing window. Repeat three times. The reader checks all expected
sums, order, and 16 pairs per workload after two warmups. Near-full ring
behavior is measured separately. No timing includes the live queue lock,
DMA completion, page faults or a USB device.

## Physical comparison for Operator 02

No launch or boot is requested by this file. Keep the current graphics order,
cooling and recovery gates. The installed kernel lacks the USERPTR interface.
An absent feature is unsupported, never a failed run or a zero time. For
each admitted boot record the kernel and module hashes, interface probe,
DTB, firmware, storage device, CPU and GPU frequencies, effective cooling,
display state, pressure, CMA and error/reset counters. Keep userspace and
the workload fixed across arms. Test current stock against the candidate
on the shared paths. Compare the independent USERPTR-only build to the
combination on pinned buffers. Do not infer a USERPTR speedup from an
ordinary BO comparison.

| Workload | Output and cost to compare |
| --- | --- |
| SD card and optional NVMe, separately | Same verified disposable data set on each device, sequential and random read throughput, p50/p99 latency, errors, CPU time. No raw writes. |
| Ethernet | Same partner, link and payload, both directions, normal and small packets. Track delivered bytes, CPU per packet, drops, retransmits and ring stalls. |
| USB | Same controller, link, cable and device. Check readback and transfer rate for short and multi-TRB requests, CPU time and resets. Keep device traffic separate from the storage trial. |
| Memory and scheduler | Same bounded working set and competing task, checksum, faults and CPU, memory and I/O stall deltas with ../window.rs, wakeup p50/p99 and frame times. No forced reclaim. |
| Graphics | Preserve the separate GPU qualification plan. Compare the same Mesa across kernels first. Check indirect compute and query readbacks, guards, cache handoff, fences, renderer identity and all reset probes before timing. Separately compare the same kernel across Mesa revisions. |

Retain cold runs separately. Alternate the order of matched warm runs
and repeat on independent boots only if approved. Stop on incorrect
output, unknown diagnostics, a reset, thermal or CMA drift outside
the operator's limits, or failed restoration. Retain failed rows and
report all unsupported, deferred and unmeasured paths separately.

## Packaging compatibility

The first staging attempt hit a permission error reading the generated
config. Root had copied it with restricted permissions in the private package, while
the downstream direct-display pass ran as the unprivileged builder.
Keep the build root private, use 0644 for the output config before
packaging and pre-create the empty package directory as the builder so
it can be cleaned up. Do not change the permissions of the source tree
or of any signing inputs.

The M5 reference recipe is `pi-kernel-r27/scripts/c-package.sh` with
SHA-256 `8c01f7c97dae0fef7a406ab8aaac5d6eef3a4c8ccbd3f9df5ce19e3b24691060`.
Its last-hyphen parsing would discard the r28 prefix. Set the private
copy's tag to `r28-boardup1`. Run with the complete release, private source,
build output, a new unoccupied staging path, the matching config and
`pkg-r28` reference, before disposing of the kernel build. Module
installation must be confined to the private staging directory. Match the
image and config byte for byte and check each module's signature metadata
and vermagic. Compare the direct-display DTBs to the two originals from
`pkg-r28` after the HVS edit. The unmodified Kbuild DTBs and loose Kbuild
modules are intermediate artifacts.

Only the complete candidate can be considered for later review. Require
the package's manifest, the same release in config, image, initramfs and
module paths, and the same normalized module file list as r28. Recheck
carrier hook and loop tool. Emulated Cortex-A76 startup can exercise
initramfs and module loading without a disk, network or any real Pi device.
It cannot exercise RP1, display, V3D, host imports or physical cooling.

## Combined validation on the M5

Release `7.4.0-rc6-command-pi5-r28-boardup1` is available for **offline
review only**. Use `~/Developer/command-build/pi-kernel-r27/boardjoint.nwqSyDgE/ready/`
on the M5. The `candidate/` and `results/` folders contain intermediate
outputs only. The source copy was reversed, both original input manifests
were rechecked, and the disposable guest tree was removed. No shared
selection changes, boot selector, staging on the Pi or physical measurement.

| Package record | SHA-256 |
| --- | --- |
| SHA256SUMS | `323e65af41d705ca92440c6c89fdbccc018d1600d77d4e606e5d4a585d2332a9` |
| kernel8.img | `a32aba7e7c83819e5f499ad78da151ac5b68f4533c101c7bc097febc48dea895` |
| initrd.gz | `a79730a1e557f2f83a16f86100582aa7f9343ab5e028f79e8e7006652398949c` |
| modules.tar.zst | `ce2c9e8a0e142c484ab7555b86833202ce1cfc1227dc43eaf33cd4fa68aa8034` |

- Clang 19 linked the kernel. The W=1 V3D check had no V3D warnings.
  Eight warnings came from unmodified unaligned_atomic.c and vrterminal.c.
  Both final device trees match the stock direct-display trees byte for byte.
- The original private packaging job stopped reading a root-owned config
  and its cleanup left eight files. The recovery job verified those files
  before taking ownership only in that scratch directory, then completed
  the original DT steps and cleanup. The original failure remains in
  result.log and package.log. The staging directory had no live users.
- 123 modules matched vermagic and had signer metadata. The first package
  passed QEMU but used 0600 for two built-in indexes in both archives.
  The Rust metadata repair consumes the uncompressed newc stream, checks
  the two exact paths, regular file modes, link counts and trailer, then
  changes exactly four ASCII digits across the two headers. Truncated and
  already-updated inputs were refused. For reproduction, compile metadata.rs
  with Rust 1.85.1, run it between gzip -dc and gzip -n -6 on the original
  private initrd, with pipefail and a fresh output path. Match the same two
  index modes in the module tree and verify every file digest across repacking.
  The final verification compared all 442 release-normalized initramfs entries
  including modes, and all 137 module file paths against stock. No module
  payload changed in the repair.
- Both packaging passes completed three diskless QEMU ARM64 checks with
  networking disabled. The final package reached the probe's normal poweroff,
  premount with the carrier hook and loop utility, and 11/11 selected module
  loads using the appended module archive. See finish.log and ready-review.
  Signature metadata alone cannot establish that all modules will load.
- M5 host and ARM64 Linux optimized comparisons agreed. AddressSanitizer
  and UBSan matched the Linux result. 9,792 indirect cases matched output,
  with 11,220 to 5,610 virtual mappings and exactly 5,610 DMA ownership
  pairs in each arm. The checked path covered 8,064 page reads and 1,836
  writes. Checks included 64 extent rejections, 21 read-only indirect and
  12 read-only query rejections, 24 successful query cases and propagation
  of 5 indirect and 28 query mapping failures. See test.out and asan.out.

## Queue experiments on the M5, December 20

All three alternatives are **userspace prototypes**, excluded from
boardup1. Each optimized build and UBSan replay matched the unmodified
r28 helper in 145,640 Ethernet decisions, 1,634,304 USB remainder checks
and 8,411,150 memory fullness classifications.

The first Ethernet calculation was slower on a nearly full ring.
Apply pressure.patch only to a disposable copy of queues.cpp using
`patch --batch --fuzz=0 -p1 < pressure.patch`. The second version uses the
original path below eight free slots. Otherwise it compares available
byte capacity with the packet size after reserving one slot per possible
split. The upper bound can only accept a packet, never reject it.
The exact original check handles uncertain cases. The threshold is
experimental. The patch does not modify USB or memory classification.

Each row shows the three median paired time changes in percent and
the number of faster pairs across 48. Negative values mean less time.
Three separate samples of 16 pairs were taken in one exclusive timing
window per version, with 1,048,576 calls per arm per pair. The inputs
are deterministic. The Ethernet pressure fixture uses 0–5 free entries.
The USB cost is for 16 TRBs per request. Memory uses 2–128 object slots.

| Path | First version | Second version | Second wins |
| --- | --- | --- | ---: |
| Ethernet mixed | −44.15, −45.36, −44.48 | −44.31, −44.66, −44.39 | 48/48 |
| Ethernet near full | +9.77, +10.74, +9.09 | −1.23, −0.18, −1.87 | 34/48 |
| USB bulk | −45.79, −45.91, −45.68 | −45.71, −45.68, −45.37 | 48/48 |
| Memory groups | −14.53, −14.34, −13.74 | −13.42, −13.52, −13.62 | 47/48 |

Treat near-full results as roughly even. Before kernel inclusion check
the locking cost near saturation, the actual segment lengths, device
quirks and rate of single-TRB requests, allocator workload and end-to-end
throughput. The baseline is the matching r28 source. No operating system
or hardware speedup follows from these CPU-only measurements.

The private M5 directory's verified.sha covers 61 records. SHA-256
`03c55c423e6e2ab34666dac473a54e2aede75ce582adcdd65692fc1b99803ccb`.
The final queue source digest is
`bc62e8f0d401506ea49dc4b848572a96dd0fb8ffff90671614dea71d85f2c04e`.
Both timing turns and the build lease were released. The r27 guest was
left running as found.
