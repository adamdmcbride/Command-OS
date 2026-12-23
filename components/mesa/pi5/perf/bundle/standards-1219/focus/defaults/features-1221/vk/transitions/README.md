# Patch size across pipeline switches

Apply mix.patch to the client produced by [the points probe](../README.md).
The driver and shaders are unchanged. The M5 vkmix2 job used the same
private V3DV builds with a DRM test double. It recorded commands and
did not submit them. See [Vulkan dynamic state](https://docs.vulkan.org/spec/latest/chapters/pipelines.html#pipelines-dynamic-state)
for the difference between a static bind and a dynamic field.

In the capture route and the binary replay route, the fourth case adds
seven draws at the end of each sequence in a single command buffer.

| Action | Expected mode | Patch inputs |
| --- | ---: | ---: |
| Set 11 and draw indexed | 42 | 11 |
| Bind fixed seven and draw | 38 | 7 |
| Set 31, rebind the same static pipeline, draw indexed | 38 | 7 |
| Return to dynamic, set 5, draw indirect | 36 | 5 |
| Set 6, draw indexed indirect | 37 | 6 |
| Set 19, bind triangles with the field dynamic, draw | 4 | None |
| Bind the dynamic patch pipeline and draw without a new setter | 50 | 19 |

The triangle pipeline explicitly marks the field dynamic. No test
assumes a static bind preserves the old dynamic state. The fourth test
uses a fixed origin and the fifth retains both dynamic fields.

The two uninstrumented builds matched 53994f6b and the final library
matched 4b53780a. The trace matched 156 pre-packing mode values and 600
uniform values, including the transition sequences. Shader output,
indirect argument consumption, packed bytes and physical execution
require independent checks. The 4096 parameter diagnostic is expected
only in the shim. Run the Rust reader with evidence transitions from here.
