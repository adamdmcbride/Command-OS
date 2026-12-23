# Software transform-feedback replay correction

This experiment belongs to the isolated llvmpipe reference on Mesa
5040b58efe. Keep it separate from the V3D driver.

## Why word zero can remain untouched

With GL_POINTS and one uint output, capturing five vertices writes 20 bytes.
The shader uses gl_VertexID and gl_InstanceID. It needs no vertex inputs.
Mesa's software draw module, draw_pt.c resolve_draw_info, divides the saved
byte offset by the **current input** stride. A zero stride selects zero
vertices. Even a nonzero stride may be unrelated to the capture. For example
an eight-byte input stride would yield two vertices instead of five.

[EXT_draw_transform_feedback](https://registry.khronos.org/OpenGL/extensions/EXT/EXT_draw_transform_feedback.txt)
defines the count using vertices saved at the previous EndTransformFeedback.
The current input layout does not determine this count. A sentinel at word
zero after a valid five-vertex source capture is consistent with the old
software behavior. A failure during the initial capture itself would require
a separate explanation.

## Scope

The earlier private replay46-1217/shaders2.in/vertices.patch, SHA-256
f2775131b5f48f3e4fc8281cf6ea76c3d4f6d84c2f36bb55a769fc018df108a8,
already tracked emitted vertices for zero-based llvmpipe targets. This
revision limits that behavior to frontends that request vertex counts.
Only the Mesa GL state tracker sets PIPE_CONTEXT_XFB_VERTEX_COUNT. The
flag uses the free context bit 11 on this source. llvmpipe_create_context
preserves it in llvmpipe->flags. No Gallium draw or SO target API structure
is enlarged. The private auxiliary draw_so_target carries the new state.

The software draw module counts each emitted vertex once per written target
after checking capacity for the complete primitive. It still updates the
byte cursor. In llvmpipe a fresh SO bind at relative offset zero enables the
counter only for the opted-in context. This remains valid with nonzero
glBindBufferRange buffer offsets. An append bind retains the current mode
and count. A fresh nonzero SO write offset disables the counter. Unflagged
contexts, new targets receiving append first, and softpipe retain the
original byte-offset calculation because draw_so_target is zero-initialized.
Unflagged contexts still require separate runtime coverage. The investigations
below isolate the count calculation from two GL state tracker fixes.

## Reproduction

Use the same isolated build settings in each arm. Apply vertices.patch
alone for the desktop GL reference, or together with ../draw-feedback.patch
for ES. Keep ../feedback.cpp unmodified. Use its reference mode for desktop
and software-es for ES. Check the actual llvmpipe identity, seven replay
calls, six error checks and 320 exact words including guards. The first
capture is block 0. The initial replay is block 1. Retain a separate
unpatched comparison and reverse the changes to confirm restoration.
## ARM64 test results

The M5 job fbsoft3 used no DRM device. It built llvmpipe with the ES
entry points, compared each changed path against its prior implementation
and restored all source files. The two corrected counter builds matched
3029c24d. The negative control e9a4207b retains the unused flag definition
and reverses the full behavioral change.

Build each C++ test by applying the named patch to a separate copy of
../feedback.cpp. A byte-for-byte reverse check is possible for each.
Use reference for desktop and software-es for ES. Run both twice.

| Input | Uncorrected readback | Correction |
| --- | --- | --- |
| Original, no vertex attributes | Word 0 unwritten | vertices.patch |
| range.patch, 16-byte offset and paused draws | Word 4 unwritten | vertices.patch |
| stride.patch, 8-byte input for a 4-byte output | Word 2 unwritten | vertices.patch |
| padded.patch, unused first binding and padded second binding | Word 0 unwritten | vertices.patch plus active.patch, b9baed4f |
| cross.patch, producer changes stream on the same binding | Word 0 retained the old marker 0xdef00000 | vertices.patch plus retained.patch, f08bcb07 |

The last two use desktop GL only. Start those experiments from 3029c24d
and remove each extra change before testing the other. Use the existing
components/mesa/pi5/pending/gsxfb46/active.patch in Command-OS, digest
03e30d0d969b91354826396656580ddf722d80274785b95cb4b66c5572d4fcb9.
It selects an active buffer for the saved count. The new retained.patch
keeps the previous draw count alive across program changes. Begin now
checks every previously saved stream before reusing a target. This matters
when the same storage changes streams between two Begin calls. The test
alternates streams 0 and 1 four times at each of 5, 1 and 13 points,
using distinct output markers.

Compile check.rs with rustc --edition 2021 and pass ../evidence/soft3.
All 28 positive runs checked 9,920 words in total. The 20 negative runs
reproduced the exact expected first mismatches. The two GL state changes
are independent of the software-only counter fix. V3D has its own replay
counter and already mirrors counts to spare targets in some paths.
These observations do not establish a V3D readback.
