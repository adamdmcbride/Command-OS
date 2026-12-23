# Iris86 adjacent buffer fills

**Experimental, off by default.** [Project 4 on HSW14](../iris85/README.md#project-4-on-hsw14)
measured 2.09× and 2.29× the Joint V median queue-to-fence time on
the private i686 and x86-64 drivers. Iris86 targets one difference
between the profiles. All ten targeted hardware runs passed on December 21 UTC.

The [patch](fill.patch) is the Command Joint S trial-r fill patch,
unchanged, also used by Joint V. It extends the Haswell linear-clear
tracking already in Iris67. With `HASVK_HSW_REUSE_FILL=1`, consecutive
eligible fills can skip vertex elements and pipeline programming when
the batch cursor, fragment program and kernel match. Each draw still
emits the vertex buffer holding the new value, surface bindings and draw.
An incompatible clear or intervening GPU command forces a reprogram.
This path is limited to Gen 7.5 single-sample, single-layer, single-target
RGBA32 unsigned buffer fills. No advertised limits or installed files change.

## Iris 5100 hardware

The Iris86 driver ran with reuse disabled and enabled on both ABIs in
the same HSW14 boot. Each mixed-fill run submitted the same 512-region
workload 24 times and read back 1,048,576 words with zero mismatches.
All six Project 4 runs passed 200 frames with pixel hash
`a3c2b1aa51212b25`. Each run checked 13,107,200 pixels and as many fill
words. Both architectures matched the prior FMA rounding counts.

| Queue submission through fence, µs | i686 median | i686 p95 | x86-64 median | x86-64 p95 |
| --- | ---: | ---: | ---: | ---: |
| Joint V | 280.053 | 357.806 | 246.546 | 337.457 |
| Iris86 off | 515.354 | 577.448 | 527.760 | 580.714 |
| Iris86 on | 276.653 | 354.741 | 260.565 | 342.382 |

Reuse cut the median by 46.3% on i686 and 50.6% on x86-64 against the
same private binary with reuse off. It finished 1.2% ahead of Joint V
on i686 and 5.7% behind on x86-64. This is one process per mode in
opposite orders across ABIs. Sampled GPU clocks ranged from 200 to
500 MHz and CPU frequencies varied. The earlier Iris85 run sampled
only 200 MHz. Compare within each slot. These are offscreen measurements.

Peak temperature was 49 °C. No thermal stops, high events or OOMs.
The isolated kit was removed and both installed inventories rechecked.
Joint V remains installed. The selected CTS regressions and broader
workloads remain separate from this evidence.

## M5 results

The M5 Linux VM reproduced the original Iris82 libraries used by Iris85
byte for byte, starting with the Iris77 build objects. The fill patch
changes command state size, so the candidate rebuilt all 65 HasVK
objects per ABI before relinking. The five modified source hashes
matched a separate replay. Existing narrowing and unused-function
warnings remained in unmodified files. No clean Mesa build is claimed.

| ABI | Original SHA-256 prefix | Candidate prefix | First batch with reuse off → on |
| --- | --- | --- | --- |
| i686 | d614c5f3ce1e | 5d9e4cbf8d86 | 512 → 129 pixel shader and vertex element commands each |
| x86-64 | 039434ef73fc | 15cb949be6c3 | 512 → 129 of each |

The [Joint mixed-fill probe](mixed.cpp) rebuilt byte-identically for
both ABIs. Its 512 regions vary the fill values, alignment and lengths.
For each ABI, the original, candidate off and candidate on all recorded
24 submissions in the no-op DRM model under QEMU. The disabled candidate
matched the original model log byte for byte. The model never executes
the GPU commands. **All six readbacks failed** with 243,520 mismatches
and exit 16 as expected. No result here is a pixel pass.

Four separate verbose traces hit the 55 second limit after capturing
the first full batch. Only that first batch is compared. The
[Rust verifier](packets.rs) checks the command order for every draw,
including the first aligned fill after incompatible formats. All 512
draws, vertex buffer updates and pixel shader bindings remained in
each batch. The 74.8% reduction applies only to the two state commands
counted above. It cannot predict the wall-time improvement.

The original Project 4 control rejects the model's preload with
`Unexpected override` before Vulkan initialization. The guard was left
intact. Physical runs used the original binaries without the model.

## Reproduction

Use the [Mesa base](../README.md) and the Command OS checkout with
the shared Mesa patches available. Set WORK to an existing private
directory and MESA to the local Mesa repository. From the OS root run

```sh
HERE="$PWD/components/intel/mesa/iris86"
rustc --edition 2021 -D warnings --test "$HERE/../iris67/replay.rs" -o "$WORK/test-replay"
"$WORK/test-replay"
rustc --edition 2021 -D warnings "$HERE/../iris67/replay.rs" -o "$WORK/replay"
"$WORK/replay" "$MESA" --export-iris86-fill "$WORK/mesa"
```

The 79-patch export reaches tree
`5b1f4357916725988aedc6bcf7570e76f7696166` and reverses through
`88ae56069308747dc3244fade0f89356ceb6ccec` to the original tree.
Use the [HasVK build instructions](../iris67/README.md) in isolated
build directories. Use the exported vulkan.sym. Compile mixed.cpp
with the corresponding Intel g++, -O2 -std=c++17, Mesa include
directory and matching libvulkan.so.1. Keep the model out of hardware kits.

In the private lab86 directory verify the saved receipts with

```sh
shasum -a256 -c "$HERE/RESULTS.sha256"
rustc --edition 2021 -D warnings --test "$HERE/packets.rs" -o test-packets
./test-packets
rustc --edition 2021 -D warnings "$HERE/packets.rs" -o packets
./packets offline | diff - packets.log
shasum -a256 -c "$HERE/HARDWARE.sha256"
rustc --edition 2021 -D warnings --test "$HERE/hardware.rs" -o hw-tests
./hw-tests
rustc --edition 2021 -D warnings "$HERE/hardware.rs" -o hw-audit
./hw-audit . | diff - hardware.tsv
```

The trace extracts contain the third field of three-field lines
beginning with a hexadecimal address and naming a 3D packet, through
the first `MODEL bos=6` submission line inclusive. The separate
untraced model logs provide the 24-submission checks.

The physical audit uses the adjacent lab85/project receipts for the
baseline binaries, shader list, boot, kernel and process monitor.
