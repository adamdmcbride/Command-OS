# Pi 5 active-lane counter study

This independent experiment targets the private de4ef02374f7 export
on Mesa 5040b58efe. Apply active-lanes.patch with git apply in that
export only. Keep the descriptor fix and all deployment changes separate.

The instrumented compute shaders sum a constant one over active lanes
to record pipeline statistics. Use the population count of a ballot
instead. The C++ rule requires a scalar, 32-bit integer addition reduction,
a constant one, no cluster and the compute stage. A ballot records the
active set at the reduction, so it handles short groups and divergence.
No new query features, unconditional atomics or changes to election.
The change also applies to user code matching these conditions.

## Offline replay

M5 ARM64 work/fp32.lu73WK6t (under command-os), study.sha
558e05939eb8f3f05e65a2f9516c7d81b2b57f93136a81673a0b427aabc7ef45.
The older Command driver was ef92b30f. The baseline and reversal
both built e7bd83995c5f5df680df59a97fa14e532fd7bc971b5a1835dc0043c66b38ffbe.
The isolated candidate is f75010bce9a27952704c306e9ac1f2cbd90ad7e1031277edddf6ba8d99000daa.

| QPU instruction words | Old | Baseline | Candidate | Reversed |
|---|---:|---:|---:|---:|
| Scalar | 530 | 603 | 564 | 603 |
| Scalar dual | 283 | 356 | 317 | 356 |
| Vec4 | 111 | 184 | 145 | 184 |
| Vec4 dual | 111 | 184 | 145 | 184 |

The restored instruction streams matched byte for byte. We observed
96 submissions at CFG3 0x110 and CFG4 4096 across all four arms with
the same 65,536 invocations. The active counter still has a branch when
disabled. Fewer instructions in the skipped block need not reduce time.
Run matched trials and verify the active query separately before promotion.

The ARM64 C++17 bounds test checks 524,288 combinations of all 16-lane
masks, wraparound and query enable states. It models the counter only.
Use watch.cpp solely with the V3D noop DRM shim in a guest without
/dev/dri, Mesa's drm-uapi/v3d_drm.h and libdrm development headers.
The lane1/display replay used V3D_DEBUG=cs,qpu,shaderdb,perf on the
bounded MIT [vkpeak](https://github.com/nihui/vkpeak/tree/f37dab4c421781bf047face221dbaf6ae112a5e7)
workload. The first probe's file-size limit blocked the shim backing
store. The second completed both Command builds. Its separate Debian
replay stopped at six submissions with exit 139. No Debian mock timing
or complete trace is used here.

## Physical timing reader

Compile measure.rs with rustc --edition=2021 -O. Pass the previously
validated ABBA log, fp32-scalar or fp32-vec4, and process count.
The controller remains responsible for physical identity, run order,
cooling, resets and driver mapping. Use one pre/post csd row around
BENCH_EXIT 0, followed by six indexed PAIR rows and one score per
process. The reader checked 96 processes across pairs 04, 06, 09,
10 and 11 and rejected 30 altered extracts. The four comparison
arms in the table above are offline. The active-lanes candidate has
no physical result.

The n1/display test compiled nir.cpp with the patched Mesa source
and NIR libraries. Across 2,700 cases it replaced exactly one matching
reduction with bit_count(ballot(true)). The second pass was a no-op.
Controls varied stage, vector width, bit width, cluster, operation and
input value. The standalone test examines NIR structure and does not
execute the generated QPU machine code.
