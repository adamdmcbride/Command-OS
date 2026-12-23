# V3DV static discard regression

This is an independent private correction for the Command OS Pi 5 build. Keep it outside the selector and the default series until hardware verification. No feature bits or limits change.

## Reproduction

The previous and installed Broadcom drivers both advertised 1.4.370. The physical boardup2 comparison used Vulkan CTS 1.4.7.2 commit bd3cef040530c66b56a7ad0dbb4d853e44588d5b, 4295afff ARM64 executable and common a77b2e6d loader. Previous ef92b30f passed all 16 selected cases. Active e7bd8399 passed 15, including all seven local-read cases. The failing fourth line of descriptor5.txt is also vertex1.txt. Test source vktBindingDescriptorSetRandomTests.cpp has Git blob 6f1cb66f95a9b0993cb7a72b60fda3b37fe18d14.

A 64-point vertex-only draw uses static rasterizer discard. Its 64 image words remained zero. Writes expected at vertex indices 19, 21 and 24 remained at −1 instead of 403, 405 and 408. The physical failing QPA has SHA-256 f9dace7988dd46b766db10fd7a8a9cef9ab4677e5077b8f2e8eb5bb8c6c65376. The independent coverage reader found four passes, one failure, zero missing. Both recorded engines increased. The subsequent postflight had no matching kernel errors or CMA failures.

The shared compiler pass from gl46/0043-coord-side-effects.patch removes independent storage effects from the binning variant to avoid duplicate updates. Under static discard the render variant may never execute. The patch makes binning own those operations only under V3DV static discard, drops them from the corresponding render variant and includes the distinction in both compiler and graphics pipeline keys. Dynamic discard is outside this correction. Both APIs' ordinary paths keep the previous policy.

## Build and checks

Start with Mesa 5040b58efe5f8b3894ef58aafa6b9ea67698f25f plus the exact export de4ef02374f76eb69ad70fbd8f215482aed8a1b53ed455ae50cb00082d8e9234, then apply discard.patch at the root. The isolated M5 build reproduced e7bd8399, built 75e7c8f2, reversed to e7bd8399, repeated 75e7c8f2 and reversed all source changes. Both candidate shader dumps matched. The shared SDK declaration and device imports were kept fixed.

| Final vertex store instructions in NIR | Render | Binning |
|---|---:|---:|
| Previous | 5 | 5 |
| Active | 5 | 0 |
| Private | 0 | 5 |

The five instructions include alternative writes to an array. The active binning shader had 11 QPU instructions. The candidate had 1,150 with no spills. The M5 shim executes no GPU work. All shim attempts at vertex1 failed readback, including the physically passing previous driver. The shim reported unknown parameter 4096 on newer builds.

For a separate compiler control, build atomic.vert and empty.frag to atomic.spv and empty.spv with glslangValidator -V. Validate both with spirv-val for Vulkan 1.3. Build probe.cpp as C++17 with Vulkan headers and libvulkan. Run under the pinned no-device V3D shim and the selected isolated ICD with disk shader cache disabled. No work is submitted. The probe obtains actual QPU text through VK_KHR_pipeline_executable_properties. It alternates ordinary, discard with a fragment shader, discard without a fragment shader and ordinary. Both passes repeated byte-for-byte. In the ordinary control the complete vertex QPU text matched the active driver. In each discard control the storage write and unused-result atomic instructions appeared only in binning.

The M5 receipts are relative to command-os/work/binary1219.pHGnNBwD. They include exact build instructions under discard3/display and storeprobe1/root. Check build.sha256 and probe.sha256 from that base. The private ICD is discard3-run.display/private.so. The v4 operator package is separately retained under pi-updates/cts-smoke4 on the control Mac.

## Remaining work

Require isolated target checks of vertex1 and descriptor5 against the original pins on a freshly admitted Command OS boot. Check ordinary draws and a once-only atomic count on hardware. Treat geometry, dynamic discard, clipped primitives and return-dependent atomics as separate unverified paths. Full qualification and system promotion are outside this experiment.
