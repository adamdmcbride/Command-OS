# Pi 5 r28 board experiment

Private, disabled by default. No boot, package, system policy or provider
changes. This patch targets the Command 7.4.0-rc6-command-pi5-r28 tree
on the M5. The r26 tree on its own is insufficient. Check the nine
original source inputs in base.sha and use r28.config SHA-256
`31221eb3125018a977306bc1568f91ad30052b6f7f5e5c751d230aa37947bff4`.
Apply only on a private copy. The experiment uses the existing Linux
drivers and kernel Rust support. The Rust helpers are built into the
kernel. The C++17 harness is userspace only. The patch preserves the C
calling conventions and changes the existing Linux C call sites in place.

The proposed series contains **board.patch only**, with command_io.rs.
This covers the SD clock path, PELT and the V3D mapping change. Treat
gem.patch, xhci.patch and zsmalloc.patch as independent measurement
experiments. Leave all three out of the proposed series. They have no
dependencies on each other. Each requires the base Kconfig switch. No
kernel configuration or product driver selection is changed in this repo.

## Changes and checks

| Path | Change | ARM64 checks |
| --- | --- | --- |
| SDHCI | Solve the divider limit directly in Rust using a 64-bit source. Reject programmable divisor 1025 and retry the base clock. | 299,002 checks against a search oracle or original preset paths. 66 out-of-range selections and 12,276 synthetic wide-product differences corrected. |
| RP1 GEM | For short ordinary frames, count nonempty segments without dividing each fragment. Specialize the exact RP1 split divisor for larger segments. Preserve software FCS and offload rules. | 12,582,915 direct divider cases plus 6,966 descriptor counts including empty segments and up to 17 fragments. |
| USB xHCI | Stop computing packet counts when at least 31 complete packets remain. All three consumers saturate the TD Size field at 31. | 725,010 encoded field comparisons with packet sizes 1 through 1024, terminal TRBs, MTK and legacy controls. The unsaturated intermediate is private to this driver. |
| zsmalloc | Precompute a reciprocal per class in Rust. Preserve endpoints and the original division outside capacities 2 through 4096. | 8,411,150 classifications for every occupancy of capacities 1 through 4100. |
| Scheduler | Fold the constant part of the one-period PELT update. Preserve decay for longer gaps. | 8,388,608 partial-period and decay comparisons. No changes to governor, affinity, priorities or tick rate. |
| V3D | Snapshot all three indirect counts before writing any uniforms. Map a distinct destination only when a write is needed. | 4,320 model cases. Original code had 135 incorrect overlapping outputs and 2,880 unbalanced same-object mappings. Revised code had zero of either. Simulated map calls fell from 8,640 to 4,635. |

The V3D test exercises the Linux helper with CPU arrays and mapping
counters, including deliberately overlapping words. It does not show
that Mesa produces this layout or establish the cause of a GPU reset.
The SDHCI work affects clock setup. No block I/O was timed.

## Reproduce

Use a disposable ARM64 Linux directory with Rust 1.85.1, G++ 14.2,
Clang and LLD 19, the matching kernel build dependencies and stock
configuration. Set PKG to this directory, BASE to the unchanged source,
CONFIG to r28.config and P to a fresh private build directory. Use
absolute paths. The M5 build used a Linux VM with no Pi peripherals.

```sh
set -eu
(cd "$BASE"; sha256sum -c "$PKG/base.sha")
cp -a "$BASE" "$P/linux"
mkdir "$P/out"
cd "$P"
patch -d linux --batch --fuzz=0 -p1 < "$PKG/board.patch"
cp "$PKG/command_io.rs" linux/lib/
# Only for the complete comparison harness, leave out for the proposed kernel.
for f in gem xhci zsmalloc; do
    patch -d linux --batch --fuzz=0 -p1 < "$PKG/$f.patch"
done
cp "$CONFIG" out/.config
chmod u+w out/.config
linux/scripts/config --file out/.config --enable COMMAND_PI_IO
export KBUILD_BUILD_USER=command KBUILD_BUILD_HOST=pi5-arm64
set -- -C "$P/linux" O="$P/out" ARCH=arm64 LLVM=-19 KCFLAGS=-mtune=cortex-a76
make "$@" olddefconfig
grep -qx CONFIG_COMMAND_PI_IO=y out/.config
grep -v COMMAND_PI_IO out/.config | cmp "$CONFIG" -
make "$@" -j6 prepare
objs="drivers/mmc/host/sdhci.o drivers/net/ethernet/cadence/macb_main.o drivers/usb/host/xhci-ring.o kernel/sched/build_policy.o mm/zsmalloc.o drivers/gpu/drm/v3d/v3d_sched.o lib/command_io.o"
make "$@" -j6 $objs
(cd out; ld.lld-19 -r $objs -o combined.o; llvm-nm-19 combined.o | grep ' T command_')
cp "$PKG"/*.rs "$PKG/verify.cpp" .
rustc --edition=2021 -O -Dwarnings extract.rs -o extract
./extract "$BASE" > stock.inc
./extract linux > changed.inc
rustc --edition=2021 -O -Dwarnings --crate-type=lib -C panic=abort --emit=obj command_io.rs -o command_io.o
test -z "$(nm -u command_io.o)"
g++ -O2 -std=c++17 -Wall -Wextra -Werror -Wno-sign-compare -mtune=cortex-a76 verify.cpp command_io.o -o check
./check
g++ -O1 -std=c++17 -Wno-sign-compare -fsanitize=undefined -fno-sanitize-recover=all verify.cpp command_io.o -o checked
./checked
rustc --edition=2021 -O -Dwarnings time.rs -o reader
# Run the already built comparison in an exclusive timing turn.
./check --bench > pairs && echo MATCH_PASS >> pairs
./reader < pairs
```

For a kernel-only build stop after the object check, having applied only
board.patch. Use make "$@" -j8 Image.gz in this same scratch directory
for the full link. Remove the private copy to roll back. Never replace a
boot artifact in place. The full comparison C++ harness expects all
four patches, including the experimental split-count helper.

## Interpretation

The comparison extracts original and changed Linux arithmetic into a
single userspace binary. Each path uses the same 256 generated inputs,
two warmup pairs and 16 measured pairs, alternating order. Both arms must
return the same checksum. The separate Rust reader checks order, fixture
checksums, medians and wins, then exercises malformed and missing records.
Measurements cover CPU helpers and stub data access on the M5. They cannot
predict Pi throughput, latency under load or power use. The SD mix includes
400 kHz discovery, Ethernet uses ordinary frames with 0–5 fragments and a separate split-segment batch, USB
uses long nonterminal transfers, PELT favors single-period updates and the
memory test excludes one-time class initialization.

## M5 findings, December 20

Median whole batch times from the final optimized ARM64 C++ harness
running in the M5 Linux guest with the Rust helpers. A negative change
means less elapsed time per fixed batch as measured by the monotonic wall
clock. The baseline is the original r28 function in the same harness.
The test has no driver interrupts, live transfers or GPU execution.

| Helper | Original ns | Trial ns | Change | Trial wins |
| --- | ---: | ---: | ---: | ---: |
| SD clock | 2471848.5 | 114376.5 | −95.37% | 16/16 |
| Scheduler | 668739 | 488194.5 | −27.00% | 16/16 |
| Ethernet ordinary | 1145662 | 1254122.5 | +9.47% | 7/16 |
| Ethernet split | 1214600.5 | 1391416 | +14.56% | 3/16 |
| USB | 601737.5 | 677843 | +12.65% | 2/16 |
| zsmalloc | 548820 | 658572 | +20.00% | 1/16 |

The first USB power-of-two shortcut lost 16/16. The revised field
saturation path also regressed. The fixed-divisor GEM experiment preserved
correctness but cost more than the original. The class reciprocal lost
on the last two comparisons. These three experiments remain out of the
proposed kernel. SD clock and PELT won 16/16 each in all three runs.
Keep the V3D change on correctness grounds, pending a separate board test.

Both optimized and UBSan extraction tests passed. The timing reader
verified 96 paired measurements and ran its negative checks. The Rust
counter sampler passed two fixture tests and captured a 2.01 s interval
on the guest's vda and eth0. A missing test device was refused.

Retained private evidence on M5 in
`~/Developer/command-build/pi-kernel-r27/boardwork.h8sIupJL`.

| Record | SHA-256 |
| --- | --- |
| review.sha, ten tested source inputs | `ad955eb664dabfd77bd19951ff15911adcee4563751fa6f1b2b13689f7bbbcc4` |
| joined.log | `717f2fcb6393ab67a43144a2f56edbcf6b5f0e91e7860b9bb8d8ad5abb03838c` |
| test4/check | `147a29f8626050e8ac8d616798ea9e2603e3653441c49847987668598c478e51` |
| test4/pairs | `d74cfcdd8da1bf4f104d62bc041c6a5c2890661445241c935de6405e21ca349b` |
| test4/verdict | `09cf0baae88b3d152ab4b9046a7c2c926f24181dbc16de1ca54e00d66fe060b2` |

## Operator review order

Keep the existing graphics queue intact. After a separate release,
first verify standalone helper identity and outputs, then compare
unmodified and trial functions in an isolated process with matched
thermal conditions. Separately establish recovery and a distinct kernel
build identity before considering any boot. Do not install the scratch
image or reuse its release name for deployment. Run disposable checksummed
storage tests, a scheduler latency workload and normal indirect compute
with independent fence, output and reset checks. Report physical data
separately for cold and warm runs. Keep slower experiments disabled.
See [board research](RESEARCH.md) for the remaining subsystem gates.

## Kernel link and cleanup

The complete series matched the tested Linux sources. The three
measurement-only patches were then reversed and their files compared
byte for byte with the originals. Only CONFIG_COMMAND_PI_IO differed
from the original r28 config. Kbuild linked vmlinux and Image.gz with
Clang 19 and the Cortex-A76 tune. The eight compiler warnings came
from unmodified unaligned_atomic.c and vrterminal.c. Both Rust symbols
were present. No module install or boot was performed.

| M5 private artifact | SHA-256 |
| --- | --- |
| offline-only/trial-image.gz | `af17daf89a3359e806c41928defa0e15622384edf43c54e5e820139718efe186` |
| offline-only/config | `c661351291484c134a97abe0209a7d6e1387035981446d6dff3224a47f196e5c` |
| final.sha, 16 records | `475f6a48527a9a0085bdb4065d029255ba68cec7887de8b293ab31fe5b3fa9c7` |

The scratch image retains the r28 release name and is offline evidence
only. The private patch was reversed, all nine original inputs were
verified in both source trees and the disposable guest tree was removed.
The VM remained running as found.
