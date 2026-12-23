# Pi 5 FP32 workgroup sweep

## Physical result on 21 December 2026

Two independent vec4 chains, unroll 32 per chain, produced **105.48 GFLOPS**
at a local size of 192 on the Pi 5. A size of 16 produced **70.97 GFLOPS**
on the same shader. The median paired gain was **48.63%**. Sizes 48 and
96 were within 0.1% of 192. Treat these as a leading group.

| Local size X | Median GFLOPS | Median paired change vs 16 |
|---:|---:|---:|
| 16 | 70.9668 | baseline |
| 32 | 94.2170 | +32.70% |
| 48 | 105.4194 | +48.49% |
| 64 | 94.3113 | +32.89% |
| 96 | 105.4817 | +48.62% |
| 128 | 102.7464 | +44.75% |
| 192 | 105.4809 | +48.63% |
| 256 | 102.9126 | +44.96% |

The operator used boardup3, boot 0492d1de and installed V3DV
8bb810b789f5e76a95b8e142392beab5c00316cb9fe2f5bf70da1c64f21e9a37.
Five launches of b3 mode 3 were recorded as ocsweep05, 09, 10, 11, 12.
Each captured one 500 MHz sample followed by 15 at 1,150 MHz.
The highest sampled temperature was 49.6 °C. No clock change was part
of this test. Each launch matched 96 global and client compute jobs by
aggregate engine time, with 83 clean reset checks. The 192 medians
spanned 105.3840 to 105.5724 GFLOPS. The score uses the median
submit-to-fence latency within a launch, then the median of five launch
scores. The gain is the median of ratios within launches.

The [libpiquito experiment](https://github.com/peterheb/libpiquito/blob/main/docs/VULKAN_PI5.md#videocore-vii-compute-microbenchmarks)
motivated the width sweep. Its 75.53 GFLOPS at 960 MHz used a different
kernel and software stack. The [QPU architecture](https://github.com/Idein/py-videocore7#about-videocore-vii-qpu)
allows paired FP32 add and multiply. At 1,150 MHz, 96 operations per clock
would give a 110.4 GFLOPS arithmetic ceiling. Clock samples are discrete.
These are short, warm arithmetic timings. They do not establish continuous
throughput, a stock OS speedup, performance on matrices or game FPS.

The earlier 66.713 result used groups of 16 and two vec4 chains with
unroll 8 over 65,536 invocations. b3 mode 1 carries that arithmetic over
to 49,152 invocations with ID tags. The three launches ocsweep01, 02, 08
give 67.2435 at 16 and 97.8652 at 192. The change in grid and tags
precludes combining old and new scores. The remaining 03, 04, 06 and 07
were single screening launches of b3 modes 0, 2, 4 and 5. All twelve
matched both SHA lists and replayed byte-exactly through read.rs.
The [bounded vkpeak comparison](../../fps-suite/RESULTS-1221.md) stays separate.

## Method

Each independent process selects one mode and runs all eight widths with
exactly 49,152 invocations. Round zero checks a statistics query for every
width. Round one warms without queries. The following eight rounds use
a balanced order so each width gets each position once. Time includes
submission and waiting for a fence. Allocation, compilation, clearing the
host buffer, checking all outputs and reading counters are outside the
timer. An additional compute engine rate uses logical-client CSD deltas.
The process checks 444,432 words per dispatch, including 4 KiB guards
on both sides, unused storage and a workgroup/local-index tag for each
invocation. Identical duplicate writes would be invisible to readback
alone. The query round independently checks invocation totals.

| Build | Modes 0 through 5 in order | Nominal FLOP per dispatch |
|---|---|---:|
| b1 | scalar chains 1, 2, 4, 8 then two vec2 chains, one vec4 | 100,663,296 |
| b2 | two scalar chains with 8, 16, 32, 64, 128, 256 scalar updates per loop | 100,663,296 |
| b3 | vec4 chains × unroll per chain 1×16, 2×8, 2×16, 2×32, 2×64, 2×4 | 805,306,368 |

Count one multiply and one add for each component update. Exclude setup,
indexing, loop control and output. b1/b2 take a runtime multiplier and
bias from the buffer, using a half on the first round and unity later.
b3 alternates exact powers of two with an exact affine CPU reference.
Every b3 lane performs 2,048 vec4 updates. Different chain counts have
different output traffic. Compare widths within the same mode.

## Reproduction and verification

Use separate private Linux ARM64 working directories for b1, b2 and b3.
Copy sweep.cpp, generate.cpp, long.cpp, all three top-level patches and
../grouping/live.hpp. Apply live.patch with patch -p1 --fuzz=0.
For b1 use generate.cpp and no other change. For b2 apply unroll.patch
and define SWEEP_UNROLL for both generator and client. For b3 apply
long.patch instead and use long.cpp. The following commands illustrate b3.
Use the existing readback headers under pi5/vk14/regressions/uniform-buffers/readback
for GUARD and the matching SDK, libdrm and Vulkan headers.

```sh
g++ -std=c++17 -Wall -Wextra -Werror long.cpp -o generator
./generator
for i in 0 1 2 3 4 5; do
  glslangValidator -V --target-env vulkan1.2 "$i.comp" -o "$i.spv"
  spirv-val --target-env vulkan1.2 "$i.spv"
  spirv-dis "$i.spv" > "$i.asm"
done
{
  echo 'static const std::vector<uint32_t> programs[6]={'
  for i in 0 1 2 3 4 5; do
    echo '{'
    od -An -tu4 -v "$i.spv" | awk '{for(i=1;i<=NF;i++)printf "%su,",$i;print ""}'
    echo '},'
  done
  echo '};'
} >programs.hpp
g++ -std=c++17 -g0 -O2 -Wall -Wextra -Werror -Iinclude -I"$GUARD" \
  -I/usr/include/libdrm -fstack-protector-strong -D_FORTIFY_SOURCE=3 \
  -fPIE -pie -Wl,-z,relro,-z,now -pthread -s sweep.cpp -l:libvulkan.so.1 -DON_PI -o sweep
```

Compare generated inputs to programs.sha256. The M5 builds used glslang
15.1.0, SPIR-V Tools 2025.1~rc1 and the same observer as grouping.
Replace ON_PI by SOFTWARE_REFERENCE for the no-device llvmpipe reference
or TRACE_ONLY for no-device compiler capture. Neither may score. All 1,440
reference dispatches passed. Two matching V3DV trace passes for all three
builds showed 16 workgroups per supergroup and 3,072 batches per main
dispatch, including the query round. No measured shader spilled. The b1
mode 1 and b2 mode 3 SPIR-V hashes are identical by design. In b3 the
largest unroll emitted 468 paired instructions for 512 updates in the
body, down proportionally from 255 for 256 at unroll 32. See codegen.csv
for static counts and backwards branch spans, which include control flow.

Build read.rs, rank.rs and audit.rs individually with rustc --edition=2021
-Dwarnings -O. Test with rustc --edition=2021 --test rank.rs. Run audit
on the retained sweep21/raw directory containing b1.out, b2.out, b3.out,
t1.root, t2.long and t3.pairedrun. Compare stdout to codegen.csv.
The M5 working roots relative to ~/Developer/command-build are
pi-kernel-r27/sweep21.FLourxve for clients and command-os/work/sweep21.w9zcldS7
for the compiler captures. The original M5 check is final.log.

The operator checks executable and driver hashes, the sole ICD and live
mappings, boot and client identity, clocks, cooling, kernel health,
CSD totals, exit and restoration separately. Preserve both raw streams.
Only the operator runs a physical process with arguments MODE and the
read-only absolute driver ELF path, via the render-only sandbox with the
prior G handshake within 8 seconds, 15-second alarm and 250 ms fence bound.
b3 has SHA-256 626b9dc15d18ef4ad01039ef2a88343226f34f8cfa0dcfad866367bf7939c4f3.
No test requires installing software. Read the records from pi-updates.

```sh
shasum -a 256 -c "$SOURCE/physical.sha256"
for d in ocsweep{05,09,10,11,12}; do
  (cd "$d" && shasum -a 256 -c verified.sha && shasum -a 256 -c actual.sha)
  "$BIN/read" command-long 3 "$d/stdout" "$d/stderr" | cmp - "$d/results.csv"
done
"$BIN/rank" command-long 3 ocsweep{05,09,10,11,12}/{stdout,stderr} | cmp - "$SOURCE/measured.csv"
```

Use command or command-loop for b1 or b2. The reader prints p95 as
the largest of eight samples by nearest rank. rank flags a width for
retesting when at least four launches improve both wall and engine rates
without worse tail latency, and median paired gain reaches 2%. This is a
screening policy only. Keep clock, boot, driver, workload and binary pins
matched externally. Never mix different driver arms in one set.

The [isolated dispatch experiment](wave/README.md) improved smaller
workgroups without requiring a shader change. Its two experimental runs
are separate from all twelve installed-driver launches above.
