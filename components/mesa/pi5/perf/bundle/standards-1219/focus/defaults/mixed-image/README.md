# Rusticl mixed 2D image copy

Apply the patches named in series.sha in order on the private Mesa
5040b58efe export de4ef023. Start with the fourth entry for the llvmpipe
comparison. The first three entries cover V3D synchronization. The last
patch applies to memory.rs at SHA-256
8dcbbe9b1b5013a30bb0762db0e36a0a2239d4ef012a2c2e2dd7d1cfee3c73b5.
No capability overrides, driver selection or system changes are needed.

The generic texture-to-buffer and buffer-to-texture helpers accept a
packed range. Image copies previously passed a byte offset for the first
pixel and lost the distance between subsequent rows. This broke narrow
rectangles even with no extra padding at the end of the parent image.
Split only when the byte widths differ. The single-row, contiguous,
both-texture and both-buffer paths keep their original transfer counts.
Each row carries both image coordinates and the existing sub-buffer
offset handling applies once. The additional transfers could be costly
for tall narrow copies. Measure this on V3D before optimizing further.

## Test

Use an isolated Linux ARM64 environment without DRM nodes, each build
in a fresh process, a private ICD directory with one manifest pointing
to the exact library, and no version overrides.

```sh
shasum -a 256 -c SHA256SUMS
shasum -a 256 -c series.sha
g++ -std=c++17 -O2 -Wall -Wextra -Werror mixed.cpp -o "$WORK/mixed" -lOpenCL -ldl
OCL_ICD_VENDORS="$VENDORS" RUSTICL_ENABLE=llvmpipe LP_NUM_THREADS=2 MESA_SHADER_CACHE_DISABLE=true "$WORK/mixed" "$LIB"
```

The client checks entire source and destination contents, event type,
pitch, padding, and sub-buffer guards. Unsupported pitch alignment is a
skip (77). This client deliberately requires llvmpipe. A hardware run
needs a separate V3D-specific guarded client and verified provider.

| M5 run | Control | Change | Repeat | Rollback |
| --- | --- | --- | --- | --- |
| mixed2, llvmpipe | 16/50 wrong | 50/50 pass | 50/50 pass | 16/50 wrong |
| mixedarm1, native build only | 9682c42d | a9dae29f | a9dae29f | 9682c42d |

All 16 failures matched the specific incorrectly packed reference.
The 40 earlier transfer checks, metadata and events, and kernel output
matched the earlier passing references in all four software runs. The
native build also reproduced the original c309f765 from the unmodified
export. Dynamic dependencies matched across builds. Full logs and
inactive artifacts are in M5 command-os/work/api1221.uIUi9FfO under
mixed2 and mixedarm1. This combined build stays separate from the
smaller bb850bc3 pitch-only trial already submitted for Pi review.
