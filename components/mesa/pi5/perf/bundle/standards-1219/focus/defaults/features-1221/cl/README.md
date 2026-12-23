# Rusticl memory migration candidate

Use Mesa export de4ef02374f76eb69ad70fbd8f215482aed8a1b53ed455ae50cb00082d8e9234
with the defaults/mixed-image/series.sha order, then coverage/cl/requirements.patch
(6befe7de48b9d6e603b2535ca8059b903ba07ec434576fb94ce5569127ca0c2c).
The software branch omits the first three V3D patches per coverage/README.md.
Apply migrate.patch once from the Mesa root. This replaces the separate earlier
defaults/cl/migration.patch experiment (88215b9b), which targets a different
parent. Its original ICD hunk conflicts with the requirements lookup.
The four-file delta here preserves that lookup and extends the earlier work.

On software devices and unified-memory V3D, both migration entry points
resolve queue residency and refresh host shadows for defined data. The
worker keeps the view's offset and extent when reading a sub-buffer. Image
reinterpretations resolve to the original host pitches. Shared data already
backed by the caller's pointer needs no extra copy. The new extension has
its own command type and accepts only the host flag or zero. The common
validation takes the complement after widening to 64 bits. Core retains
support for content-undefined, with no readback of that range. This patch
does not implement cl_khr_initialize_memory. Clearing compiler temporaries
would need evidence for both local and private storage.

Use C++17 with -O2 -lOpenCL -ldl and an isolated single ICD, fresh process,
no /dev/dri and no version override. Pass the absolute DSO path first.
Expected controls await the parent build and test.

| Client | Second argument | Expected |
| --- | --- | --- |
| migrate | absent | Parent lacks extension name, version and lookup |
| migrate | present | llvmpipe checks ten invalid requests, six failed dependencies, then both directions on core and EXT with a retained sub-buffer and padded 2D image |
| migrate compiled with -DV3D_SHIM | present | V3D discovery and error paths only, zero successful transfers claimed |
| mirror | parent | 896 bytes unchanged in the host shadow |
| mirror | updated | All 896 payload bytes refreshed in the host shadow |

Both mirror arms require exact 896-byte API readback and unchanged padding.
Direct inspection between completion and readback tests a Rusticl-specific
cache behavior. Portable clients still use read/map. Confirm wrong-arm rejection.
Pending hardware tests include actual V3D fence completion and transfers.
Multi-device, SVM, external memory and image reinterpretations need separate
tests. No device work, activation, or conformance claim.

See the [Khronos migration extension](https://raw.githubusercontent.com/KhronosGroup/OpenCL-Registry/main/extensions/ext/cl_ext_migrate_memobject.txt).

## M5 result

The clmsoft1 software build 5d42b519 passed both patched arms. It refreshed
all 896 bytes with no change to 896 padding bytes. The baseline and both
reversals left all 896 bytes stale in this implementation-specific check,
despite exact API readback. Each changed run passed ten errors, six failed
dependencies and four normal transfers. Retained image requirements, copy,
mixed image, event and pitch tests passed. replay.rs validates each word
in the retained pitch stream.

ARM64 clmarm1 built libRusticlOpenCL.so.1 342a6955, repeated and restored
the prior 2c36940f. The V3D shim reported the new name on the platform and
the device and no other name changes. Both validation runs passed with
zero successful transfers attempted. It remains separate from the older
hardware pitch client and from the paired limits build.

The M5 migrate.cpp input had one extra blank line at EOF. To reproduce
the precise build input, append one newline in scratch. The result must
hash to 1d61a493da977cb4bfa2faebc84bcbaef604bd8dfcdd0ef1cae8d20f250d2f54.
