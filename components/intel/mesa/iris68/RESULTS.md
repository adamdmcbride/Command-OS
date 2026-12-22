# Iris68 targeted testing

The M5 cross-compiled for i686 and x86-64. The physical tests ran on
the Iris 5100 in the 2013 MacBook Pro running Command OS. Full conformance
remains deferred. The application launchers do not change the desktop
driver, and the ray-tracing pipeline remains opt-in.

## Combined package E

The opt-in package at `$HOME/.local/share/command-os/iris/iris68-e`
contains the GL libraries from B, Rusticl from C and HasVK from D.
See [the exact binary hashes](FOLLOWUP.sha256). After staging we
rechecked the installed files against both package inventories and
compared the Vulkan library in the compute and graphics directories.

| Installed inventory | SHA-256 |
| --- | --- |
| `graphics/installed.sums` | `8f379ade1e91f28cae0b61a65d150e1ee2dd404887d169f3f46bbc63ef533415` |
| `compute/installed.sums` | `80c32cf24410dfcf0d1768abdff64f18dda117fe67310f5948b9e8add23acd4d` |

The combined run repeated the Vulkan, Project 4 and Zink checks on both
widths. Each width retained all 232 Vulkan passes with 45 unsupported
cases. Each returned the same hash over 200 frames and passed 46 API,
17 basic and 12 other OpenCL workloads. Each Zink run passed the five
probes for generic addresses, vec3 conversions, byte copies and long
loops at two workgroup sizes. The OpenGL and RT results below refer
to the same individual binaries in the component runs.

After installation, both launchers ran from the installed path. Both
architectures repeated the GL vertex and compute loops with zero errors,
passed the generic address test and returned all 2,048 values in the
Zink boundary test. The monitor recorded the expected installed library
and active i915 buffers for every run. Both installed inventories passed
another integrity check afterward.

## Initial build B

Build B combines the two [base Iris68 exports](README.md). The device has
an opt-in copy at `$HOME/.local/share/command-os/iris/iris68-b`. Both
inventories passed SHA-256 verification and graphics and compute use the
same HasVK binary for a given width. The direct Crocus OpenCL path still
has a problem in this build.

| Selection | i686 | x86-64 |
| --- | --- | --- |
| [Vulkan](../iris67/tests/lists/vk.txt) | 232 pass, 45 unsupported | 232 pass, 45 unsupported |
| [OpenGL](../iris67/tests/lists/gl.txt) | 59 pass, 2 unsupported | 59 pass, 2 unsupported |
| [OpenGL ES](../iris67/tests/lists/es.txt) | 34 pass | 34 pass |
| OpenGL readback probes | 22 pass | 22 pass |
| [Ray tracing](../iris67/tests/lists/rt.txt) | 18 pass, 48 unsupported | 18 pass, 48 unsupported |
| Rusticl via Zink, [API](../iris67/tests/lists/api.txt) and [basic](../iris67/tests/lists/basic.txt) | 46 and 17 pass | 46 and 17 pass |
| Rusticl via Zink, other workloads | 12 pass | 12 pass |
| Zink generic pointers, conversion, byte copy and long loop | 4 pass | 4 pass |
| Project 4 dither frames | 200 pass | 200 pass |

The Vulkan, GL and ES reports contained every requested case ID once.
All previous passes remained passes. Neither of the two skipped GL
multisample image load/store cases was counted as a success. The 12 Zink
workloads covered INT, RW, SHAPES, MANY, LOCAL, SUB, IL, FX, FP64, BIG,
SLOTS and SAMPLERS. The OpenCL runtime continued to warn that it could
not detect a patched Mesa libclc.

Both architectures produced the Project 4 dither hash `a3c2b1aa51212b25`
over 13,107,200 pixels each. The separate FMA diagnostic counted 240
differences on x86-64 and zero on i686. That difference predates this
change. This measures frame readback. Game performance requires a separate run.

### Failures and controls

* The 64-bit GL probe improved from 20/22 to 22/22. The compute and vertex
  loops each changed from 256 wrong values to zero. The Zink OpenCL loop
  went from failing pipeline compilation to zero wrong values out of 1,024
  on both architectures. The generic test recorded zero errors across the
  global, local, private, mixed, address-kind and dynamic-local fields.
* The 64-bit [RT selection](../iris67/tests/lists/rt.txt) changed from
  17 passes and one failure in Iris67 build 58 to 18 passes and zero
  failures. The separate Highwater experiment had 11 passes and seven
  failures. Build B preserved all previous passes. All three builds
  reported 48 unsupported cases. They involved sparse binding (21),
  host AS commands (9), opacity micromaps (16), linear swept spheres (1)
  and a padded double-precision vertex format (1).
* In the separate Crocus OpenCL path, both widths passed the two byte
  tests and generic pointers, then the variable-workgroup loop repeatedly
  failed compilation. The disk reserve monitor stopped those processes.
  Neither run counts as a successful group.
* The first short rtpipe2 run returned 23 correct checks but had no
  active i915 buffer sample. The hardware verifier rejected that log.
  A fresh run returned all 23 results with an active buffer sample.
  Together with rtq (16) and rtpipe (12), the three probes passed 51
  checks on x86-64.

## Crocus compute build C

The 32-bit and 64-bit direct runs each passed 15/15 checks including
generic pointers, float64, byte copies, conversions, and the long-loop
kernel at 64 and 1,024 work-items per group. The device reported a global
limit of 2,048. The long kernel reported 1,024 after the SIMD32 code
exceeded the available jump range. With only 1,024 work-items in the
first probe there was no legal global size for a 2,048-item group.
The revised probe used 2,048 total work-items. On both widths the direct
path rejected a group of 2,048 with CL_INVALID_WORK_GROUP_SIZE, then
returned all 2,048 values correctly in two groups of 1,024. Zink also
returned all 2,048 values correctly. Zink's device and kernel limits
both equal 1,024, so it has no separate kernel-only limit to exercise.

## Ray tracing build D

All six [FP64 vertex format cases](fp64-vertices.txt) passed on each
architecture. The workloads used two, three and four components with
and without padding. The 66-case RT selection now has **19 passes, zero
failures and 47 unsupported cases** at each width. Both sets of 66 verdicts
match by ID. The only change from B was the padded R64G64B64A64_SFLOAT
test, which moved from unsupported to pass. That case is also in the
six-case selection and counts only once in the 66-case result.

The remaining 47 depend on four separate features. Sparse resources
require support for non-contiguous memory bindings. Host AS commands
require host-side acceleration structure operations. Opacity micromaps
and linear swept spheres need separate geometry and traversal support.
These are unimplemented features in the tested path. The skips do not
establish which features would be impossible on this hardware.

The 64-bit ray-query probe passed all 16 checks. Both short pipeline
probes returned correct values but had no active samples on the first
run. Repeats with the same HasVK binary in the combined package recorded
active i915 buffers and passed 12 and 23 checks, respectively.

## Reproducibility

The [hardware file hashes](HARDWARE.sha256) are relative to the private
Iris67 test directory. They cover both successful runs and the initial
failed or unsampled controls. The logs and QPA records remain outside Git.

All four exports matched 11,938 source files apiece in the M5 build
directories. The patch verifier reversed each stack to the original
base tree with the original index unchanged. Altered copies of each
of the four Iris68 patches failed SHA-256 verification. The log verifier
also rejects a wrong library, missing GPU activity, compile-only output,
software fallback, a thermal stop, truncated markers and ambiguous
matches between the compute and vertex probe names.
