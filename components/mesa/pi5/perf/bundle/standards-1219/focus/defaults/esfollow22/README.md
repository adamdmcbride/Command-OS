# OpenGL ES performance and precision follow-up

Private experiments for the Pi. The latest relevant 11-scene physical
comparison is still 335 on Command against 428 on Raspberry Pi OS. The
original installed result in that comparison was 186. A separate tiled
buffer trial reached 320. Phong scored 299 against 652 on stock. Different
desktops and OS images limit causal attribution. No new Pi score, default
selection, kernel change or conformance result is claimed here.

## Rebuild order

Start from Mesa 5040b58efe and the de4ef023 export. The eight predecessor
files in [stack.sha](stack.sha) are pinned in application order and were
checked in improve21.JS9JNtYM under command-build. Use the copies in
command-os/work/improve21.JS9JNtYM on the M5 only after checking the pins.
The last predecessor is the private I build (526fcecd). Do not start the
series from improve21's base directory. Its two headers already include
arith.patch. A first disposable replay made that mistake and was discarded.
The corrected zero-fuzz reverse and forward replay through all the
arithmetic changes recovered both original headers, beginning 7961d3ea
and ddf142fa respectively. It matched the [I headers](../throughput22/shader/base)
after mixroot-only.patch.

Use the following independent steps in a new scratch directory.

1. Test [checked.patch](tile/checked.patch) immediately after tile.patch.
   Its only target is loader_dri3_helper.c. The [loader fixture](tile/README.md)
   exercises failed enumeration, missing metadata and fallback before FD
   export. Both optimized and sanitized runs passed 20,480 cases each.
   No evidence suggests a query failure in the historical Pi benchmark.
2. For the shader series, apply [square.patch](../throughput22/shader/square.patch)
   on I first. This is the base for the [header hashes](arithmetic/expected.sha).
   Compare clamped.patch, packed.patch, then paired.patch cumulatively.
   Keep the allocator experiment separate. Reverse in reverse order.
3. Run the [host checks](REPLAY.md) and [matched presentation reader](display/README.md).
   The archived six-run rehearsal compares C and D, both under Gamescope.
   It recovered 334 and 335. It cannot measure the cost of nesting.

## Findings

* **Inverse square root.** With normalized input 403311c5 and injected seed
  3f190b68 the previous fragment calculation produced 3f190ac2 instead of
  3f190b87. An error bound on the inverse estimate alone does not imply the
  same bound on its product with the input. The old independent bounds on
  each term still apply within their original domain. Clamp the product
  significand directly and keep the inverse offset. The new test validates
  both rounded sqrt and the reciprocal of that rounded sqrt for every
  normalized value in [1,4) and all 63 offsets from −31 through +31 around
  the host's binary32 inverse estimate. The injected counterexample is
  retained. Actual Pi seed values are unknown.
* **Vector division.** Use the normalized floating bit pattern for both
  the SFU and low 24-bit products. The common exponent cancels in the
  difference. Shifting the original numerator by 23 or 24 discards the
  upper bits. Mask the half divisor to recover its exact integer value.
  Share the rebased divisor and defer numerator sign and magnitude.
* **Paired expressions.** When lowering a reciprocal of a square root,
  the earlier pass can emit an internal frsq which the next pass expands
  again. Record only the emitted fragment seed by identity in the existing
  skip list, after integer quantization. At capacity, retain the old path.
  Keep the original swizzles, exponent scaling and integer shortcuts.
  A one-round shortcut disagreed with the oracle on 4,362,792 inputs.
  Direct inversesqrt calls are distinct. No assumption is made that the
  Phong workload uses the paired expression.
* **Presentation.** The matched reader requires one private driver,
  one physical panel and identical display geometry across six runs.
  A uses Gamescope Xwayland. B uses KWin Xwayland directly. Preserve
  immediate swap, scene duration, quality, GPU clocks and thermal policy.
  Check image equivalence, render and TFU activity separately. No graph
  settings or global compositor changes are involved.

| C++ template model | Reachable operations | Peak live expressions |
|---|---:|---:|
| Three divisions with shared denominator | 150 → 145 | 17 → 15 |
| Three scaled paired reciprocal roots | 285 → 147 | 13 → 9 |

The model shares identical expressions, counts in host emission order and
excludes inputs and constants. It does not predict compiler scheduling,
QPU instructions, physical registers, threads, speed or correctness on
silicon. [Raw checks](arithmetic/results.txt) include sanitizer repeats
except for the exhaustive perturbation sweep. The NIR scope test checks
the actual identity list with Mesa structures. A supplemental syntax-only
check passed for all four headers using the host Mesa headers, archived
fused.hpp and fused_nir.hpp and a declaration for stable_ratio::separated.
It did not link Mesa or execute its lowering pipeline.

## Remaining gates

The M5 was unreachable during this work. Rebuild and reverse in the private
ARM64 guest, verify all provider dependencies and compare the existing 42
stages at both precisions, including Phong (I fragment 210 instructions,
2 threads and 33 temporaries). Record spills, fills, uniforms and thread
choice. Check unscaled, scaled and swizzled root pairs, full skip lists
and a separate application frsq. Require the Pi arithmetic sweep, exact
readbacks and tiled presentation tests before considering activation.
The Pi was headless. The paired desktop test must wait for a physical
display and operator review. Benchmark the shader variants separately on
a fixed presentation path. Use the same clocks in any fresh stock comparison.
