# Dense tessellation feedback

This driver experiment addresses one of the two limits behind
the separate max_in_out_attributes result. It does not expose a higher
API limit. The installed driver and the isolated widening trial both
inherit a 64-component interleaved feedback limit from Gallium.
The wider trial still reports only 64 vertex outputs.

## Why the change is narrow

A native tessellation evaluation shader (TES) can reduce SIMD width
when its binning output requires more than sixteen eight-row VPM
sectors. With 128 words and the six-word header this takes 17 sectors
at width 16. The TES compiler reduces that to nine at width eight.
This is the segment size calculation in vir.c, not evidence that a
draw completed. A final vertex shader lacks the same reduction.
When the vertex shader instead feeds tessellation control, the hardware
layout omits the fixed-function header. These paths need separate checks.

The previous stream-output planner rejected anything beyond 64 words
before setting up the hardware. [dense.patch](dense.patch) passes the
native NIR stage into the decision and uses the width of the actual
tessellation keys as its ceiling. Only a single dense stream-zero record
on binding zero can use the extra space. Gaps, multiple destinations,
the generated vertex shader, the geometry shader and the scatter path
retain the existing bounds. The ordinary vertex cursor stays unchanged.
The hardware output descriptor uses an eight-bit first word, with up to
16 words per descriptor. A contiguous 128-word payload needs eight.
The final descriptor starts at 118, or 119 with point size.

## ARM64 checks

Use the [source replay](../../../../../../../builder/drivers/README.md)
to export pi5-dense. For a manual replay start at pi5-base (Mesa
5040b58efe with the de4ef023 export) and apply
[wide.patch](../../../../perf/bundle/standards-1219/focus/defaults/wide-interface/gl/wide.patch)
before dense.patch. Widening regressed a previously passing interface test.
Keep the change isolated. The prerequisite SHA-256
is 2f49c12838199181288822640011ba44d4cc4f34b060868308c38c1a16dd4ccf.
Use a fresh private tree and the same cross-build options for all arms.
Keep its installed counterpart untouched.

| Step | Gallium SHA-256 prefix | Checks per run | Dense cases above 64 accepted |
| --- | --- | ---: | ---: |
| Wide only | aad0ab16 | 20,609 | 0 |
| Wide plus dense | 584d8fca | 20,609 | 256 |
| Reversed | aad0ab16 | 20,609 | 0 |

Each arm ran twice. The checks call the actual C++ packing entry point
compiled from dispatch.cpp using the Gallium build flags. The 256 cases
cover every size from 65 through 128 with four component grouping rules.
The reader checks the result enum and packed offsets, counts and strides.
Tests include a 129-word rejection, a nonzero stream, empty components,
overlap, inactive stride, gaps, disjoint targets and ordinary non-TES
controls. These are planning tests only. No DRM device was present.

With SRC the Mesa source, BUILD the existing build directory and TEST
this directory, build the DRI target in each arm. From BUILD use the
same compiler and options as the patches/dispatch.cpp object before its
dependency and output arguments. Use the extra define only for check.cpp
in the middle arm.

```bash
set -euo pipefail
d="$SRC/src/gallium/drivers/v3d"
target=src/gallium/targets/dri/libgallium-27.0.0-devel.so
ninja "$target"
sha256sum "$target"
ninja -t commands "$target" | grep ' -c .*patches/dispatch.cpp$' > cmd
test "$(wc -l < cmd)" = 1
sed 's/ -MD .*//;s/ -o [^ ]* -c .*//' cmd > args
# Review args from this trusted local Ninja configuration before use.
flags="-ffunction-sections -fdata-sections"
bash -euc "$(cat args) $flags -c $d/patches/dispatch.cpp -o plan.o"
bash -euc "$(cat args) $flags -I$d ${DEFINE:-} -c $TEST/check.cpp -o check.o"
g++ -Wl,--gc-sections check.o plan.o -o check
timeout 10 ./check
```

Set DEFINE=-DNATIVE_DENSE after applying dense.patch and unset it
after reversing. Compare the original and reversed libraries byte for
byte. [proof.sha](proof.sha) pins the historical test outputs.
The rebuilt middle library was
temporary. Its identifier is
584d8fcaa9219321bcac2f66912d7925f6d68ff9fc4f93580897b90c21b1bf95.

Do not use this to raise the global interleaved limit. The remaining
work includes full-width VS output, packed and skipped records, fallback
draws, and real single-record TES feedback with the position output.
Retest the additional Khronos case alongside the other 39 before
considering a deployment.
