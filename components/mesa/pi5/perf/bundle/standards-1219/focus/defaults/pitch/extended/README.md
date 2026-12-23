# OpenCL image metadata, mapped layers and events

These experiments extend the [stride fix](../README.md) in the software
driver only. The previously prepared [Pi kit](../board/README.md) is
unchanged and contains the stride fix alone.

Use the M5 root `~/Developer/command-build/command-os/work/api1221.uIUi9FfO`
for [the original records](evidence/m5.sha256). In a disposable copy of the
pinned de4ef02374f7 export, apply stride.patch, host.patch, then query.patch.
Use the existing more1.task and pitch/cpu build configuration for
Rusticl with llvmpipe, a single private ICD and no DRM device.
Compile checks.cpp with C++17, -O2 -Wall -Wextra -Werror, -lOpenCL -ldl.
Supply the absolute library path as argument one.

| ARM64 software configuration | Failures |
| --- | ---: |
| Parent 42c89f36 | 14 |
| Stride alone 96db70c8 | 8 |
| Combined 6d136497, twice | 0 |
| Restored 42c89f36 | 14 |

Checks cover 18 transfers, ten dimension queries across five image types,
a host map and five event types. After the stride change, five image shapes
reported one for unused dimensions, the mapped 1D array returned the wrong
layer offset and two image commands reported buffer event types. The fixes
return zero for unused dimensions, use layer pitch for the mapped Y offset
and report the write-image and fill-image events. Both software kernel
outputs also matched exec1/fixed.out. Preserve distinct traces for the
parent, stride-only and combined runs. No GPU, default or conformance claim.

## Follow-up on the same software library

The original fill check verified only the event type. The [follow-up](guard.patch)
also reads all five layers into individually guarded rows, checks all
channels and untouched pixels, then maps the same nonzero origin again
with a smaller 2×2 extent. Both M5 runs passed all 18 transfers, ten
dimension cases, two mappings and seven event checks. The output was
identical across the two runs. See [the transcript](evidence/fill.out)
and [the eight pins](evidence/fill.sha256). This leaves buffer-backed
images and sub-buffer offsets as separate coverage gaps.

To reproduce guard.cpp from the pinned checks.cpp, copy checks.cpp to
a scratch directory, apply guard.patch with `git apply --no-index --unidiff-zero`
there, and rename the resulting file to guard.cpp. Verify against
relay-dual/guard.cpp in the follow-up manifest before compiling.
