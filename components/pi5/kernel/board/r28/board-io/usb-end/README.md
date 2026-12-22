# r28 USB bulk queue comparison

The candidate for further review is **span.patch** on pristine r28.
The booted boardup2 build still uses the original xHCI driver. Apply
only one alternative to a disposable kernel copy. All patches here
target Linux xhci-ring.c under its GPL-2.0 terms. None changes a release
manifest, boot path, kernel config or device tree.

## Why the change helps

A transfer may span several controller descriptors (TRBs). The old loop
updated the DMA address and walked the scatterlist even after it had
queued the last data TRB. The following zero packet, when required, uses
its own zero address. Nothing reads that final scatterlist cursor.

* tail.patch adds the queued byte count before leaving the loop and
  skips cursor advancement when the existing final-block flag is set.
* chain.patch also decides the chain flag once, after alignment. A
  bounce buffer can consume the remaining bytes. Making the decision
  before the bounce can leave the final block chained incorrectly.
* span.patch also checks whether the segment has been consumed before
  testing the scatterlist pointer. It uses the same bounds, the same
  sg_next call on every required transition and the same packet math.
  Testing lengths first lets a partial segment continue immediately.

The final version avoided 312,469 calls to the modeled sg_next across
327,680 requests. It matched all 2,326,024 modeled data TRBs including
addresses, lengths, flags, chain decisions and end markers. This includes
9,892 requests with a bounce, 660 zero-length transfers and 8,260 with
inline data. GCC 14, Clang 19 and GCC with ASan and UBSan agreed. The
pristine and patched LLVM 19 kernel objects built with W=1 and unchanged
r28 config. The bulk function shrank from 2,212 to 2,136 bytes. Total
object text went from 50,690 to 50,626 bytes.

The C++20 test extracts the actual data loop and remainder function.
It substitutes a bounded ring, a linked list, a queue recorder and a
length model for successful split or bounce. It checks the decision
to continue for an additional zero packet. The subsequent zero packet
routine is outside this loop and unchanged. The model does not exercise
DMA mapping failures, actual link handling, hardware completions, or
interrupts. All measured times include the model and recorder.

## Paired medians on M5 Linux ARM64

Each percentage is the change in elapsed time relative to stock. A
negative number means less CPU-side elapsed time. Each cell contains
GCC then Clang, each with 48 pairs. Replay uses 128 requests per batch,
1,024 batches per observation, two warmups and alternating stock-first
and candidate-first order. The second span session reversed the order
of the compilers. Timing used the shared exclusive timing queue. This
does not guarantee isolation from unrelated host work.

| Input | Tail | Chain | Span | Span repeat |
|---|---:|---:|---:|---:|
| Contiguous 1 KiB | −4.53 / −11.80 | −8.51 / −10.07 | −10.54 / −10.28 | −12.36 / −10.83 |
| Contiguous 1 MiB | −0.05 / −6.81 | −10.33 / −3.02 | −7.50 / −5.45 | −7.41 / −6.00 |
| 1 segment | −10.79 / −16.87 | −11.86 / −16.39 | −15.61 / −17.59 | −15.19 / −17.79 |
| 2 segments | −7.36 / −10.00 | −10.18 / −10.55 | −12.91 / −13.51 | −12.46 / −14.11 |
| 4 segments | −5.00 / −2.20 | −5.15 / −3.89 | −7.61 / −10.05 | −7.08 / −9.75 |
| 16 segments | +1.37 / −2.09 | −1.20 / −2.85 | −2.30 / −9.34 | −2.03 / −10.19 |
| Irregular | −6.72 / +3.46 | −4.03 / +0.31 | −7.01 / −6.10 | −4.96 / −6.26 |
| Irregular with link | −9.12 / +4.82 | −9.41 / +2.79 | −10.31 / −4.94 | −9.71 / −5.46 |

All 16 span medians improved in each session. Some individual runs
still regressed. In the repeat, one of three GCC runs was slower for
each of contiguous 1 MiB, four segments and sixteen segments. The
weakest repeat had 30 faster pairs out of 48. The Clang irregular
link case went from 0/48 faster pairs for tail to 6/48 for chain to
48/48 twice for span. The Rust reader verifies work totals, durations, order, shape and distinct inputs. It rejects
nine mutations. Its VALID line means the records were readable, even
when they contain a regression.

## Reproduce

Set K to an absolute pristine disposable r28 copy and D to this folder.
Use a fresh directory for each run. Set VARIANT to tail, chain or span.
Use the normal guest lease for builds, then the exclusive timing slot.
The source checks also verify that the original was restored.

```bash
set -euo pipefail
case "$VARIANT" in
  tail) expected=d14299931aef1c26c3abdfb276866ceef9b0eee863e269b7ec2476329a9f968d ;;
  chain) expected=9dca6d82292a32e07feea828645c22977d7c746abbc1ce6fffd3107915a53486 ;;
  span) expected=2856426c6ba4cad3406647349e6ac9ccaf31c77949e4bc2f3061e16df7d4f691 ;;
  *) exit 2 ;;
esac
(cd "$D"; sha256sum -c SHA256SUMS)
(cd "$K"; sha256sum -c "$D/../base.sha")
f=drivers/usb/host/xhci-ring.c
sed -n '/^static u32 xhci_td_remainder(/,/^}/p' "$K/$f" >remainder.inc
loop='/Queue the TRBs, even if they are zero-length/,/^[[:space:]]*if (need_zero_pkt) {/p'
sed -n "$loop" "$K/$f" | sed '$d' >stock.inc
patch -d "$K" --batch --fuzz=0 -p1 <"$D/$VARIANT.patch"
echo "$expected  $K/$f" | sha256sum -c -
sed -n "$loop" "$K/$f" | sed '$d' >trial.inc
patch -d "$K" -R --batch --fuzz=0 -p1 <"$D/$VARIANT.patch"
(cd "$K"; sha256sum -c "$D/../base.sha")
flags=(-std=c++20 -Wall -Wextra -Werror -Wno-sign-compare -fno-strict-aliasing -mtune=cortex-a76 -I.)
g++ "${flags[@]}" -O2 "$D/replay.cpp" -o gnu
clang-19 --driver-mode=g++ "${flags[@]}" -O2 "$D/replay.cpp" -o clang
g++ "${flags[@]}" -O1 -fsanitize=address,undefined -fno-sanitize-recover=all "$D/replay.cpp" -o san
./gnu >results; ./clang | cmp - results; ./san | cmp - results; cat results
rustc --edition=2021 -Dwarnings --test "$D/read.rs" -o tests
./tests
rustc --edition=2021 -Dwarnings -O "$D/read.rs" -o read
```

For a real kernel object check, follow the
[object comparison](../usb-final/README.md#actual-kernel-object-comparison)
using the D and VARIANT from this directory, a fresh OUT and the exact
r28 CONFIG. For each independent timing session use a new output folder.

```bash
set -euo pipefail
for run in forward reverse; do
  mkdir "$run"
  order=(gnu clang)
  if [ "$run" = reverse ]; then order=(clang gnu); fi
  for i in 1 2 3; do
    for cc in "${order[@]}"; do
      ./"$cc" --bench >"$run/$cc.$i"
    done
  done
  ./read "$run"
done
```

## Earlier arithmetic alternatives

These alternative helper patches are excluded from span. Each passed
the [earlier arithmetic test](../usb-final/README.md#reproduce) with
7,028,736 generic cases and 3,514,368 valid bulk calls. Use the earlier
probe.cpp and the table hashes below in place of its variant selection.
All 24 damaged timing records were rejected for each. With a non-final
block, total length is positive, so rounding up by packet size can use
one plus the quotient of total minus one. Changing the branch layout
around this calculation had inconsistent effects. In last, Clang
hoisted the total division above the loop, while GCC retained both
divisions inside. The simpler queue change avoids depending on that
compiler decision.

| Alternative | Example slowdown | SHA-256 of patched xhci-ring.c |
|---|---|---|
| ceil | Clang sixteen blocks with 1024-byte packets +53.26% | a331f74354c59a92c89762e5a5853e954b7e93a7196ba395923717e1e345c212 |
| last | GCC single +5.25%, Clang bulk16 +4.07% | 72a7a645fd8d9c40d7f40f8985d12bac2fa646a0f3e24d9fa929cd4d378da39b |
| shortend | GCC legacy +66.19%, Clang legacy +13.93% | d4318f838f35dad9d27287bc30119721cf48a4d9054c21c425883322f0f16631 |

## Private M5 evidence

Paths are under ~/Developer/command-build/pi-kernel-r27. Verify each
verified.sha against the following digest before checking its files.
Tail and chain used the earlier formatting of replay.cpp. The usbread
comparison reran the formatted source and verified identical disassembly
for both timed specializations on both compilers.

| Directory | SHA-256 of verified.sha |
|---|---|
| ceilusb.PPTI7XLc | 16ae36f4ee83088793cab08eae99c525d65e000e3317396c3e3353c1b2eb49f6 |
| lastusb.FoaJfEgk | 1880acf23a088e2075ead493f2b160913105ee14ae5a59877cd564527c2a5a35 |
| shortend.ktjMLU8L | f246884a15f21edd5f5daa4446364fe12a32089f94886ecabea652e38d884858 |
| tailusb.3AwwGXpb | c6ae63048b53d40f8b5e64c75dc629f248594493023c147f0c01da2669ac7041 |
| chainusb.qprvtpRj | 8e0a57009cc1e9bba20b297193ac90647728a80a9152977362afaf9e809dfed1 |
| usbread.TNnwJBFH | 5806b6399202c4b2e5c127a213d62d4850461c05bcd276e9b317b82e72c94e1c |
| spanusb.TieKtAMG | 1b43e862bbecc8723637be1181e5f4f94521a99ebbcd90c162b190313380323c |

Next use a separately approved, matched kernel with a new release name
and independent rollback. Keep kernel and userland changes separate.
Use the [bounded read plan](../bounded-reads/README.md) and the
[USB hardware checks](../usb-final/README.md#physical-comparison-still-required)
before considering a default change. No throughput, latency or
whole-board speed conclusion follows from replay alone.
