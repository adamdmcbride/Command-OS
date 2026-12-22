# xHCI bulk transfer timing on r28

This isolated experiment addresses the [short transfer slowdown](../usb-short/README.md).
The unmodified r28 bulk caller checks the final block after the possible
bounce adjustment. Its more_trbs_coming argument is false when the end
has reached the total. The optional zero packet is queued separately.
Testing for a full-length block again in this path is redundant.

The first prototype used a new bulk-only routine with a fallback to
the original on older hosts. It regressed legacy transfers by 81.00%
with GCC and 56.31% with Clang. Clang single-block time also rose 10.35%.
The second version, guard.patch, keeps one shared routine with the original legacy
return first. Only the non-bulk callers retain the whole-buffer comparison.
MTK 0.96 counts queued bytes only. Zero-progress transfers still return
zero on the newer path. No cache, shifts, DMA changes or packet-size
assumptions are required. The third version, compact.patch, checks
for older controllers once and keeps the quirk handling in that branch.
The empty-block test uses the byte count before any MTK adjustment.

## Reproduce

Use a fresh build directory on ARM64 Linux and set K to an absolute
path to a disposable pristine r28 tree. D is this directory. Set VARIANT to guard or compact and run each
in a separate fresh directory. The extractor
is shared with [the board checks](../README.md). Only the arithmetic
runs in user space. The new patch is independent of boardup1 and boardup2.

```bash
set -euo pipefail
case "$VARIANT" in
  guard) sha=e13c52ef44d3c287043dfaaa9f66c8a16e3879eb5e148e4f571944cd36d23c56 ;;
  compact) sha=1afd4e272468e019bf191a4f6200b2afd143057a505ec0d75005b87285dd717c ;;
  *) exit 2 ;;
esac
(cd "$D"; sha256sum -c SHA256SUMS)
(cd "$K"; sha256sum -c "$D/../base.sha")
rustc --edition=2021 -O -Dwarnings "$D/../extract.rs" -o extract
rustc --edition=2021 -O -Dwarnings "$D/../usb-short/review.rs" -o reader
sed '/^namespace stock {/,$d' "$D/../verify.cpp" >types.inc
./extract "$K" >stock.inc
patch -d "$K" --batch --fuzz=0 -p1 <"$D/$VARIANT.patch"
(cd "$K";echo "$sha  drivers/usb/host/xhci-ring.c" |sha256sum -c -)
sed -n '/^static u32 xhci_bulk_remainder(/,/^}/p' "$K/drivers/usb/host/xhci-ring.c" >trial.inc
./extract "$K" >>trial.inc
patch -d "$K" -R --batch --fuzz=0 -p1 <"$D/$VARIANT.patch"
(cd "$K"; sha256sum -c "$D/../base.sha")
flags=(-std=c++17 -Wall -Wextra -Werror -Wno-sign-compare -Wno-unused-function -Wno-unused-const-variable -fno-strict-aliasing -mtune=cortex-a76 -I.)
g++ "${flags[@]}" -O2 "$D/probe.cpp" -o gnu
clang-19 --driver-mode=g++ "${flags[@]}" -O2 "$D/probe.cpp" -o clang
g++ "${flags[@]}" -O1 -fsanitize=address,undefined -fno-sanitize-recover=all "$D/probe.cpp" -o san
./gnu > results; ./clang|cmp - results; ./san|cmp - results;cat results
```

Use a separate exclusive timing slot with the same compiler and CPU
settings for each paired run.

```bash
set -euo pipefail
for i in 1 2 3; do
  for cc in gnu clang; do
    ./"$cc" --bench >"$cc.$i"
  done
done
for cc in gnu clang; do
  ./reader "$cc.1" "$cc.2" "$cc.3"
done
```

G++ 14, Clang 19 and the address and undefined behavior sanitizer run
each matched all 7,028,736 generic combinations. Half of those also
tested the bulk entry point with the flag derived from the block end.
The grid covers versions 0.96, 1.0 and 1.1 with both quirk states,
all packet sizes from 1 through 2,048, zero lengths and boundaries
through INT_MAX. It uses 64-bit arithmetic for the independent reference.

The timing loop uses 256 requests, 4,096 repetitions, two warm-ups
and 16 alternating-order pairs in each of three runs. The Rust reader
recomputes expected totals and rejects invalid order, sizes or durations.
Negative timing changes are faster. This measures a CPU helper on an
ARM64 guest. Real throughput depends on controller state, transfer
layout, interrupts and the rest of the kernel.

## Results and decision

Keep plain r28 USB in the boot candidate. The compact version is the
more promising short-transfer variant for Clang 19. It still regressed
the older-controller case, and GCC slowed down on short transfers.
The table shows median paired elapsed time change in percent versus
the original helper within each executable.

| Request | Guard GCC | Guard Clang | Compact GCC | Compact Clang |
|---|---:|---:|---:|---:|
| One | +23.13 | -13.43 | +15.45 | -12.83 |
| Two | -0.05 | -1.05 | +9.39 | -12.81 |
| Four | -0.06 | -1.01 | -0.53 | -7.32 |
| Sixteen | -3.19 | -1.28 | -3.10 | +0.41 |
| Odd | +16.21 | -0.33 | +1.29 | -15.16 |
| Mixed | -1.05 | -0.83 | -1.06 | -2.05 |
| Legacy | -0.16 | +1.60 | +2.33 | +11.39 |
| Two, 1024-byte packets | +8.31 | -0.59 | +0.47 | -10.44 |
| Sixteen, 1024-byte packets | -1.64 | -0.14 | -1.86 | -3.37 |
| Two, 512-byte packets | +15.77 | -11.86 | +1.45 | -13.29 |

Of 48 compact Clang pairs, the candidate took less time in 35 single,
38 double, 39 double with 1024-byte packets, 43 double with 512-byte
packets and 14 legacy pairs. The first 1024-byte double block run
actually took 17.4% longer in aggregate, despite the pooled paired
median improvement. Each variant's reader refused 24 malformed inputs.

### Actual kernel object comparison

In a separate private copy with the same K, D and VARIANT definitions,
use a fresh absolute OUT and the plain r28 config as CONFIG. Run under
the normal build lock. Preserve inputs and discard the copy after
verifying reversal.

```bash
set -euo pipefail
echo "31221eb3125018a977306bc1568f91ad30052b6f7f5e5c751d230aa37947bff4  $CONFIG" | sha256sum -c -
(cd "$K"; sha256sum -c "$D/../base.sha")
patch -d "$K" --batch --fuzz=0 -p1 <"$D/$VARIANT.patch"
mkdir "$OUT"
cp "$CONFIG" "$OUT/.config"
chmod u+w "$OUT/.config"
args=(-s -C "$K" O="$OUT" ARCH=arm64 LLVM=-19 KCFLAGS=-mtune=cortex-a76)
make "${args[@]}" olddefconfig
cmp "$OUT/.config" "$CONFIG"
for kind in trial stock; do
  make "${args[@]}" -j8 W=1 drivers/usb/host/xhci-ring.o
  mv "$OUT/drivers/usb/host/xhci-ring.o" "$kind.o"
  llvm-size-19 "$kind.o"
  llvm-nm-19 -S --size-sort "$kind.o" |grep xhci_queue_bulk_tx
  if test "$kind" = trial; then
    patch -d "$K" -R --batch --fuzz=0 -p1 <"$D/$VARIANT.patch"
    (cd "$K"; sha256sum -c "$D/../base.sha")
  fi
done
```

Both object comparisons rebuilt the original after reversing and
verifying the sources. The builder reported an unavailable rustfmt.
Neither build produced an xHCI warning.

| ARM64 Clang 19 | Object text in bytes | xhci_queue_bulk_tx bytes |
|---|---:|---:|
| Original | 50,690 | 2,212 |
| Guard | 50,786 | 2,284 |
| Compact | 50,722 | 2,248 |

The private M5 directory `~/Developer/command-build/pi-kernel-r27/usbguard.TFsdbtxz`
contains the first prototype at the root, guard under unified and compact
under compact. The compact directory's guard.patch is the local
compact.patch here. The 118-entry verified.sha digest is
`d6774af816ba3d844d1a896661503895d2808fe5ce5740f94c30db53e7a59d46`.

## Physical comparison still required

Both stock r28 DTBs enable the Synopsys host controllers at RP1
0x40200000 and 0x40300000. Their transmit burst and packet threshold
properties are 8 and 2 respectively. The [Raspberry Pi RP1 source](https://github.com/raspberrypi/linux/blob/rpi-6.12.y/arch/arm64/boot/dts/broadcom/rp1.dtsi)
shows the same values. Preserve actual r28 DTBs and the existing
park-mode settings. Host-side timing cannot identify the controller
revision, negotiated bus speed or distribution of transfer sizes on
the live machine. The recorded config builds in USB storage and allows
UAS as a module. It does not include USB_MON.

These checks belong in a future operator-reviewed comparison.

* First qualify stock and boardup2 separately on identical hardware.
  Both use the same stock USB code. A difference between these two
  runs cannot be credited to the helper. If this experiment advances,
  compare another matched build differing only by this patch and
  the identity changes necessary for rollback.
* Keep the boot drive, its controller and recovery media out of the
  workload. Identify the external device, controller and bus, endpoint
  max packet, speed and UAS or bulk-only binding independently. Keep
  the port, cable, media, queue depth, transfer count and data fixed.
  Stop on device changes, thermal throttling, new faults or resets.
* On an already verified, read-only data fixture, compare equal lengths
  with 4 KiB, 64 KiB and 1 MiB requests. Record bytes, elapsed time,
  CPU time, p50 and p99 latency, errors and verified data digests.
  Separate cached reads from supported aligned direct reads. Block
  sizes alone cannot establish the number of TRBs after segmentation.
* Compare idle and interactive loads separately. Include an input or
  audio device on the same controller, then the other controller if
  available. Keep scheduler, clocks, cooling and display conditions
  matched, report input jitter and audio underruns. Repeat the original
  baseline after the candidate. No promotion on a bandwidth win that
  comes with errors, underruns or worse interaction latency.
