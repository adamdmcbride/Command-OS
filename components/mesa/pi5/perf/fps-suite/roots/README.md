# Exact Pi GL root and quotient experiment

Private comparison against 4c6351b5, the [tiled back-buffer control](../dri3/README.md).
These are compiler probes and an optional extra pixel diagnostic. The
[physical scores](../RESULTS-1221.md) predate this arithmetic change.

## Arithmetic

Apply ../dri3/tile.patch and then arith.patch to the private de4ef023
Mesa export, in a fresh tree. arith.patch includes the applicable product
changes from [the narrower trial](../phong/README.md). Do not stack those
two arithmetic patches. Reverse them in reverse application order.

The old reciprocal square root estimate used two Newton steps on
[1,4). Instead keep the leading mantissa in [16384,32767] for both
exponent parities. Subtract it from 40700 and square. The difference
stays in [7933,24316], its square fits in 30 bits, and shifting right
14 before multiplying by 9614 or 6798 keeps the next product below
2^29. The two quadratic fits approximate 2^14 / sqrt(mantissa) and
2^14 / sqrt(2 * mantissa), with mantissa interpreted in Q14. Their
offsets are 11042 and 7808. One Newton correction then uses the same
Q13 input as the parent. The residual correction, root rounding,
second reciprocal rounding and exceptional-value policy remain in place.

A normal division quotient before its final increment is at most
0xffffff. With the numerator below the divisor, the exact significand
is bounded by 2^24 times (1 - 1/divisor), and the divisor is smaller
than 2^24. Otherwise the largest numerator is 0xffffff and the
smallest divisor is 0x800000. The existing correction rounds to the
nearest significand or its predecessor. This permits an unsigned
24-bit multiply in the final residual. For the reciprocal of the
rounded root, 2^24 is possible only with a root significand of
0x800000, whose product already vanishes modulo 2^32.

## Reproduce the numeric checks

Use original headers in prev and the patched versions in patch. Run
the predecessor comparison in the same directory as those two folders,
and the independent reference with the patched header on the include path.

```sh
c++ -std=c++17 -O2 -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=all ../phong/equivalence.cpp -I. -o compare
./compare
c++ -std=c++17 -O2 -Wall -Wextra -Werror -fsanitize=undefined -fno-sanitize-recover=all oracle.cpp -Ipatch -o oracle
./oracle
```

The first program checks 100663376 parent comparisons. The second
checks 117441536 independently calculated results. It brackets the
integer square root with exact squares and uses exact integer remainders
for division. Both exponent parities of every normalized mantissa run
through the ordinary and vertex paths. The reciprocal reference divides
by the rounded root. Division samples six numerators per mantissa plus
1024 signed edge combinations. This does not exhaust all operand pairs.

## Compiler replay

Build probe.cpp against ARM64 EGL and GLESv2 in the private Mesa SDK.
Run it from the glmark2 shader data directory with V3D_DEBUG=shaderdb,
the no-device V3D shim and each pinned provider, keeping one stdout and
stderr pair per mode and precision. See the M5 review launch below.
The templates represent individual shader stages of all 11 ES scenes.
Constants and light positions are diagnostic inputs. This is not a
capture of programs issued by glmark2. Texture sampling uses a 1x1
stand-in. Effect2d uses the default center-only 3x3 filter from
[scene-effect-2d.cpp](https://github.com/glmark2/glmark2/blob/2023.01/src/scene-effect-2d.cpp#L38-L43).
Flat, nodiv and nonorm remain attribution controls only.

```sh
rustc --edition 2021 -D warnings --test report.rs -o test-report && ./test-report
rustc --edition 2021 -D warnings report.rs -o report
./report CONTROL_DIR CANDIDATE_DIR root
```

The Rust reader requires all three stage records in order and accepts
only the known shim diagnostic for DRM parameter 4096. It compares highp
with mediump and verifies the base matches the tiled control. It signals
review on added instructions, stalls plus instructions, loops, spills,
fills or lost threads. Check uniforms and temporary counts separately.

## Separate arithmetic readback

Preserve the original [three-frame client](../dri3/compare.cpp) and
run it unchanged on both arms. Build a second diagnostic from a copy
in this directory. Only that copy requests ES 3 and an extra draw.

```sh
cp ../dri3/compare.cpp check.cpp
patch -p1 < check.patch
g++ -std=c++17 -Wall -Wextra -Werror -O2 check.cpp -lEGL -lGLESv2 -lX11 -o check
./check --selftest
```

Require a positive temporary nested display, an independent provider
and renderer check, the existing external wall and thermal supervision,
and the READY/G handshake. In addition to the three frames require
ARITH_PASS pixels=16384 words=65536 and PIXELS_OK. The extra draw reads
bit patterns from an unsigned texture and checks sqrt, inversesqrt,
division and a per-pixel ID in an integer framebuffer. It uses a one
second fence deadline and checks both memory guards. The exact contract
is internal to this driver. It does not certify a general GLES
precision requirement. Never use the inspection macro in a live build.
The separate inspect.cpp requires COMPILER_INSPECTION_ONLY and is for
a no-device shader compilation check. It supplies no pixel evidence.

Preserve a mismatch for review. Keep caches separate between providers.
Only after the operator's correctness checks should either arm run the
unaltered es.argv with matched observation and presentation controls.
Keep any trace out of scored runs. Stop on unexpected provider mappings,
diagnostics, thermal or reset alarms. No system installation is required.

## M5 evidence, 21 December

The private work paths below are relative to
`~/Developer/command-build/command-os/work`. Inputs were the same
de4ef023 export at Mesa 5040b58efe and the same GL SDK. The display
build applied tile.patch, reproduced 4c6351b5 byte for byte, then
applied arith.patch. Its reverse matched c6068867 and both adjacent
libraries. The final checkout diff was empty. No mock or diagnostic
was linked into the proposed library. No installed files changed.

- root21.r97NnlDX/r1/out/libgallium-27.0.0-devel.so, 22428200 bytes,
  `94323c6385f9d7fed98fd49ffce1dfdc0629e701ff366c9bd23c7cdfde921a9d`.
  artifacts.sha digest
  `09cd5bc6765a8de1ffac867298be475a76c22daf9c7cea27398552421695f007`.
  Keep r1 and r2 as incomplete probe runs. The build had already
  reversed before the probe failed on missing terrain precision and
  refraction constants. r3 resolved those inputs for 10 scene probes.
- check21.nzWWGXEv/c2/check, 76400 bytes,
  `68213402bf60b784c4f60f39826bdf2e5d90dc7b5129a8539f406a902bdb4ddb`.
  Dynamic dependencies include EGL, GLESv2, X11, libstdc++, libm,
  libgcc_s and libc. This is the extra unscored ES 3 client. Preserve
  8ab44ac0 as the regular RGB and RGBA control. The guest validated
  the two CPU oracles, three synthetic frames, 27 mutations and five
  display refusals. It compiled the extra shader through installed,
  tiled and trial libraries using the shim. Fragment instructions
  were 112, 112 and 104. No hardware readback occurred in that job.
- check21.nzWWGXEv/review/k2 contains the complete compiler replay
  including effect2d. Use it for both directories to report.rs.
  check21.nzWWGXEv/verified.sha covers 186 records with manifest digest
  `cf9dab8561744bf44abe1742a796fe69b68a254e65854e87602220cb8a8895a4`.
  The initial c1 and k1 attempts stopped before entry when the Linux
  guest had less than 5 GiB free. The smaller checks used a 256 MiB
  tmpfs plus 128 MiB for the SDK overlay and required 2 GiB available.
  All private mounts were released. The VM stayed running.

The same DRI3 patch passed 7680 policy cases and 25600 modeled
allocation routes, including 20 deliberately failed allocation attempts.
The GL library NEEDED list matched the original. EGL and GBM hashes
were unchanged. No shader benchmark timing is inferred from these tests.

### Generated instruction counts

Each row is one representative shader pair. Both precision choices
matched. F, V and B are the fragment, vertex and binning programs.
The installed compiler and the tiled control agreed. The comparison
is tiled control to 94323c63. Of 33 stages, 13 are shorter, 20 have
the same length and none lost threads or added spills.

| Probe | F | V | B |
|---|---:|---:|---:|
| Phong (full) | 297 → 286 | 127 → 123 | 30 |
| terrain | 386 → 381 | 309 → 286 | 128 → 123 |
| jellyfish | 20 | 689 → 660 | 174 |
| bump-normals | 104 → 97 | 35 | 30 |
| light-refract | 507 → 495 | 140 → 137 | 30 |
| shadow | 146 → 145 | 46 | 28 |
| ideas-logo | 484 → 481 | 259 → 246 | 50 |
| light-basic | 10 | 112 → 105 | 30 |
| desktop | 9 | 15 | 12 |
| pulsar | 18 | 43 | 30 |
| effect2d | 9 | 17 | 12 |

The full Phong fragment shader still uses two threads and 34 temporary
registers. Terrain rises from 52 to 55 temporaries in the fragment
stage and refraction from 63 to 64. The ideas logo retains seven spills
and seven fills. A shorter program can still run slower. Hardware
readback and matched operator tests remain necessary.

### Alternative builds held back

The M5 replay in quotient21.CesAizCj/q3 reproduced 94323c63
byte for byte, including with four build jobs and a smaller 1800 MiB
scratch limit. Earlier 5 GiB preflights stopped before compilation.
The smaller build required 4 GiB available and used the same input
pins. The q3 run used the ten scene probes available at r3 and all
three attribution controls. It fully reversed to c6068867. The
336-entry check.sha digest is
`9705f0f7193432dabe6d737ad8fab824568c8ded36fff440a47c5213b0423a76`.

The fragment scheduling pressure thresholds 14 and 8 against the
original 24 left the Phong fragment shader at 286 instructions,
34 temporaries and two threads. The threshold 14 trade improved
bump normals by one instruction but lengthened the division-free
diagnostic by five relative to 94323c63. No threshold change was
included. A separate min/max exceptional division classification
(21b21330 at threshold 24) grew shadow from 146 to 147 instructions
and the ideas vertex program from 259 to 270, despite gaining two
threads on the latter. All three versions of that change are held
back from the Pi comparison.
