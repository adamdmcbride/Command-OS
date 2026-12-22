# GL and ES rasterizer discard with storage writes

The Pi 5 Gallium path also drops independent vertex and geometry
shader stores from binning. In the installed c6068867 binary, setting
GL_RASTERIZER_DISCARD did not compile a different variant, so these
effects existed only in rendering. The same program can switch discard
between draws. Only binning can be counted on to run when discarding.

This private trial uses the compiler portion of the pre-existing
[Vulkan fix](../../../perf/bundle/standards-1219/focus/defaults/vk/static-discard/discard.patch)
and adds the missing [Gallium state](gallium.patch). Select binning
only while discard is enabled and the stage has memory writes.
Recheck the VS key on rasterizer changes even when a GS or tessellation
follows it. Otherwise a change to discard can leave the previous VS
pair bound. The existing compiler pass covers independent stores and
atomics with unused results. Consumed atomic results, other shader
stages and transform feedback scatter need their own tests.

## Isolated reproduction

Use a private Mesa 5040b58efe5f8b3894ef58aafa6b9ea67698f25f tree
with export de4ef02374f76eb69ad70fbd8f215482aed8a1b53ed455ae50cb00082d8e9234.
Start with the original Gallium build and the unmodified export.
Set HERE to this folder and STATIC to the absolute path of the Vulkan
static-discard patch above, SHA-256
3f9aa949f83a101bc31ae4f40fbc8a561c0e8b72db783faa5d18700707981e0c.

```sh
sha256sum -c "$HERE/a.sha"
git apply --include='src/broadcom/compiler/*' "$STATIC"
git apply "$HERE/gallium.patch"
sha256sum -c "$HERE/b.sha"
# Rebuild libgallium and run the same two profiles before rollback.
git apply -R "$HERE/gallium.patch"
git apply -R --include='src/broadcom/compiler/*' "$STATIC"
sha256sum -c "$HERE/a.sha"
```

Do not apply the compiler hunks a second time to trees already
containing the Vulkan correction. No Vulkan library is part of this
experiment. The M5 ARM64 guest rebuilt the original Gallium library,
then the patched library, then the original byte-for-byte. It restored
the source tree, left the VM running and released the scratch mounts.
The first job stopped before work on the memory check. The completed
job used three compile workers and a 3,800 MiB memory ceiling.

| M5 glstore/g2.display | SHA-256 |
| --- | --- |
| Original and reverted | c6068867d83373411148686493c2a6dc75e9cdaee848a9be46ebe36edff47973 |
| isolated.so | 01fee3cb2a4aac578266064df6954a92ec47a1213b4835c7c4d7cac8d78c2ae1 |

## Test

In a separate empty directory outside the source checkout, copy the
parent folder's points.cpp and point_read.rs. Apply
`git apply "$HERE/client.patch"`, verify client.sha and follow the
[parent build](../README.md) with the same physical-gl guard path.
The test uses two linked programs and 121 draws per API. Each block of
four draws toggles discard off, on, on and off. The first program uses
VS and FS. The other adds a passthrough GS. Every vertex and GS input
must increment its own storage word once and write the correct tag.
The 64-word buffer includes untouched guards. A 32 × 32 integer target
must stay clear under discard and match the tag for all other draws.

The independent Mesa 25.0.7 software renderer passed twice on each of
GL 4.5 and ES 3.2 with hash 0ce74f6b, checking 7,744 words and 123,904
pixels per run. A deliberately wrong count was detected on draw one
at word eight on both profiles. No version or feature overrides.

For each V3D compiler arm run the modified client under the no-device
shim using `V3D_DEBUG=vs,gs,qpu,shaderdb`. Also run the original
point-mode test with shaderdb only. Save the unedited outputs as
ARM.stores.API.out and .err and ARM.prior.API.out, plus the original
test SHADER-DB- lines as ARM.prior.API.stats. ARM is base, candidate or
reverse. API is gl or es. Use `rustc --edition=2021 -Dwarnings check.rs
-o "$OUT/check"` then `"$OUT/check" "$OUT/transcripts"`.
GET_PARAM 4096 is a private shim diagnostic only.

Both profiles produced eight identical original QPU programs, plus
six new discard programs. For VS alone, GS and VS feeding a GS, each
discard pair moved one atomic address, one store address and one data
write to binning. All 967 prior shader statistics rows per profile
matched. Reversed disassembly matched byte-for-byte. No pixel or
performance result on V3D follows from those checks.

## Physical handoff

The artifact root is M5 command-os/work/five21.beeYzLxq. Check
[products.sha](products.sha) independently. Use store1.root/device0
and device1 for GL and ES respectively. Keep the parent observer,
two waits, renderer checks, map proof, clocks, external engine growth,
364 reset checks, status and clean postflight. Use store1.root/reader
with the same arguments as the parent reader. Require STORE_PASS and
STORE_RECEIPT_OK. Keep the installed library and the candidate in
separate processes using separate private, immutable mappings and
no disk shader cache. No debug shim, selection change or install.
