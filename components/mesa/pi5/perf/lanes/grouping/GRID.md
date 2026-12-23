# Full-grid validation of V3DV compute scheduling

Use the library pins from README.md. The test replays the four bounded
FP32 programs at their original grid size, once without and once with
a compute-invocation query. A fifth program checks indexing, finite
arithmetic and a per-index atomic count under the same two conditions.
The command buffer is reset between submissions. Each dispatch has a
250 ms fence deadline and a host read dependency.

## Why check both kinds of output?

The timing program has no readback. Its scalar formulas overflow to +Inf
for all indices above one. Index zero gives +0 and index one gives 257
or 258. The vec4 single chain gives +Inf everywhere. For vec4 dual,
the 4,095 positive multiples of 16 give a quiet NaN because the fourth
component combines opposite infinities. Compare these by quiet NaN class
and all other outputs bitwise. These are observations for this build and
input, not a general Vulkan requirement on exceptional floating point values.

The additional program uses 256 dependent finite steps. Every invocation
stores its exact result, the workgroup and local lane signature, and
increments a separate counter at its own index. The CPU oracle iterates
the recurrences independently of the closed forms in grid.hpp. Neither
unwritten locations nor duplicate visits can pass the atomic plane. The
counter belongs to the fifth program only. On the four unmodified programs
the checks are final values, untouched padding, and query totals on their
second executions.

## Offline build and checks

The M5 Linux ARM64 directories under the private build root are
command-os/work/fp32.lu73WK6t and pi-kernel-r27/csq.cM0oyiAE. The fixed
benchmark at pi-kernel-r27/peak.U7Z498yG/p1.out/fixed hashes to
9e979790aec99812953a988d3c03d2c922e7e51b5e136084747394c2126ea791.
The original vkpeak revision is f37dab4c421781bf047face221dbaf6ae112a5e7.
Its ncnn and glslang inputs are in that package's REVIEW.md.

In a guest without /dev/dri, build capture.cpp as a shared C++17 object
with -fPIC -shared -ldl. Use the same compiler replay as README.md with
the object ahead of the observer and noop shim. Start fixed in an empty
private directory with arguments 0 fp32-scalar, then in another with
0 fp32-vec4. Require one G on stdin, main with flags 0 and specialization
0=16 for each pipeline. Take code0.spv and code1.spv in order from each
run as modules 0 through 3. Compile grid.comp with glslangValidator -V
--target-env vulkan1.2 -o 4.spv. Verify all SHA-256 values below and
use spirv-val --target-env vulkan1.3 on all five. The first four are
SPIR-V 1.6 with LocalSizeId. No interposition is used on hardware.

```text
2f5bab0b0096ff396eae2ef2e79f388a19fffb3a7901fda4954aa39ec5d03eb6  0.spv
1909e1958af7bcd7165537fe6bd2fd17f94a8977a1f74487763a48dc9363aa0d  1.spv
e22fcca00ee91d8876f5e038ea0e1fec58480b7fd43e5ec841cd005fb5fae037  2.spv
7bcd4e78f9080c5322bdae99d07670580b620ba24482fb6434355d936a070326  3.spv
6d09599a382d34fb8cb1ed74b864d55da6c7c4e57b1b5e15c8d6ff850a392363  4.spv
```

Use BOUNDED.md's programs.hpp generation with programs[5] and indices
0 1 2 3 4. Add -DGROUP_GRID to the C++ flags and --cfg grid to rustc.
Keep -DGROUP_BOUNDED and the existing observer includes for the hardware
build. Add -DSOFTWARE_REFERENCE only for the llvmpipe control. Build
oracle.cpp separately with C++17 -O2 -ffp-contract=off.

The grid3 build produced the following ARM64 pair.

```text
70b8d470fec2cadf932ce5a0c3809cdbdb7cd7301c26f14cdc3d75f8cf187b09  group
91c0d653d9b16b87048f848eb633d397c0dc9d7ed3fb10b7e4f156f50067a75c  reader
```

Keep the parent, mapping, health, 8 s acknowledgment and 15 s outer
deadline requirements from BOUNDED.md. Use separate stdout and stderr.
The ready line is `READY grid dispatches=10 queries=5 bytes=8396800`.
Require 13 DRM observations, ten checks and a final
`GRID_PASS dispatches=10 counts=5 words=20992000`. Use
`reader hardware stdout stderr` only on a complete run with confirmed
exit zero. The storage range is 8 MiB with a separate 4 KiB guard at each
end. Check every word after each dispatch including the unused interior.

The M5 oracle checked 262,144 benchmark results and 65,536 finite results.
Two llvmpipe runs agreed. Eleven injected errors were refused, including
count, availability, finite and exceptional output, tag, atomic and guard
mutations. The grid3.records SHA-256 is
13888737bcdf8a5ada668f5d32258388cd0f508bf932f5e3a3661e3b16b2b4b3.
The earlier cap2 validation used a Vulkan 1.2 target and cap3 omitted
robustness2 in the replay. Both were rejected. The initial CPU check
caught a wrong prediction at index 16 in the dual vector program. The
next run stopped on an old summary string. Those attempts are retained.
A separate rebuild without GROUP_GRID matched the old two software
streams. The first legacy run stopped after those streams with no cause
recorded. gridlegacy2 repeated the full controls successfully. Use revision
752c1d7249c to reproduce the original hardware binary in BOUNDED.md.

## Pi 5 evidence from the hardware owner

On boardup3 the physical grgrid01 and grgrid02 runs used the same client
and reader. Both returned all ten checks and five available counts of
65,536. Each reported 13 clean reset observations, 20 compute jobs
including query housekeeping and matching process and global compute
deltas. Both leases closed. The client used normal storage descriptors
and fences in a separate correctness run. It did not measure the timed
process's memory directly.

| Driver | Compute time for this mix | Operator log SHA-256 |
|---|---:|---|
| Installed b47f8edd | 157.390224 ms | 6e1544f21b047d010d50d35f057ac5b6fa62a0e0ea52a69a13f451171bbd1115 |
| Isolated 3341efa8 | 19.581741 ms | 8186df921a3d65ea72259065516d32855603b0c28fe5eff1ff3e0c3104c5395e |

The separate grtimea2, grtimeb1, grtimeb2, grtimea3 sequence measured
12 displayed scores per driver per mode. Median scalar throughput rose
from 7.73 to 58.325 GFLOPS and vec4 from 8.11 to 63.84. Warm single and
dual scalar median elapsed times over pairs 1 through 5 were 8.971 and
4.352 ms versus 1.126 and 0.577 ms. No clock or occupancy sample isolates
the hardware mechanism. These figures apply to this fixed workload.

The M5 cap4 comparison matches all four application programs across the
fixed benchmark, the grid replay and the two drivers. The 564, 317, 145
and 145 QPU words match individually. An internal query shader is excluded.
CFG4 stays 4,096. CFG3 changes from 0x110 to 0xf010, so 4,096 workgroups
now form 256 supergroups instead of 4,096. This exposes more independent
batches together. A fixed launch cost alone would not explain the larger
time savings for more arithmetic. The result supports a scheduling gain.
Rendering, other shapes and general conformance require independent tests.

## Separate uniform address experiment

Keep uniform.patch out of the paired hardware results. It classifies
load_pipeline_stats_addr_v3d as a uniform in NIR divergence analysis.
This intrinsic reads the same counter address across the dispatch.
The elected lane still issues the atomic operation and the ballot still
counts active lanes. The patch does not remove the running-query check.

In the M5 u1 build, apply uniform.patch to b47f8edd sources, then add
schedule.patch for the combined build. Reverse both in the opposite order.
The parent driver reproduced byte for byte. The u1.display.checks manifest
hash is 1fe0c200429f9ed04897d8aa0544259f005cb74cb0666be7e121283cad652c03.

| Private ARM64 V3DV | SHA-256 |
|---|---|
| Uniform only | a6aeca066f4f3e3e9a2d858242e8ccdd4b196dfc24f0e69185ef696760914787 |
| Uniform plus scheduling | 33409bfcf8bb5d1d6a8106b6a99ded048d03856a35a0c694f321c3667d4d4a72 |

Compare the recorded QPU blocks for each application program separately.
Here they were 5 and 6 for each fixed case and 5, 7, 8 and 9 for grid.
Check the matching shader description and size rather than assuming
these ordinals after a compiler change. Across five arms the fixed
and grid words matched per shader. With the uniform change the four
programs took 558, 311, 139 and 139 instructions, down six each.
The no-query entry branch and delay slots take six instructions instead
of nine. All 23 programs including helper shaders from the 37-group
matrix also shrank by six in two compiler runs. The full-grid and small
dispatch configurations matched the corresponding control in each case.
The CPU mask model passed 524,288 cases. This is compiler evidence only.
Repeat both query tests and profile the isolated candidate on hardware
before making a decision. Graphics-stage counters need separate checks.
