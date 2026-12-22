# Pi 5 r28 queue comparison

This directory is an offline comparison. Nothing in the release or boot
configuration selects it. The trial package in [combined](../combined/README.md)
remains separate. The three edits in queues.patch are to the existing Linux
C drivers. Rust checks the source and paired measurements. C++17 exercises
the extracted arithmetic with synthetic requests. No test submits I/O.

## Changes and risks

* **Cadence GEM.** Linear frames without segmentation and software-FCS frames
  use a single byte-capacity test. For other packets with eight or more
  free slots, reserve one slot per
  fragment and a possible extra header before testing byte capacity. Rounding
  up each segment separately can add at most one descriptor per cut.
  Software FCS linearizes the frame. Only a sufficient bound can bypass the
  exact count. The queue decision still uses the locked head and tail.
  The exact fallback now runs with interrupts disabled under the TX lock.
  Measure lock time and tail latency under saturation before considering it.
* **xHCI.** Initialize a packet count on demand for each transfer in
  xhci_queue_bulk_tx. The final TRB needs no division on xHCI 1.x. The
  cache spans only this transfer and still uses each actual chunk length
  after alignment. Keep the original legacy and MTK arithmetic. Callers
  outside the bulk path get a fresh state for every call. No changes to
  ring ownership, cycle bits, zero-packet handling or DMA.
* **zsmalloc.** For a nonempty page, integer division of 100 times the
  occupancy by capacity followed by division by ten equals integer division
  of ten times occupancy by capacity. Adding one only for nonzero occupancy
  also handles empty and full pages with the current enum values. Check
  classification separately from compression, reclaim and allocation costs.

## Reproduction

Follow [the combined build](../combined/README.md#reproduce-offline) in a
fresh ARM64 Linux workspace through olddefconfig. Retain stock.inc,
types.inc, reader and the configured build directory. Keep the original r28 source
separate. Use the same toolchain and set the private build suffix to
`-command-pi5-r28-queue1` in place of `-command-pi5-r28-boardup1`.
B, D, K, P and OUT have the meanings used there. Do not apply any of the
three earlier measurement patches from the parent directory.

```sh
set -eu
Q="$B/queue-integration"
(cd "$Q"; sha256sum -c SHA256SUMS)
cd "$K"
sha256sum -c "$D/changed.sha"
patch --batch --fuzz=0 -p1 < "$Q/queues.patch"
sha256sum -c "$Q/post.sha"
cd "$P"
rustc -O --edition=2021 -Dwarnings "$Q/extract.rs" -o extract_io
./extract_io "$K" > changed.inc
cp "$Q/adapters.hpp" "$Q/edges.hpp" .
{
    sed '/^.. ceil(a/,$d' "$D/queues.cpp"
    echo '#include "adapters.hpp"'
    echo '#include "edges.hpp"'
    sed -n '/^struct Request {/,$p' "$D/queues.cpp" |
        sed 's/{ validate(); return 0; }/{ validate(); edges(); return 0; }/'
} > integrated.cpp
grep -F 'validate(); edges();' integrated.cpp
set -- -std=c++17 -fno-strict-aliasing -Wall -Wextra -Werror -Wno-sign-compare -Wno-unused-function -mtune=cortex-a76
g++ "$@" -O2 integrated.cpp -o integrated
./integrated > test.out
grep '^EDGE_PASS' test.out
g++ "$@" -O1 -fsanitize=address,undefined -fno-sanitize-recover=all integrated.cpp -o checked_io
./checked_io > san.out
cmp test.out san.out
sed -e '/^int main(/,$d' -e 's/constexpr unsigned count = 16;/const unsigned count = r.slots;/' integrated.cpp > main.cpp
cat "$Q/small.cpp" >> main.cpp
g++ "$@" -O2 main.cpp -o sbench
sed -e 's/"tx", 1007616u64/"linear", 1040384u64/' \
    -e 's/"pressure", 335872/"endpoints", 5767168/' \
    -e 's/"multi", 23750660096/"one", 0/' \
    -e 's/"groups", 6070272/"two", 87605248/' "$D/pairs.rs" > short.rs
rustc -Dwarnings -O --edition=2021 short.rs -o sreader
set -- drivers/net/ethernet/cadence/macb_main.o drivers/usb/host/xhci-ring.o mm/zsmalloc.o \
       drivers/mmc/host/sdhci.o drivers/gpu/drm/v3d/v3d_sched.o drivers/gpu/drm/v3d/v3d_bo.o \
       drivers/gpu/drm/v3d/v3d_submit.o kernel/sched/build_policy.o lib/command_io.o
make -s -C "$K" O="$OUT" ARCH=arm64 LLVM=-19 KCFLAGS=-mtune=cortex-a76 -j9 W=1 "$@"
(cd "$OUT"; llvm-size-19 "$@"; ld.lld-19 -r "$@" -o joined.o)
```

Reverse queues.patch in the disposable tree, verify changed.sha again,
and rebuild the three affected objects for size comparison. Reverse the
rest of the combined series and verify both original source manifests.
In a quiet timing window run the following with a fresh output directory.

```sh
for i in 1 2 3; do
    ./integrated --bench > "pairs$i"
    ./reader < "pairs$i"
done
for i in 1 2 3; do
    ./sbench > "shortpairs$i"
    ./sreader < "shortpairs$i"
done
```

## Offline checks on the M5

The nine ARM64 objects built with Kbuild and linked as one relocatable
object. It contains command_sd_div, v3d_userptr_ioctl and xhci_queue_bulk_tx.
Compared to the same build with queues.patch reversed, llvm-size text
bytes changed by +224 for macb_main, +64 for xhci-ring and −352 for
zsmalloc. That is 64 bytes smaller across these three objects. No final
kernel link, module installation, Pi boot or hardware timing for this series.
The build log has three nonfatal rustfmt lookup messages. The Rust sources
passed rustfmt checks separately on the Mac.

The optimized G++ and ASan/UBSan runs matched exactly.

| Check | Count |
| --- | ---: |
| Ethernet decisions | 145,640 |
| Additional ring wrap and boundary decisions | 524,288 |
| USB remainder calculations | 1,634,304 |
| Additional irregular USB chunks | 1,091,899 |
| Same irregular chunks via uncached wrapper | 1,091,899 |
| Memory occupancy groups | 8,411,150 |

The first version eagerly prepared USB counts and did extra work for
linear packets. It remains only in the M5 directory
`~/Developer/command-build/pi-kernel-r27/queue-int.qTZ7kBW7`.
Do not use its initial mixed timings for comparison. They coincided
with another build. The final series below repeats both distributions.

Each row represents 3 runs of 16 alternating pairs. The two warmups
are excluded. Each measured arm makes 1,048,576 calls across 256 fixed
inputs. Ratios are candidate time divided by r28 time for the same
input. A negative change is less time. The short set varies the packet
size, alternates empty and full pages, then uses one or two USB blocks.
The expected one-block sum is zero. Every two-block result is the
rounded-up total packet count less the complete packets in the first
block. The independent expected two-block sum is 87,605,248.

For the independent compiler repeat substitute `clang-19 --driver-mode=g++`
for g++ on both optimized builds, adding `-Wno-unused-const-variable` for
the shared stubs. Use fresh outputs. The Clang build reproduced the
optimized correctness output. Four altered sources were rejected when
the TX call, cached USB call, state argument or initialization was removed.

### Timing and selection

Median percentage change over all 48 pairs per compiler, followed by
the number of pairs faster than stock. Compute the 48 individual
ratios as column four divided by column three for each label and take
the mean of the two central sorted ratios. Subtract one and multiply by
100. The Rust reader also checks each 16-pair run independently.

| Workload | G++ 14 | Clang 19 |
| --- | ---: | ---: |
| Mixed Ethernet | -37.78%, 48/48 | -42.96%, 48/48 |
| Near-full ring | -7.73%, 46/48 | -3.11%, 47/48 |
| Linear packets | -21.85%, 39/48 | +0.01%, 22/48 |
| USB 1 TRB | +22.34%, 5/48 | -0.66%, 31/48 |
| USB 2 TRBs | +12.27%, 9/48 | +3.55%, 4/48 |
| USB 16 TRBs | -16.63%, 48/48 | -10.95%, 46/48 |
| Page occupancy mix | -14.42%, 46/48 | -33.83%, 48/48 |
| Only empty or full | -24.65%, 48/48 | -14.12%, 48/48 |

* **Memory first for review.** Both distributions improved with both
  compilers. Check effective zsmalloc activity, compression ratio, CPU
  usage, reclaim stalls and allocation failures on the Pi with the same
  page stream. The full-page edge and threshold groups need exact counts.
* **Ethernet remains experimental.** Mixed traffic improved with both
  compilers. The Clang linear-packet result is effectively flat. Check
  queue stalls, packet loss, p99 latency, time spent holding the lock and
  throughput against an unchanged kernel on the same link.
* **Hold USB.** Two TRBs have only one non-final packet calculation on
  xHCI 1.x. There is no repeated division to save. The median penalty was
  about 0.19 ns per synthetic request with G++ and 0.07 ns with Clang.
  The one-TRB result varies by compiler. Test an alternative on the M5
  that avoids adding state to short transfers before considering it on
  a Pi. Confirm the actual TRB distribution on the target separately.

These are tiny helper timings under virtualization. They do not measure
network throughput, USB bandwidth, whole-system speed or power. The
full patch is for reproducing the comparison only. To isolate memory
on a disposable combined tree, use
`git apply --include=mm/zsmalloc.c "$Q/queues.patch"` from the source root,
check the matching post.sha entry and reverse with the same include and
`-R`. Each of the three file filters applied and reversed separately on the
M5. No kernel containing these queue changes is selected for deployment.

### Retained private M5 evidence

Under `~/Developer/command-build/pi-kernel-r27/` the following
`verified.sha` manifests cover the checked top-level inputs and outputs.

| Directory | Files | SHA-256 |
| --- | ---: | --- |
| `queue-int.qTZ7kBW7` | 57 | `31f729ba0871886299db9c1ddcf621b5ef4cb3f3efb7152ef56c2062ab69d3a4` |
| `queue-next.uAZUEKc8` | 78 | `a0b2bfd8fd9f1728547d5ca22e2852bd423fb455881e7347f343704b83adf76d` |

The final queues.patch SHA-256 is
`2b56fdec5165c80c44c02c406559f8d24688f68aa634723962e64ef78793a0ab`.
The original r28 inputs were verified after reversal. The guest scratch
trees were removed, the M5 build and timing locks were released and
the r27 VM remained running as found.
