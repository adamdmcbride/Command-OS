# Pi 5 feature work, December 21

These are private ARM64 experiments against Mesa 5040b58efe5f8b3894ef58aafa6b9ea67698f25f
with export de4ef02374f76eb69ad70fbd8f215482aed8a1b53ed455ae50cb00082d8e9234.
The source, product pins and raw driver captures are retained separately.
No selector, kernel or active package change. No physical or conformance
result for these changes. See [the registry inventory](../registry/README.md)
and [Vulkan feature fields](../registry/VULKAN.md) for broader gaps.

| Target | Candidate | M5 evidence | Remaining checks |
| --- | --- | --- | --- |
| OpenGL 4.6 | Gallium 58b3f34b | 841 stencil draws, 756 fixed references vs 648, 84 varying controls, one ordinary draw. The diagnostic matches all 3,363 trace records twice. | V3D stencil and color readback. The independent software reference matched 215,296 pixels twice. Tessellation input and output limits are a separate unresolved requirement. |
| OpenGL ES 3.2 | Same Gallium | GL_EXT_shader_texture_samples. 36 accepted and 31 rejected shaders, previously 12 and 55. The instrumented build recorded all 24 four-sample uniforms twice. | Physical SSBO output, further precision and array tests. |
| EGL 1.5 | Existing 6ee60462 | Client and surfaceless display extension rows unchanged in both contexts. | Window, synchronization and native platform checks remain separate. |
| OpenCL 3.1 | Rusticl 2c36940f | cl_ext_image_requirements_info 0.5.0. Seven query selectors. Software passed 3,209 checks twice. The V3D shim completed the 3,184-check device-buffer subset twice. | Three host pointer cases stopped in the shim on every driver. Confirm on executing V3D before adoption. |
| Vulkan 1.4 | Isolated V3DV 9d65c3c8 | Zero-divisor address plan. 165,375 boundary comparisons, 720 bounds-mask pairs and 16 route tests. Four counterexamples to using a large divisor. | Keep feature false. Implement and verify GPU-generated firstInstance with nonzero stride, packet selection and actual readbacks. |

## Build identities

The M5 workspace is ~/Developer/command-build/command-os/work/api1221.uIUi9FfO.
See [builds.txt](evidence/builds.txt) for full binary digests, rebuild order
and namespace closure. The M5 ARM64 guest was used without DRM nodes.
Each branch starts independently at the export above. Use a disposable
checkout per row and a private loader directory per executable.

* Gallium uses gl/bits.patch then es/samples.patch. The standalone
  builds in bittrial1 and esbits1 isolate each delta. The combined
  esjoin1/private.so repeated exactly after removing both observers,
  then reversed to c6068867. No observer goes in the candidate.
* Rusticl uses the [mixed-image patch order](../mixed-image/series.sha)
  followed by cl/requirements.patch. Resolve each prior patch relative
  to mixed-image. Native imnative6/out/libRusticlOpenCL.so.1 restored
  a9dae29f twice and checked dependencies. Software imsoft4/out/cpu.so
  omits the first three V3D patches per the mixed-image recipe. It also
  retained the 40 transfer, 50 mixed copy, metadata/event and kernel
  references. imsoft3 tested the immediate pre-mixed source separately.
* Vulkan uses only vk/zero.patch. The zerotest1/private.so parent was
  e7bd8399, **different from the deployed statistics branch**. Repeated
  build and reversal matched. The extension list and 150 aggregate fields
  compared equal to the separate 8bb810b7 capture, which does not establish
  equivalent behavior. No promotion of this branch.
* imcaps3 used the [registry probes](../registry/evidence/pin.sha) twice
  with these three inactive products. The loader records under evidence/imcaps3
  show initialization paths. The ARM64 library links were pinned inside the
  isolated run. replay.rs checks the exact inventory delta, including CL
  platform and device rows separately. No environment version overrides.

## How to replay

Run from this directory. All output goes in a disposable directory.
The VK variable for the optional planner test is the src/broadcom/vulkan
directory in the **patched** private source tree.

```sh
shasum -a 256 -c SHA256SUMS
work=$(mktemp -d)
rustc --edition 2021 -Dwarnings replay.rs -o "$work/replay"
"$work/replay"
c++ -std=c++17 -Wall -Wextra -Werror gl/reader.cpp -o "$work/reader"
"$work/reader" --bits --self-test
"$work/reader" --bits --baseline <evidence/bittrial1/obs.1.capture
"$work/reader" --bits <evidence/bittrial1/obfixed.1.capture
c++ -std=c++17 -I"$VK" vk/zero.cpp "$VK/v3dv_zero_divisor.cpp" -o "$work/zero"
"$work/zero"
```

The reader rejects all 20,180 generated invalid traces. The original
capture also fails the corrected expectations in exactly 108 places.
The GL evaluator handles unsigned leading-zero counts and walks deeper
lowered bit-count and reversal trees with a shared work bound. Additional
deep expressions can now take the fixed-reference path. Varying inputs
must still fall back.

For the ARM64 guest link gl/client.cpp and es/samples.cpp separately
with -std=c++17 -O2 -lEGL -lGL. Use the private EGL JSON, matching GBM
and Gallium libraries, disabled shader cache and V3D DRM shim. The GL
client uses --bits --record-only with gl/stencil-observer.patch applied.
Use --bits alone for software pixels. Run the ES client with parent or
updated as the argument. The extra ES trace run applies es/record.patch
to a copy of samples.cpp and es/watch.patch to the disposable driver.
It binds float, signed and unsigned samplers on unit 3, requests one and
four samples on 2D and array storage, and checks the actual allocation
and emitted sample uniform. ESSL 310 arrays require the OES extension.
The ES feature does not expose desktop imageSamples. Preserve the unknown
GET_PARAM 4096 and export diagnostics in the shim traces. Use new devices
and fresh shader caches for the physical review.

OpenCL clients link with -std=c++17 -O2 -lOpenCL -ldl. Give requirements.cpp
the exact absolute library path and absent or present. Use a single private
ICD, no DRM node, and RUSTICL_ENABLE=llvmpipe for software. The V3D version
adds -DV3D_SHIM and requires the V3D identity and pitch/base limits 16/64.
The full test includes CL_MEM_USE_HOST_PTR. TEST_BUFFER_ONLY=1 explicitly
excludes those final two scenarios. The storage.cpp control takes the
absolute library path. Run it in a fresh process for each driver.

The query implementation checks format, flags, dimensions, backing sizes,
pitches and overflow. The 64 by 7 RGBA8 padded case occupies 3,584 bytes
with a 512-byte stride. Creation now checks the actual buffer host address
with byte alignment and reports the full stride for a 2D buffer view.
The separate slice-alignment query from cl_ext_image_from_buffer is rejected.
Mixed-device contexts, external-memory properties, all mip formats and
actual device-side access still require independent tests.

## Retained stops and exclusions

* imnative1 failed to compile three Rust method references. Closure calls
  fixed the receivers. imnative3 and imnative4 stopped before guest work
  on low available memory. imnative5 stopped generating the local recipe.
  imnative6 used three compiler jobs and the smaller guest budget.
* imcaps1 stopped before a host-backed image could be created. imcaps2
  preserved the full failure separately from the passing subset.
  storecmp1 reproduces CL_OUT_OF_RESOURCES at buffer creation for COPY,
  aligned USE and unaligned USE on c309f765, a9dae29f and 2c36940f.
  Plain and allocated buffers pass. The shim logs an export failure.
  Initial host copies use a helper context which flushes and waits.
  The trace does not prove that a physical export failed. Preserve the
  completion check and retest through the operator.
* The Vulkan planner rebases a binding for a known firstInstance and sets
  zero hardware stride. It handles indirect draws only where stride is
  already zero. A GPU-provided base with a nonzero stride remains unresolved.
  The isolated experiment refuses to end that command buffer successfully.
  No shader-side pull or general indirect support is claimed.
* The first host replay found no Rust compiler on the M5 host. Rust evidence
  replay ran on the M3, C++ replay on the M5. The first reader assumed
  identical CL device and platform insertion order. Corrected it to check
  their distinct positions exactly. The actual driver captures did not change.

## References

* [ES multisample shader queries](https://registry.khronos.org/OpenGL/extensions/EXT/EXT_shader_texture_samples.txt)
* [OpenCL image requirements](https://registry.khronos.org/OpenCL/specs/unified/html/OpenCL_API.html#clGetImageRequirementsInfoEXT)
* [Khronos OpenCL focused tests](https://github.com/KhronosGroup/OpenCL-CTS/blob/main/test_conformance/images/kernel_read_write/test_cl_ext_image_requirements_info.cpp)
* [Vulkan vertex address calculation](https://docs.vulkan.org/spec/latest/chapters/fxvertex.html#fxvertex-input-address-calculation)
