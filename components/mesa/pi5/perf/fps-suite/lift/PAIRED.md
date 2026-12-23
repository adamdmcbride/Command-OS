# Interleaved physical results on boardup3

The best measured private ES build **3c6d12fe** scored 335. Stock
Pi OS scored 428 in the earlier saved runs. All 11 scene medians are
still below stock. Installed Command Gallium c6068867 remains unchanged.
These results cover the requested complete desktop paths and cannot
isolate the driver from compositor differences.

## ES at 1920×1080

The Pi operator tested the [second arithmetic change](README.md#follow-up-on-the-rounded-root-and-overflow-clamp)
on boot 56c52bfa with original clocks, the installed desktop provider,
borderless Gamescope 2ad622fe and the [unchanged 11 scenes](../es.argv).
Only the ES client loaded each private Gallium library. Stock remained
on the earlier Raspberry Pi OS labwc desktop without Gamescope. The
new build passed r23pxd (three RGB and RGBA frames), r23ard (65,536
words) and r23sweepd (67,108,864 words) before measurement. These
checks cover dedicated test images, not complete scene equivalence.

| Arm | Run scores | Median | Gap to stock |
|---|---|---:|---:|
| Stock Pi OS | 428, 428, 428 | 428 | — |
| C, 0014d64f | 333, 334, 334 | 334 | −21.96% |
| D, 3c6d12fe | 335, 335, 336 | 335 | −21.73% |

C1 D1 D2 C2 D3 C3 yielded +2, +1 and +2 points for D within pairs.
The 0.30% difference of medians is small. Compared with the earlier
installed score of 186, D gained 80.1%. That comparison spans boots.
The [full table](paired.tsv) reports all pairs. Phong rose from 290
to 299 FPS and terrain from 20 to 21 FPS. Six medians rose, four
tied and texture declined from 634 to 632. Texture differences in
the three pairs were +1, −7 and +1 FPS.

| Sampled GPU render time | C | D |
|---|---:|---:|
| Sampled seconds | 153.80 | 153.93 |
| ES client ms/s | 715.80 | 715.80 |
| KWin ms/s | 240.06 | 240.37 |
| Global ms/s | 955.87 | 956.18 |

The sampled Gamescope and XWayland render deltas were zero.
The intervals omit setup and lack exact scene boundaries. No matched
stock compositor counters exist. esend23 reported no temporary
workers, 704 kernel records with zero faults, automatic cooling and
both leases closed. No driver was installed.

## Independent replay

Use the operator receipts unmodified. The score reader checks order on
this boot as well as the pinned provider, surface,
scene settings, FPS rows and closure. The earlier reader modes remain
available without the paired argument. Negative tests rejected repeated
samples, swapped ordering, a wrong binary pin, a changed shading mode,
duplicate provider maps, a substituted texture row and another boot.

```bash
set -eu
for d in "$U"/afesstock0{1,2,3} "$U"/afesr23{c,d}{1,2,3} "$U"/r23{pxd,ard,sweepd,lane}; do
    (cd "$d" && shasum -a 256 -c --status actual.sha && shasum -a 256 -c --status verified.sha)
done
(cd "$U/esend23" && shasum -a 256 -c --status actual.sha)
for name in render compare; do
    rustc --edition 2021 -Dwarnings --test "$SRC/$name.rs" -o tests
    ./tests
    rustc --edition 2021 -Dwarnings "$SRC/$name.rs" -o "$name"
done
./compare "$U" paired > scores
diff -u "$SRC/paired.tsv" scores
./render "$U" paired > intervals
awk 'NR>1 {a=substr($1,1,8); t[a]+=$4; c[a]+=$4*$5; w[a]+=$4*$8; g[a]+=$4*$9}
END {for(a in t) print a,t[a],c[a]/t[a],w[a]/t[a],g[a]/t[a]}' intervals
```

## Streaming memory

The same boot ran [the ARM64 trial](README.md#single-worker-arm64-memory-trial)
in r23lane. Eight fresh single-worker processes alternated in the
order serial, stream, stream, serial, stream, serial, serial, stream.
Both arms had 258 median minor faults and zero major fault deltas.

| Operation, ms | Serial | Stream | Change |
|---|---:|---:|---:|
| Cold fill | 4.5132 | 4.4873 | −0.58% |
| Sequential read | 1.1843 | 1.1804 | −0.33% |
| Stride 4051 | 16.1728 | 16.1781 | +0.03% |

The ranges overlap. Neither the host gains nor these small differences
support enabling streaming by default. The original stock comparison
still stands. No kernel, allocator or system policy was changed.
