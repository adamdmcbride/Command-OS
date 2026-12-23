# A Phong control that keeps w live

This comparison isolates one candidate cost for the ES gap. The earlier
shader deleting division also deleted the need to interpolate w. In the
[archived M5 compiler outputs](compile.sha) under improve21.JS9JNtYM,
the highp I build generated the following programs.

| Shader | Fragment instructions | Fragment threads | Fragment temporaries | Vertex instructions |
|---|---:|---:|---:|---:|
| Full | 210 | 2 | 33 | 106 |
| Remove division | 122 | 4 | 27 | 99 |
| Remove normalization | 125 | 4 | 26 | 106 |
| Flat | 6 | 4 | 1 | 32 |

These are compiler statistics with no raster work. The captures retain
the no-device ioctl diagnostic. They do not measure the installed driver.
For the new mulw and rawmul controls replace x / w with x * w, keeping
the same varying and ModelViewMatrix. Hardware compiler reports for these
controls are still needed. The experiment runs with w = 1 and constant +Z
normals. It must not be applied to an application as a shortcut.

## Reproduce the offline checks

Apply [phong.patch](phong.patch) with patch -F0 -p1 to a fresh copy of
[render.cpp](../render.cpp) before the compile in [REPLAY](../REPLAY.md).
The result starts 45780a19. The M3 archive is under command-build at
gfx-defaults-1220/pressure22/render22/livew. The client, shader inputs,
control results, build recipe and first stop are in [offline.sha](offline.sha).
The job stopped when the imports differed. The exact difference was one
added read@GLIBC_2.17 for the start signal, checked independently against
the [old](../imports.txt) and [new](imports.txt) lists. No other import
changed. Both apply and reverse matched byte for byte.

Run the following additional software-only checks in the same ANGLE
environment. The reference executable and output files belong in scratch.

```bash
(cd "$L"
 export VK_ICD_FILENAMES="$L/vk_swiftshader_icd.json"
 for witness in w2 tilt; do
   "$work/ref" "$witness" >"$work/$witness"
   sed 's/ wall=.*//' "$work/$witness" | cmp - "$SRC/livew/$witness.txt"
 done
 rc=0
 "$work/ref" sample >"$work/sample" 2>&1 || rc=$?
 test "$rc" = 2
 grep -F 'pixel==samples[m]' "$work/sample")
rustc --edition 2021 -Dwarnings --cfg live_w --test "$SRC/read.rs" -o tests
./tests
rustc --edition 2021 -Dwarnings --cfg live_w "$SRC/read.rs" -o reader
for f in ref1 ref2; do ./reader software <"$f"; done
```

The two 121-draw executions agreed after removing times. Each of the
13 full reads checked 144 pixels against the lighting equation and
hashed the whole image. Each of the other 108 draws checked all four
bytes at (900,540) against that variant's first full read. The displayed
hash on sample draws is the cached full hash. Flipping the blue byte on
draw 44 and corrupting the full read on draw 2 each stopped the test.

[Doubling w](w2.txt) separated full from mulw and nonorm from rawmul.
Full still matched unit. [Tilting one vertex normal](tilt.txt) separated
full from unit while both multiply controls matched their division peers.
The independent analytic grid passed on all seven draws of each witness.
[software.txt](software.txt) has placeholder durations for parser tests.

## Timing validity

The old reader accepted a synthetic 39,999,999,999 ns for every draw
against a 2.13 second reset log. Keep that failure. The updated reader
limits wall and engine time to the interval from the end of the before
sample to the start of the finished sample, plus at most 999 ns from
truncating the clock. It bounds the totals against the external interval.
It also checks the sum of all draw render times against the external
render delta. Both reader configurations passed four tests each. In a
parser-only control, combine the archived apies01 log's 364 reset lines
with synthetic stdout and reported times of 1 and 8 ns. The parser
accepted a total of 968 ns and refused 967, a reset, a missing final
record, an ID change and the oversized wall times. This control has no
performance meaning.

Use draws 44 to 115 inclusive. They have a single-pixel read each.
Every mode takes each position twice and precedes each other mode six
times out of twelve. The paired median of (full − mulw) − (nonorm −
rawmul) measures the interaction with normalization. A timing difference
can include scheduling, instruction count and register pressure. It
does not isolate the latency of one machine instruction.

## Physical review only

Use the original [guard requirements](../REPLAY.md#physical-prerequisites)
with the updated 702,248-byte client, SHA-256
6512a0ea718a4c779c06565978276d8b848496ae65cc225485ae5c2310a2bdb2.
No arguments. Preserve a dedicated stdin pipe. The operator must check
the current ABI and the process, maps, DRM client and health after
LIVE_W and READY. Only then send one byte G to stdin. Timeout, a closed
pipe or another byte stops before the first draw. The 40 second alarm
includes admission. Observe DRAW 121 and collect end evidence within the
two-second pause. Require successful final status, unchanged mappings,
the external render rise and the operator's independent postflight.
Read the complete unmodified stdout and stderr separately. Use only
the reader built with --cfg live_w and the exact observed GL version.

```bash
./reader hardware stderr "$ID" "$LO_US" "$HI_US" "$RENDER_DELTA_NS" "$GL_VERSION" <stdout
```

Both bounds must use the same monotonic clock and enclose all samples.
No hardware request authorizes a selector change. This is an offscreen
latency test. A stock comparison still requires matching conditions.
