# V3D fragment scheduling on the M3

Private experiment on Mesa 34ca3df8d28032be40f5f6ff37053dc8e1cb340f.
[retry.patch](retry.patch) lets V3D 7.1 try an alternate register pressure
threshold on a limited subset of four-thread arithmetic fragments. It
starts from a fresh clone after the original compile succeeds. Keep the
first result unless the second has fewer instructions, equal threads,
no spills or fills and no increase in uniform count or reported stalls.
This can cost an extra compilation on a cache miss. The compiler is
shared with Vulkan. Review that path separately before integration.

The [336 records](records.txt) cover 14 shader pairs in two precisions
and four header configurations before the change, after it and after
reversal. Each record represents two independent processes with identical
code bytes, stdout and stderr. Hashes are SHA-256 of emitted QPU words.
The four changed rows are full Phong at both precisions with gate alone
and gate plus [shared](../matrix/shared.patch). They emit 218 instead of
225 instructions and one instead of two reported stalls. Both use four
threads, 42 uniforms, 29 temporaries and zero spills or fills. The other
108 rows had identical QPU bytes. Reversal matched every initial row.

The result only applies to this compiler model. The separate [Linux
driver capture](../matrix/README.md) emitted 227 for the same lighting
case. The historical I header on the M3 emitted 210 with two threads.
No frame rate, physical output, full-driver or conformance result follows.
The current Pi selection is unchanged.

## Reproduction

The M3 scratch directory is command-build/gfx-defaults-1220/pressure22/nir22.
Use a separate directory for each replay. The Mesa source is the local
command-build/claude-vk14-ref/mesa-main checkout. Start with vir.c SHA-256
7713dc7a5ecd0121aff5fe1543faa3d2c21ba885270ecaa07bda0d13464c23ef.
Apply retry.patch with patch -f -F0 -p1 at the checkout root. The expected
result is 400c08628b1b57e04e20fb88093bcf7543330c574254f64b6e8b43b8fa01e651.
Reverse with -R and verify the initial hash.

Use [objects.txt](objects.txt) for the Mesa source list. Generate the
usual NIR, Broadcom 4.2 and 7.1 packets, GLSL, format and built-in sources
using the local Mesa generators. The scratch cfg, vcfg, gcfg and gnames
record the Apple clang flags and source list. Use GNU11 and C++20, -Os,
assertions enabled, portable BLAKE3, zlib and dead stripping. For Apple
Bison 2.3 the generator inputs used %pure-parser and %error-verbose.
Build [adapter.cpp](adapter.cpp) with -Wno-c++11-narrowing for the Mesa
headers. Its cxx.inc comes from lines 574–652 of the pinned v3d_screen.c
with a nir_lower_int64_options cast around the initializer on lines
47–60 of the extract. Only the adapter models colors, uniform locations,
compiler options and shader keys. The aborting stub for the optional
byte-variant test must remain unreachable.

Generate inputs with [texts.cpp](texts.cpp) from the glmark2-data/shaders
directory and pass precision, workload and absolute output directory.
The cases come from improve21.JS9JNtYM/d39/mixroot.*p.*.err. Link
[suite.cpp](suite.cpp) with the adapter and objects once per header set.
Run each vertex/fragment pair in a fresh process with WORDS set to a
new binary path. The standalone linker uses the ES 300 resource profile
for vertex texture samplers and unversioned ES shader sources. The
simplified binding setup does not reproduce the complete GL state tracker.
The successful scratch replay22a.sh records the compare and reverse steps.
Its predecessor stopped on a wrong strip level before the candidate build.

## Separate division experiments

[inputs.sha](inputs.sha) identifies the gate, shared and experimental
headers. Apply [vec](vec.patch) or [tight](tight.patch) separately to
[gate](../gate.patch), never cumulatively. Both admit structured fragment
entry blocks with a repeated scalar divisor or a broadcast vec3. The
former handles +1, the latter also handles each adjacent positive float.
Both fall back to cloned original operations. Full Phong emits 274 and
288 static words respectively. The alternate scheduling attempt failed
register allocation for vec and was longer for tight. Both retained the
original successful program. Keep these branches out of the default.
Mixed lanes can pay for both paths and mesh coverage is unknown.

With the reference from throughput22/shader, compile [around.cpp](around.cpp)
against tight with -ffp-contract=off. Optimized and ASan/UBSan runs each
matched all 2^32 inputs for each of the three denominators. [fold.cpp](fold.cpp)
binds inputs after actual NIR lowering, then runs constant folding and
checks 1,152 scalar results per configuration including exceptional values.
[Results](results.txt) include vec, tight and an exploratory +1 variant.
The PC independently tested the timing reader on two 121-draw software
traces. These tests did not run a Pi GPU.

Next compare the complete ARM64 driver, including cold compilation time,
then use the coordinated [offscreen probe](../livew/README.md). A matched
windowed stock comparison is still needed to assess the score.
