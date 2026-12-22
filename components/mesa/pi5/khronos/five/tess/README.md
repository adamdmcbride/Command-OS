# Tessellation writes and Vulkan pipeline reuse

These are private M5 ARM64 trials. The guest has no DRM device. All new
driver comparisons below use the V3D compiler and the no-device shim.
The separate CPU renderers supply the pixel and memory controls. This
directory does not select a driver, change API versions or qualify a port.

## Two separate findings

1. The control and evaluation shaders in these tests each issue a storage
   write and an unused-result atomic increment. Both V3D binning and
   rendering contained the updates. [compiler.patch](compiler.patch)
   keeps the updates in binning, including when rasterization is
   discarded. It removes the render copies before statistics and output
   lowering, and changes the Vulkan key for pipelines with tessellation.
   A consumed atomic, texture operation or non-reorderable read or
   barrier leaves the shader alone. This is a local independence check,
   not a general analysis of interactions between stages. Do not infer
   an exact physical invocation count from the compiled text. See the
   [Vulkan invocation rules](https://docs.vulkan.org/spec/latest/chapters/shaders.html).
2. Vulkan pipeline lookup could reuse the same shader across different
   statistics or min/max sampler settings. The compiler selects different
   code when statistics are enabled. [feature.patch](feature.patch)
   uses the same three effective bits for shader compilation and both
   pipeline lookups. The third bit covers null descriptors, which were
   already distinguished in this workload. Enabling primitive generation
   queries alone and enabling pipeline statistics alone both select the
   statistics path. That pair must continue to share the key in this test.

| Render program | Control | Trial | Binning |
| --- | ---: | ---: | --- |
| GL 4.6 / GLSL 4.60 control | 14 | 7 | 14 unchanged |
| ES 3.2 / GLSL ES 3.20 control | 14 | 7 | 14 unchanged |
| GL and ES evaluation | 26 | 21 | 27 unchanged |
| Vulkan control, statistics off | 18 | 14 | 18 unchanged |
| Vulkan evaluation, statistics off | 32 | 27 | 34 unchanged |

The GL numbers are shader database instructions. Vulkan counts nonempty
QPU disassembly rows. These are code sizes. No elapsed GPU time was
measured. The Vulkan reader compares 112 stage records per arm for two
shader pairs, two query settings and seven pipeline creations. The
dependent pair feeds the returned counter into position and reads back
a coherent SSBO after a memory barrier. All its QPU text matched, as did
the binning programs and query updates. The GL and ES comparisons also
retained the 967 earlier point shader records and 14 vertex and geometry
storage records per API.

## Reproduce in private trees

Use the [combined parent build](../README.md#build-vulkan-and-gallium-together)
through joint.series. Set FIVE to the parent directory of this file.
At the intermediate source check, build and save the control libraries.
Run the following from the private Mesa tree with the same Ninja targets.

```bash
set -euo pipefail
H="$FIVE/tess"
(cd "$H" && sha256sum -c sources.sha)
sha256sum -c "$H/before.sha"
git apply "$H/compiler.patch"
sha256sum -c "$H/after.sha"
git apply "$H/feature.patch"
sha256sum -c "$H/final.sha"
ninja -C "$BUILD" -j3 src/broadcom/vulkan/libvulkan_broadcom.so \
    src/gallium/targets/dri/libgallium-27.0.0-devel.so
# Save the libraries for the isolated checks before reversing both edits.
git apply -R "$H/feature.patch"
git apply -R "$H/compiler.patch"
sha256sum -c "$H/before.sha"
```

Rebuild both original libraries and compare the binaries before undoing
the parent series. The M5 job did this twice. The first build used only
compiler.patch and left the feature collisions in place. The second
applied both changes. Its log directory is
`command-os/work/five21.beeYzLxq/glstore/ts2.display`. The temporary
RAM and SDK mounts were removed. Patch context whitespace was normalized
for Git and both source digests were rechecked after the round trip.

| ARM64 binary | SHA-256 |
| --- | --- |
| Original and restored joint Gallium | 777d7e209ebaccac8dc3c49c84e4085bb6f793f68f214be30d96d9c253bb943e |
| Original and restored joint V3DV | 6373abfde9945959665b86e90762de860ba558f912ef369af3a6ec75f3a6de45 |
| Trial gl.so | 026f01b211b9b7b3f98c327cf41192e5afb2a755fc5c7c398837f291b640f6be |
| Trial vk.so | 330b46c811a2944357d12e271a067669a9856b503c76e2dd1a10d0cfa4d5ee8c |

### Test inputs

In a fresh client directory, apply [glstore/client.patch](../glstore/client.patch)
to copies of the parent's points.cpp and point_read.rs. Apply
[dynamic/probe.patch](../dynamic/probe.patch) to the static-discard
probe.cpp in that same directory. Then prepare the new cases.

```bash
sha256sum -c "$H/client-base.sha"
git apply "$H/client.patch" "$H/probe.patch"
cp "$H"/{start.vert,control.tesc,evaluate.tese,emptycomp.comp} .
sha256sum -c "$H/extended.sha"
cp "$FIVE/../../perf/bundle/standards-1219/focus/defaults/vk/static-discard/empty.frag" .
for src in start.vert control.tesc evaluate.tese empty.frag emptycomp.comp; do
    glslangValidator -V "$src" -o "${src%.*}.spv"
done
glslangValidator -V -DCONSUME control.tesc -o return.spv
glslangValidator -V -DCONSUME evaluate.tese -o barrier.spv
for spv in *.spv; do spirv-val "$spv"; done
cc=(g++ -std=c++17 -O2 -Wall -Wextra -Werror -I"$VKH/include")
"${cc[@]}" probe.cpp -L"$LIBS" -l:libvulkan.so.1 -o teprobe
git apply "$H/cache.patch"
"${cc[@]}" probe.cpp -L"$LIBS" -l:libvulkan.so.1 -o replay
git apply -R "$H/cache.patch"
sha256sum -c "$H/probe.sha"
sha256sum -c "$H/replay.sha"
```

Use Vulkan-Headers 1.4.363 and the isolated loader from the dynamic
test. The ELF digests pin the M5 kit. For a binary-identical cache
client, compile the modified probe as replay.cpp using the same
filename as in tess/ca3. No Vulkan test opens a queue or submits work.

### Evidence checks

In the no-device namespace use the parent's shim and cache-disabled
settings, changing only the private loader paths between arms. Check
stdout, stderr and exit status independently. Set LOG to the directory
containing the base, candidate and reverse files.

* For GL and ES use the parent build commands with the new points.cpp.
  Use shaderdb,qpu for the tessellation client and the same settings as
  glstore for stores and prior. Record ARM.teclient.API.out and .err
  and the SHADER-DB- rows as ARM.stores.API.stats and ARM.prior.API.stats.
* Run teprobe with independent and dependent as the first argument.
  Use 0 through 8 as the second. Save ARM.SHAPEflag.1 and .2 for two
  runs and append .err for stderr. The first two settings compile QPU
  text. The others query keys. Bits 0, 1 and 2 select statistics,
  samplerFilterMinmax and nullDescriptor. Input 8 enables only
  primitivesGeneratedQuery. The corrected shader pairs yielded 64
  distinct graphics keys and the same compute shader yielded eight.
* In a fresh private working directory run replay independent N produce,
  followed by replay independent M consume for each M from 0 through 8.
  Run each in a separate process. Only reuse the blob within its own
  driver build. The producer requires both pipelines to be absent, then
  compiled, then found. The consumers use FAIL_ON_PIPELINE_COMPILE_REQUIRED
  and check creation feedback. Append output per producer in order,
  with one expected shim diagnostic per process. Discard all blobs after
  the trial. Preserve receipts and check the private namespace closure.
* In ca3.root, base is the exact 8bb810b7 library, candidate is
  6373abfd and fixed is 330b46c8. The files are ARM.N and ARM.N.err.
  Both original builds reused 41 of 81 pairs for graphics and compute.
  The fixed driver accepted the nine self-pairs plus two equivalent
  feature pairs. All 70 other pairs required compilation. The empty
  compute program tests feature separation only. The observed difference
  in generated statistics code was verified with the graphics program.

```bash
for r in check cache; do
    rustc --edition=2021 -Dwarnings --test "$H/$r.rs" -o "$OUT/$r-test"
    "$OUT/$r-test"
    rustc --edition=2021 -Dwarnings "$H/$r.rs" -o "$OUT/$r"
done
"$OUT/check" "$LOG"
"$OUT/cache" combined "$WORK/ca3.root"
```

### Software rendering and device boundary

Use a fresh copy for the Zink control. Apply the parent's zink.patch
with --unidiff-zero to the new points.cpp and reference.patch to a
copy of the parent's zink.rs. Check reference.sha. Use WORKLOAD=tess
for the Rust test and tess.API.N and tess.API.N.err for the logs.
Direct llvmpipe GL 4.5 and ES 3.2 and Zink over lavapipe GL 4.6 and ES
3.2 each ran twice. The 968 draws checked 61,952 storage words and
991,232 integer pixels. Every run finished with hash 0ce74f6b.
The device client and independent reader in tegl1.root are pinned in
clients.sha. No physical run has been made for this change. Require
the existing external mapping, reset, engine and timeout checks.
Keep the original [five-case replay](../g26.txt) separate.

## Cache fix alone on the installed source line

For the narrowest Vulkan test, start instead with the exact source of
[8bb810b7](../../../perf/lanes/grouping/DRAW.md). Use only
[standalone.patch](standalone.patch). It is the alternative to
feature.patch for this parent. Do not stack it with joint.series or
the combined changes.

```bash
p=src/broadcom/vulkan/v3dv_pipeline.c
grep "  $p$" "$FIVE/dynamic/before.sha" | sha256sum -c -
git apply "$H/standalone.patch"
sha256sum -c "$H/standalone.sha"
# Rebuild V3DV as in the parent, then preserve the private output.
git apply -R "$H/standalone.patch"
grep "  $p$" "$FIVE/dynamic/before.sha" | sha256sum -c -
# Rebuild and require byte equality with the original before teardown.
"$OUT/cache" single "$WORK/dynamic/key1.display"
```

The M5 job rebuilt the exact original before and after, including
the same vertex and geometry probe output. The isolated V3DV ELF
`dynamic/key1.display/dev.so` is
2965da1fdfdf5898e57a7fd0d3b2c981d0289f6ce28b3ee11482a3110db01e13.
Across 81 producer and consumer pairs for each build, both graphics
and compute showed 41 hits, 11 after the patch, and 41 on reversal.
The logs use replay.ARM.N and replay.ARM.N.err with base, candidate
and reverse as the arms. With all KEY lines excluded, vertex and
geometry probe disassembly matched for statistics off and on between
original and candidate. This variant retains the original dynamic
discard behavior and has no Gallium changes. Keep the physical provider
unchanged pending separate review.

## Khronos regression matrix

The same pinned surfaceless glcts as the [parent](../README.md) ran
with the original c6068867 Gallium and with 026f01b2. In link2.root,
each of base and candidate produced exactly the following results.

| List | Pass | Failure |
| --- | ---: | ---: |
| GL geometry and tessellation linking | 31 | 0 |
| ES geometry and tessellation linking | 31 | 0 |
| GL API and compiler contracts | 23 | 0 |
| ES API and compiler contracts | 11 | 0 |
| [GL tessellation and SSBO](tess-gl.txt) | 14 | 17 |
| [ES tessellation](tess-es.txt) | 3 | 0 |

Both GL tessellation commands exited 1. Other invocations exited 0.
Each arm logged the expected six GET_PARAM 4096 messages and 130
failed exports under the no-device shim. Preserve the failed receipts.
The [QPA hashes](cts.sha) are relative to the private work directory.

* **Four definite shortfalls.** GL_MAX_TESS_CONTROL_INPUT_COMPONENTS,
  GL_MAX_TESS_CONTROL_OUTPUT_COMPONENTS and the two evaluation-stage
  equivalents report 64 each. The pinned gl4cLimitsTests.cpp requires
  128. These tests stop before creating a shader. The export sets both
  stages to 16 four-component slots in patch_caps.cpp. Hardware compiler
  arrays, VPM layout and the compute fallback all need checking before
  exposing a wider interface. Earlier asymmetric settings also caused
  [maximum attribute problems](../../../standards/STATUS.md).
* **Thirteen unresolved readbacks.** glcLimitTest.inl dispatches compute
  and maps a storage buffer. The no-device run read 4194425 for every
  one of these different built-ins. Keep them failed in the original
  logs and require an executing V3D replay. A different implementation,
  Zink over lavapipe, passed all 31 GL and all three ES cases with
  empty stderr in zlink.root. This does not close the V3D results.

Use the same glcts executable, environment and surface options as the
parent, supplying tess-gl.txt or tess-es.txt as the case list. Use the
parent's Rust reader with tess-gl or tess-es for the V3D logs and
zink-tess-gl or zink-tess-es for the software logs. The V3D reader
must return 1 for each archived tess-gl log. Invalid or wrong-provider
receipts must return 2.

## Link each boundary independently

[width.cpp](width.cpp) checks the three interfaces in order from vertex
to tessellation control, control to evaluation and evaluation to fragment.
It links each with 8, 15, 16, 17, 31 and 32 live vec4 values on GL 4.6
and ES 3.2. The storage data, stage-specific term and gain after the
transfer matter. Uniform-only versions can optimize away the interface.
Each successful link requires both last-element uniform locations.

On the M5 the installed Gallium image c6068867 and trial 026f01b2 gave
byte-identical results. Both profiles accepted 8, 15 and 16 and refused
17, 31 and 32 on **each** interface. The independent Zink reference
accepted all 18 links per profile. For GL, all 17 built-in initializers
matched the corresponding API queries on all three drivers. That includes
the four values of 64 on V3D. The compiler and the API therefore agree
on the shortfall. The initializers require no dispatch and do not stand
in for the outstanding storage-buffer readbacks.

Use a guest without /dev/dri. Compile with the same SDK as teclient.

```bash
g++ -std=c++17 -O2 -Wall -Wextra -Werror "$H/width.cpp" -lGL -lEGL -o width
sha256sum width
```

The executable in wd3.root hashed to
`17a13f984c075feae2ee699b1f4e2429e015c3a560fbd9208af30aabe56b9a8a`.
Use ./width gl and ./width es once per isolated provider. Use the V3D
no-device settings above without V3D_DEBUG, then the Zink software
reference with no preload. [width.sha](width.sha) pins the stdout and
stderr under wd3.root relative to the private work directory. The
completion marker records an exhaustive scan, including failed links.
