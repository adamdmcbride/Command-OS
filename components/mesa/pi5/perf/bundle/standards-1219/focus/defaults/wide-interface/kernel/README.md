# Preparing 4 KiB V3D translations for independent bindings

The inspected r28 driver assigns a drm_mm node and installs the complete
scatter/gather table for the life of each BO. The device owns one page table.
Whole-BO teardown removes those entries. USERPTR permits pinned CPU storage,
but does not reserve virtual ranges or change bindings independently.

This internal Linux DRM delta targets the r28 boardjoint source with USERPTR,
board and joint patches. Verify parent.sha inside drivers/gpu/drm/v3d first.
The [r28 hashes](../r28.sha) apply to the separate, unpatched kernel source.
No ioctl, selection, boot image, GPU PTE write or runtime exposure was added.

The helper v3d_mmu_stage_pages consumes a pinned, stable DMA scatterlist and
a page-aligned byte range. It prepares a caller-owned scratch array for a
future bind. Check the size and each segment before a second pass emits
the entries. Carry read-only permissions across segment boundaries. Use
4 KiB PTEs without group bits, even at a 1 MiB boundary. Existing dense
buffers retain their original 64 KiB and 1 MiB promotions. Scratch must not
alias a live page table or the input descriptors.

## Checks

The original source and jobs are on M5 under pi-kernel-r27. Start from
boardjoint.nwqSyDgE/job through its changed.sha check in an isolated copy.
The exact object-only job and paired launcher are range1221.gfx4c/kernelc
and hostc. The M5 ARM64 build used r28.config plus COMMAND_PI_IO, LLVM 19,
W=1 and drivers/gpu/drm/v3d/ only. No warning was emitted for this target.
Local job outputs were discarded after verification. For a standalone
replay against the patched Linux sources, set KDIR to the private kernel
source, HERE to this directory and WORK to an empty temporary directory.

```sh
(cd "$KDIR/drivers/gpu/drm/v3d" && sh "$HERE/extract") >"$WORK/range.inc"
c++ -std=c++17 -Wall -Wextra -Werror -I"$WORK" -O1 \
  -fsanitize=address,undefined -fno-sanitize-recover=all \
  "$HERE/range.cpp" -o "$WORK/range"
"$WORK/range"
```

The C++ control exercises the same function body and constants with model
DMA descriptors. It covers 75,350 subranges with canaries and 26 refusals.
The first ARM attempt used a lambda with an uncaptured local constant. The
next passed the model but could not write its private config copy. The last
used a static constant and a writable isolated config. All cleanup checks
are in [kernel.txt](../evidence/kernel.txt).

## Work before sparse resources

The function is not connected to a submit path. The next layer must own
per-file reservations, retain every backing BO, validate nonoverlap and
aliasing, order updates against outstanding users on all engines, implement
unbind and defined unmapped access, and handle flush errors and rollback
before publishing a mapping. A separate kernel interface and V3DV memory
requirements, bind scheduling and visibility tests are still required.
Do not enable sparseBinding, sparse residency or protected memory here.
