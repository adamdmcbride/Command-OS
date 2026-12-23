# Vulkan 1.4 tessellation transport at 64 components

This check exercises the installed V3DV source line's 64-component
interfaces. Each vertex has fifteen four-word integer varyings and a
four-component position. A storage-buffer seed changes every draw. The
control shader tags each vector and either preserves or reverses the
vector order. Each evaluation corner has a separate 64-word output. Only
the first invocation for that corner writes the record. Counts remain
visible even if the implementation evaluates a corner more than once.
The strict reference reader flags counts above three for investigation.

## Results on ARM64, December 22

- Lavapipe ran six pipelines and ten draws per process, with and without a
  fragment shader, static discard, dynamic discard and reuse. Two runs per
  ordering matched. The CPU checked 8,960 words including 7,680 payload
  words. The injected swap failed on word 16, expected 4287037452, obtained
  4287037456. The incorrect start signal and software driver presented to
  the Pi client were rejected before work.
- V3DV compiled the very same shader binaries on the no-device shim.
  The 8bb810b7 driver produced **three distinct keys per ordering** across
  both statistics settings even though enabling statistics changes the
  binning shader. With the parent's [standalone cache patch](../standalone.patch)
  alone, 2965da1f produced six per ordering. The shader text was identical
  across the driver change for each fixed workload. Returning to 8bb810b7
  restored the original keys and complete compiler output. These were
  separate processes loading the pinned libraries, without installation.
- [keys.rs](keys.rs) checks all 672 stage records from 3 arms, 2 orderings,
  2 feature settings, 2 repeats, 7 pipeline creations and 4 stage variants.
  TCS has 64 VPM loads and 68 stores, with four extra loads on the binning
  statistics path. TES has 66 loads and four render or six binning stores.
  These counts include generated operations. The reader rejects the
  unchanged library in place of the candidate.

No Pi execution or cache installation occurred. The corrected library
covers this key collision only. In particular the no-device compiler
cannot verify physical side effects or output values.

## Rebuild

Use the [existing controls](../controls/README.md) SDK, guard headers,
loader, shader cache isolation and command lines. In a fresh directory
assemble the client and reader inputs as follows. H is the absolute path
to this directory. The patches are applied only to private copies.

```bash
set -euo pipefail
cp "$H"/../controls/{readback.cpp,verify.rs,empty.frag} .
cp "$H"/{start.vert,control.tesc,evaluate.tese} .
git apply "$H/client.patch" "$H/reader.patch"
for s in start.vert control.tesc evaluate.tese empty.frag; do
  glslangValidator -V "$s" -o "${s%.*}.spv"
done
glslangValidator -V -DREVERSE control.tesc -o return.spv
cp evaluate.spv barrier.spv
glslangValidator -V -DINJECT_SWAP control.tesc -o swap.spv
for s in *.spv; do spirv-val "$s"; done
sha256sum -c "$H/spirv.sha"
rustc --edition 2021 -Dwarnings --test verify.rs -o tests
./tests
rustc --edition 2021 -Dwarnings verify.rs -o reader
rustc --edition 2021 -Dwarnings "$H/keys.rs" -o keys
```

Use the controls' programs.hpp generator without changing its six slot
names. Build from the modified readback.cpp and verify [builds.sha](builds.sha).
For the negative software control replace just control.spv with swap.spv
in the generator and recompile separately. Require the mismatch above
and exit 2 on forward. The parent handshake is unchanged except for
the workload name, modes, and buffer length. Each real test would still
need independent mapping, identity, health and reset observations.

```bash
for mode in forward reverse; do
  for n in 1 2; do
    printf G | timeout -k 1 18 ./SOFTWARE_TRIAL software "$mode" > "$mode.$n" 2>"$mode.$n.err"
    ./reader software "$mode" "$mode.$n" "$mode.$n.err"
  done
done
```

For V3DV use [the parent's compiler probe](../README.md#test-inputs),
SHA-256 c3d1a702d7a12816d81e0f22e664359bc4056450597c6fed58e7d6463381fa16
before editing. In its VkDescriptorSetLayoutBinding change
`b.stageFlags=VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT|` to
`b.stageFlags|=VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT|` to include
the vertex read. Point it at the seven verified SPIR-V files above.
The probe's argument names independent and dependent select forward and
reverse here. For each arm save stdout as MODE.FLAG.N and stderr with
an added .err suffix, flags 0 and 1, repeats 1 and 2. Run
`./keys first trial final` in the common directory. Preserve the sole
expected unknown-param diagnostic only for this shim.

[software.sha](software.sha), [qpu.sha](qpu.sha) and [paired.sha](paired.sha)
identify historical outputs. They are separate from the public source checks.
