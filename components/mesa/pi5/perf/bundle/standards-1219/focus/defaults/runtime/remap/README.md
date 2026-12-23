# V3DV host allocation mapping lifetime

Private comparison for the [host transfer test](../host/README.md).
These files are independent of the sealed client, installed Mesa, the kernel
package and all boot selectors. The host test maps each allocation once.
This regression concerns an application that unmaps and then maps the
same live allocation again.

## Correction

V3DV records an application address and size in the buffer object (BO)
when importing a host allocation. On ordinary Vulkan unmap, the original
driver left the application pages allocated but erased both BO fields.
The next map then needed a GEM mapping, unavailable for the USERPTR object.

[remap.patch](remap.patch) keeps those fields on ordinary API unmap for
USERPTR alone. A later map returns the original address plus the requested
offset. Final allocation teardown still calls device_unmap and the BO
unmap routine still clears both fields without freeing application pages.
The patch leaves placed mappings and reserve-unmap handling unchanged.

## Inputs and repeat procedure

1. Use the isolated M5 ARM64 guest and the private [combined host and ray
   driver recipe](../README.md) on Mesa 5040b58efe. Apply the full focus
   patch, then [rt-default.patch](../../vk/rt-default.patch) and
   [host.patch](../../vk/host.patch). Check the Git blob of
   src/broadcom/vulkan/v3dv_device.c against
   `be656d0dffa75f7af015509bc3262077f3afab16`.
2. Build the original ICD, apply remap.patch and rebuild. Reverse and
   repeat. Compare both pairs of library digests and test output. Undo
   all deltas in the disposable source and verify the original tree.
3. At each build, compile the C++ fixtures with the same definitions
   and include paths as v3dv_userptr.cpp. Use the final ICD link command
   with the fixture object added, omitting -shared and selecting a new
   executable name. Only the imported.cpp fixture adds
   `-Wl,--wrap=drmIoctl` to its own link. Never add it to the ICD.
   Run remap.cpp and imported.cpp with argument `base` or `fixed`
   as appropriate, without any DRM node. Use `fixed` for masks.cpp in
   every build since both drivers include the earlier mask correction.

## Test boundaries

* remap.cpp starts from an in-memory BO and checks six rotating slices
  including a whole mapping and a tail page. Controls cover host-only,
  cached memfd and ordinary BOs. It verifies final BO unmap separately.
* imported.cpp exercises the actual driver import, map, flush, invalidate
  and unmap code with a **simulated** USERPTR ioctl result. Eight independent
  objects each cover 12 alternating fixed and open-ended ranges. It compares
  all 557,056 application bytes and checks seven refusal cases per object.

This does not test page pinning, kernel DMA, full Vulkan allocation and
free, placed mappings, GPU visibility, resets, permissions or conformance.
Physical validation requires independent admission, real imports and
fenced output comparisons. A remapping trial would need a separately
reviewed client. No diagnostic ICD or mock belongs on the Pi.

## M5 ARM64 results on 2026-12-20

The remap3 run built the following two libraries, reversed the change
and rebuilt both. Both digest pairs and corresponding results matched.

| V3DV | SHA-256 | BO address lost | Simulated imports losing address |
| --- | --- | --- | --- |
| Original | `c3d19423d6be98477d3ed80bdafd817dfbf6e88623d6b072bd72fe9a9bb82d3f` | 6 of 6 | 8 of 8 |
| Corrected | `e7bd83995c5f5df680df59a97fa14e532fd7bc971b5a1835dc0043c66b38ffbe` | 0 in 36 cycles | 0 in 96 cycles |

On the original driver the tests stopped each sequence at the first
missing address. They did not issue a second map on a damaged object.
Each corrected run completed 96 flush and invalidate pairs, matched all
557,056 bytes and rejected all 56 invalid imports. The 36 host-only,
36 cached and six ordinary controls matched in all builds. The allocation
mask check matched 1,020 of 16,352 combinations with no disjoint result.
No test submitted GPU work.

M5 retains the scripts, build outputs and earlier attempts under
`~/Developer/command-build/command-os/work/binary1219.pHGnNBwD`.
The 144 entries in `remap123.receipts` verified against the files.
The manifest SHA-256 is
`f3d038b13b3e53ed7a81cab9485bab4423dd6de080afed9c270b5b60e2d80f09`.
The initial run stopped on a source pin that omitted the ray tracing
change. The revised source pin above was used for the linked tests.
The final run reported ALL_REVERSED and REMAP_PASS.
