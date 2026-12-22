# Short USB transfers on r28

This is a separate M5 arithmetic experiment for the
[short transfer regression](../queue-integration/README.md). It uses
plain r28, with no per-transfer state. The earlier cache reused the
total packet count. There is nothing to reuse with two TRBs, since
the final TRB on xHCI 1.x needs no division.

The two patches are alternatives. For a power-of-two maximum packet
size, shift.patch shifts both the rounded length
and the consumed length by the number of trailing zero bits. The
early exits for final TRBs, zero packets and older controllers stay
in place. Other packet sizes keep both divisions. The original xHCI
helper is shared with non-bulk callers, so check odd packet sizes and
the older MTK path independently. The bulk.patch version specializes only 1,024-byte packets so the
compiler can use constant shifts. Neither changes DMA or endpoint state.

## Reproduction

Use absolute paths K for a disposable plain r28 Linux source tree and
D for this directory. Set VARIANT to bulk or shift. Start each alternative
in its own fresh directory on ARM64 Linux
under the shared build lock. This patch is for a private copy only.
The comparison includes the same r28 functions in separate namespaces,
with substitutes for the kernel-only types from the parent tests.

```bash
set -euo pipefail
case "$VARIANT" in
  bulk) sha=8c5bef4110a1c337c71c9278177047353db7c20f4393d173030893d94c8dfdb2 ;;
  shift) sha=6a00d70d7571908be432e4a7a9ee72b792429cfc1b35a0ff91a6b178752a0f71 ;;
  *) exit 2 ;;
esac
(cd "$D"; sha256sum -c SHA256SUMS)
(cd "$K"; sha256sum -c "$D/../base.sha")
rustc --edition=2021 -O -Dwarnings "$D/../extract.rs" -o extract
rustc --edition=2021 -O -Dwarnings "$D/review.rs" -o reader
sed '/^namespace stock {/,$d' "$D/../verify.cpp" >types.inc
./extract "$K" >stock.inc
patch -d "$K" --batch --fuzz=0 -p1 <"$D/$VARIANT.patch"
(cd "$K";echo "$sha  drivers/usb/host/xhci-ring.c"|sha256sum -c -)
./extract "$K" >trial.inc
patch -d "$K" -R --batch --fuzz=0 -p1 <"$D/$VARIANT.patch"
(cd "$K"; sha256sum -c "$D/../base.sha")
flags=(-std=c++17 -Wall -Wextra -Werror -Wno-sign-compare -Wno-unused-function -Wno-unused-const-variable -fno-strict-aliasing -mtune=cortex-a76 -I.)
g++ "${flags[@]}" -O2 "$D/probe.cpp" -o gnu
clang-19 --driver-mode=g++ "${flags[@]}" -O2 "$D/probe.cpp" -o clang
g++ "${flags[@]}" -O1 -fsanitize=address,undefined -fno-sanitize-recover=all "$D/probe.cpp" -o san
./gnu >results
./clang |cmp - results
./san |cmp - results
cat results
```

Under the exclusive timing turn, after releasing the build lock, run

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

## Interpretation

Each build checked 7,028,736 results against r28 and an independent
64-bit calculation. The sweep covers 1–2048 byte packet sizes, lengths
through INT_MAX, one, two, three and sixteen chunks, terminal and nonterminal calls,
three controller versions and both MTK settings.

Each timing arm processes 1,048,576 synthetic requests across 256
inputs. Two warmups precede 16 pairs with alternating order in each
of three runs. Rust verifies each workload checksum independently
and reports the median paired change in elapsed time. Negative numbers
mean less time. No USB controller, physical storage or Pi is measured.

The first seven sets use one, two, four or sixteen blocks with power-of-two
packet sizes, odd packet sizes with two blocks, mixed block counts and
a legacy two-block control. The last three sets keep the packet size fixed.
The initial shift trial used only the first seven sets. The extended
harness adds three sets for the bulk trial. Replaying the extended harness
on the shift trial changes the binary layout. The earlier seven-set
results remain separate.

## ARM64 observations

Both patches stay out of boardup1. These are percentages relative to
the original helper in each executable. The last two columns use
bulk.patch. Only G++ consistently improved on longer transfers, while
both compilers slowed down for short requests with varying packet sizes.
Clang 19 is the compiler for the trial kernel.

| Request | Shift G++ 14 | Shift Clang 19 | Bulk G++ 14 | Bulk Clang 19 |
| --- | ---: | ---: | ---: | ---: |
| One | +20.34 | +8.29 | -0.20 | -0.33 |
| Two | +65.82 | +1.29 | +26.29 | +16.95 |
| Four | +55.24 | +11.77 | +12.56 | +22.97 |
| Sixteen | +23.04 | +5.74 | -12.73 | +30.86 |
| Odd | +82.40 | +12.30 | +0.58 | +10.57 |
| Mixed | +44.45 | +1.81 | -12.79 | +23.70 |
| Legacy | +82.45 | +0.20 | -0.03 | +0.52 |
| Two, 1024 bytes per packet | Unmeasured | Unmeasured | -0.11 | +3.24 |
| Sixteen, 1024 bytes per packet | Unmeasured | Unmeasured | -29.66 | +0.15 |
| Two, 512 bytes per packet | Unmeasured | Unmeasured | +0.54 | +10.74 |

G++ emitted a separate trial remainder function for the first shift
test. With bulk.patch, both compilers inlined both helpers into the cost
functions. On the two-block variable-size workload, neither compiler
won any of 48 pairs for bulk.patch. The 1024-byte sixteen-block G++
result won 48 of 48 and the equivalent Clang result won 19. Results
depend on inlining, layout and the synthetic packet sequence. Avoid a
global shortcut. Check actual request sizes and controller costs first.

The full kernel object test stopped before compilation at a disk-space
check. With the helper builds moved to temporary RAM, the first output
size check stopped before transfer. Stripping the Rust reader kept the
retained tools under 600 KiB per set. Both patch applications reversed
cleanly. Each reader rejected 24 corrupted streams, including truncated,
duplicated and out-of-range records. The shift patch was reformatted to
avoid diff whitespace in its context. It produced the identical patched
source and reversed to the original on the M5.

Private M5 results are under
`~/Developer/command-build/pi-kernel-r27/shortusb.t60gwsmB`.
The 72 entries in verified.sha have manifest SHA-256
`aa5d1acf04eade6cb7a5304529226a875749a7bfe58c5f259f406cde64950431`.
The root holds the first seven-set comparison and bulk holds the ten-set
comparison. No USB patch is included in the boot supplement or kernel.
