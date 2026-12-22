# Raspberry Pi 5 graphics

For a generic system image use the [clean image builder](../../../builder/clean/README.md).
It compiles Mesa 26.3.2 from public sources with an empty cache. The separately
tested Mesa 27 driver package is excluded. [Package verification](../../../builder/clean/COMMAND-MESA.md)
describes the distinction and how to check which provider is active.

## Driver patches

The following are alternative patch sets based on Command Mesa
`5040b58efe5f8b3894ef58aafa6b9ea67698f25f`. Choose one per source tree.
Applying all four together repeats changes.

* [Base V3D and V3DV](base/BUILD.md) includes the original combined patch.
* [Combined](combined/README.md) adds desktop OpenGL changes and fixes.
* [Performance](combined/speed/README.md) includes the optimization series.
* [Next](combined/next/README.md) includes SPIR-V, clipping and crash fixes.

[Standards checks](khronos/CHECKS-1221.md) describe measured capabilities and
limitations. The [X11 swapchain profile](perf/studio-x11/README.md) targets
one application. Its timing results do not apply to the desktop as a whole.

These are development sources. Some older experiment notes refer to build
machines, test suites and logs outside this snapshot. None of those inputs
is required to use the generic image builder.
