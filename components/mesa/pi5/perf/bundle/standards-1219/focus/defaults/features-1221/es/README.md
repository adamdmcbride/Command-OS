# GL_EXT_draw_transform_feedback offline trial

The [Khronos ES extension 272](https://registry.khronos.org/OpenGL/extensions/EXT/EXT_draw_transform_feedback.txt)
defines two replay calls for ES 3.2. Use draw-feedback.patch alone for the
candidate, after the Mesa 5040b58efe export de4ef023 and optionally after
coverage/gl/bits.patch plus coverage/es/samples.patch.

The aliases share the existing desktop Mesa implementations. The extension
table requires ARB_transform_feedback_instanced, which the state tracker
derives from ARB_transform_feedback2 and ARB_draw_instanced. Active replay
uses the target retained at the previous EndTransformFeedback. Beginning
another capture allocates a fresh target if it would reuse the saved one.
See src/mesa/main/transformfeedback.c, src/mesa/main/draw.c and
src/mesa/state_tracker/st_extensions.c. The M3 api_exec_init.py result
in dispatch.txt checks the ES 3.2 gate and desktop-only stream variants.
The extension does not grant any additional shader capability.

Use the same private EGL and GLVND loader setup as esjoin1. Build
feedback.cpp with C++17, -O2 -Wall -Wextra -lEGL -lGL. Run only in a
guest with no /dev/dri. Test the candidate and rollback twice each.

| Argument | Driver | Required observation |
| --- | --- | --- |
| parent | V3D DRM shim baseline | No extension, ordinary capture succeeds |
| updated | V3D DRM shim candidate | Extension listed exactly once, seven calls, six expected errors, no readbacks |
| reference | Desktop llvmpipe | Desktop entry points, no ES name, 320 readback words |
| software-es | Patched ES llvmpipe | ES entry points, one ES name, 320 readback words |

The seven calls cover plain replay, three instances, zero instances,
two instances while capturing on that same object, replay of the resulting
ten vertices, replacement by two vertices with four instances and empty replay.
The readback modes verify ten buffers of 32 words each, checking instance and
vertex ID packing and every untouched guard. An ordinary draw supplies the
source count. Actual geometry-shader counts, multi-buffer capture and live
V3D readback require further tests.

Observe only in disposable driver copies. observe.patch prints the inputs
to the two V3D packet builders. V3D retires the capture using GPU primitive
counters even for simple draws, so empty shim words do not prove nonzero
replay. The instrumented build emits six packets with instance counts
1, 3, 2, 1, 4 and 1. The test double returns zero vertex counts.
The no-device shim logged parameter 4096 and a failed export on the
original, patched and restored drivers. Do not accept these diagnostics
in physical validation. Keep the observer out of the driver package.

The M5 fb1 build aac2a51e reproduced after the observer was removed.
The before and restored libraries matched 58b3f34b. fbref1 used Debian
Mesa 25.0.7 without patches and found 0x77777777 instead of 0xabc00000.
fbref2 repeated the failure using [labels.patch](labels.patch) to identify
the buffer. Capture passed, then the first plain replay wrote no value
to word zero. fbsoft1 reproduced the same mismatch on Mesa 27 in both
desktop and ES modes twice. See [the isolated fix](softfix/README.md).
