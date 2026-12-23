# V3DV patch size at draw time

Use the [domain origin build](../../domain-origin/README.md) as parent.
Apply points.patch after origin.patch to the Mesa source. The new flag uses
the same hardware gate as tessellation. No version or feature override is
needed. The static path retains its validation. Both capture and binary
replay now allow the control point count to come from command state. A
pipeline with both dynamic fields may omit the tessellation state structure.

VPM capacity uses the maximum patch size for a dynamic pipeline. The
pinned compiler in export de4ef023 computes Vc as max(2, ceil(n/16)).
This is 2 for all 32 sizes. The draw opcode, input primitive accounting
and TCS uniform use the current count. The evaluation stage uses the TCS
output size. Check the allocation formula before rebasing this change onto
a new compiler. The dirty bit survives draws without tessellation.

## Reproduce

Prepare the [parent test](../../domain-origin/README.md) through the
inputs.sha check. Apply probe.patch in that test folder, copy points.patch
and replace trace.patch from this folder. Verify inputs.sha again and
recompile the test and shaders using the parent procedure. Do not apply
either trace patch to a release build.

Use pointcheck1 in the private M5 workspace. The before and restored
builds have origin.patch only. The fixed_trace build has points.patch and
the new trace.patch. Fixed and repeat have points.patch only. The input
sizes run from 1 to 32 and back across the two render passes, with a
repeated endpoint and a wrap. The first dynamic pipeline keeps a fixed
lower-left origin. The second sets both fields dynamically. The control
shader reads the number of input vertices and emits three outputs.

The Rust reader reconstructs both pipeline routes, binning and render
uniforms and every direct primitive opcode independently of the trace.
Run with Rust 2021 and pass the evidence directory. The simulated driver
reports an unknown DRM parameter 4096 on every arm. No queue submissions
were made. Indexed, indirect, transform feedback and statistics changes
are included in the patch and require separate execution. Real tessellation
output, command buffer inheritance and physical readbacks remain open.

The pointcheck1 build 53994f6b recorded six static and 136 dynamic draws.
Each of the four dynamic runs issued 34 draws and produced 33 uniform
sets. All 142 hardware mode values, 276 input counts and 276 output counts
in the trace matched. Repeated endpoint setters did not emit new uniforms.
Removal of instrumentation reproduced the uninstrumented build twice,
followed by an exact reversal to 4b53780a.
