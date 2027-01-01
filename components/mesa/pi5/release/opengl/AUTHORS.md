# Whose work this driver is based on

This driver is Mesa with changes. Most of it was written by the many authors of [Mesa](https://gitlab.freedesktop.org/mesa/mesa), the Raspberry Pi parts above all by the people of Igalia, Broadcom and Raspberry Pi. Each file names its owners, and the texts of the licences are in `licenses/`.

Some of what this driver can do more than the one of Raspberry Pi OS also comes from others. This page names them. Everything on it is under the MIT licence of Mesa unless a line says otherwise. The authors have not checked this driver: faults in it are not theirs.

## From merge requests to Mesa

"Based on" means that we took the code and then changed it. The numbers count longer lines that are still the same; what was changed or rewritten since then is based on that work too. The last column says which patches of the folder `source` hold it.

| Request | Author | State | What we took | Same lines | Our files | Patches |
|---|---|---|---|---|---|---|
| [!43506](https://gitlab.freedesktop.org/mesa/mesa/-/merge_requests/43506) v3dv,broadcom: Wire tessellation | **JaeHoon Lee** | open, draft | Hardware tessellation in the shader compiler and in the Vulkan driver. Changed and extended since | 885 of 989 | src/broadcom/compiler (vir.c, nir_to_vir.c, v3d_nir_lower_io.c, v3d_compiler.h), src/broadcom/vulkan (v3dv_pipeline.c, v3dvx_cmd_buffer.c, v3dv_cmd_buffer.c, v3dv_keys.c, v3dv_pipeline.h), src/broadcom/qpu | 0001 0002 0003 |
| [!46863](https://gitlab.freedesktop.org/mesa/mesa/-/merge_requests/46863) v3d: implement tessellation shaders (GL_EXT_tessellation_shader) | **Rusi Genev, on top of JaeHoon Lee's compiler work** | open, draft | Hardware tessellation in the OpenGL driver, and its part of the shader compiler. Changed and extended since | 889 of 1059 (507 of the request's lines are also in !43506) | src/gallium/drivers/v3d (v3dx_draw.c, v3d_program.c, v3d_context.c, v3d_screen.c), src/broadcom/compiler (vir.c, nir_to_vir.c, v3d_nir_lower_io.c) | 0001 0004 0005 |
| [!42842](https://gitlab.freedesktop.org/mesa/mesa/-/merge_requests/42842) v3dv: implement VK_KHR_push_descriptor | **Stefano Marchesi** | open | Push descriptors in Vulkan. Changed since | 201 of 253 | src/broadcom/vulkan (v3dv_cmd_buffer.c, v3dv_cmd_buffer.h, v3dv_descriptor_pool.c, v3dv_descriptor_layout.c) | 0002 |
| [!46894](https://gitlab.freedesktop.org/mesa/mesa/-/merge_requests/46894) v3dv: multi-draw improvements | **Maíra Canal** | merged on 15 December 2026, after our base | Many draws in one command in Vulkan, nearly unchanged | 72 of 76 | src/broadcom/vulkan (v3dv_cmd_buffer.c, v3dvx_cmd_buffer.c) | 0002 |
| [!42903](https://gitlab.freedesktop.org/mesa/mesa/-/merge_requests/42903) v3d: honor modifier list with scanout flag | **Juan A. Suárez** | open | The whole change | 8 of 8 | src/gallium/drivers/v3d/v3d_resource.c | 0004 |
| [!45589](https://gitlab.freedesktop.org/mesa/mesa/-/merge_requests/45589) Track texture writes and use that for binding fence | **Engin Manap** | open | The idea: wait only for what a shader really writes. Written again in another way | 10 of 174 | src/gallium/drivers/v3d | 0004 |
| [!47380](https://gitlab.freedesktop.org/mesa/mesa/-/merge_requests/47380) v3d: set timer resolution to 19 ns | **Joe M** | merged on 16 December 2026, after our base | The number | 2 of 2 | src/gallium/drivers/v3d/v3d_screen.c | 0004 |
| [!47339](https://gitlab.freedesktop.org/mesa/mesa/-/merge_requests/47339) vulkan/runtime: Fix missing init/cleanup for swapchain_name_mtx | **Zeng Cheng** | merged after our base | The lock for the names of Vulkan objects is set up and taken down. Our repair is the same as this one | 8 of 11 | src/vulkan/runtime/vk_device.c | 0002 |

## From other parts of Mesa

| What | Based on | Mainly by |
|---|---|---|
| Ray queries and ray tracing pipelines in Vulkan (`v3dv_nir_ray_query.cpp`, `v3dv_ray_tracing_pipeline.cpp`) | Mesa's CPU driver for Vulkan, Lavapipe, which follows RADV | Konstantin Seurer, Bas Nieuwenhuizen; Valve Corporation, Google |
| Acceleration structures (`v3dv_acceleration_structure.cpp`, `src/broadcom/vulkan/bvh`) | Turnip, Lavapipe and RADV | Konstantin Seurer, Bas Nieuwenhuizen, Natalie Vock; Valve Corporation |
| Cooperative matrix (`v3dv_nir_lower_cooperative_matrix.c`) | Lavapipe | Dave Airlie, Red Hat |
| Cull distances | the Asahi driver | Alyssa Rosenzweig |
| The layout of tessellation data in the way through compute shaders (`src/gallium/drivers/v3d/patches/tess`) | Mesa's `src/poly` | Alyssa Rosenzweig, Valve Corporation |
| Memory shared between OpenGL and Vulkan | the Freedreno and Asahi drivers. A request by Rusi Genev for the same ([!46157](https://gitlab.freedesktop.org/mesa/mesa/-/merge_requests/46157)) shares 48 of 210 lines with ours | |
| Pipeline binaries in Vulkan (`v3dv_pipeline_binary.c`): the structure | RADV | Samuel Pitoiset |
| Descriptor heaps | Mesa's common Vulkan code and RADV | |
| Offsets of texel buffers (`v3d_nir_lower_texel_buffer_offset.c`) | code sent to Mesa | Rusi Genev |
| The OpenCL front end (`src/gallium/frontends/opencl`) | Mesa's OpenCL front end, carried over to C++ | Karol Herbst, LingMan, Seán de Búrca, Antonio Gomes; Red Hat, NXP |
| The compiler part of OpenCL (`src/gallium/frontends/opencl/clc`) | Mesa's `src/compiler/clc`, part of it from the older OpenCL front end Clover | Karol Herbst, Alyssa Rosenzweig, Francisco Jerez, Jan Vesely, Serge Martin, Zoltan Gilian; Microsoft Corporation, Intel Corporation, Advanced Micro Devices, Inc. |
| EGL and its window systems (`src/egl`), written again | Mesa's files for the same task | Chia-I Wu, Kristian Høgsberg, Boyan Ding; VMware, Inc., LunarG, Inc., Intel Corporation, Collabora, Ltd., NXP, The Chromium OS Authors |
| Texture formats, tables and memory (`src/util`), written again | Mesa's files for the same task | Brian Paul, Roland Scheidegger, Marek Olšák, Keith Packard, Bart Massey; VMware, Inc., LunarG, Inc., Red Hat Inc., Advanced Micro Devices, Inc. |
| Other parts written again: GBM, the shared Vulkan state, textures and state in OpenGL, the shader compiler of the chip | Mesa's files for the same task | Brian Paul, Rob Clark; Broadcom, Intel Corporation, Collabora, Ltd., VMware, Inc., and the other owners named in each file |

## Ideas

Here we learned how others solve something and wrote our own code: Panfrost, the Freedreno compiler, PowerVR, Asahi and Zink (memory addresses, 16 bit values, local storage of pixels, lists of buffers, images over buffers), Mesa's `draw` module (packing of tessellation shaders), PoCL, clvk and ROCclr (pipes, command buffers, queues on the device, work-group functions and atomics in OpenCL), libclc and the AMD part of LLVM (64 bit division). The test of a ray against a triangle, which came with Lavapipe's code, follows the paper "Watertight Ray/Triangle Intersection" by Sven Woop, Carsten Benthin and Ingo Wald.

## From other projects

| What | Based on | Owner | Licence |
|---|---|---|---|
| 64 bit numbers in shaders | Berkeley SoftFloat 3e, through Mesa | The Regents of the University of California (John R. Hauser) | BSD 3-Clause |
| BC6H, BC7 and other packed textures in Vulkan | Granite | Hans-Kristian Arntzen | MIT |
| ASTC textures on the graphics chip | Granite, through Mesa | Hans-Kristian Arntzen, Intel Corporation | MIT |
| ASTC textures on the processor | astcenc 5.3.0 | Arm Limited | Apache 2.0 |
| ATC and 3DC textures | Compressonator | Advanced Micro Devices, Inc. | MIT |
| PVRTC1 textures | PowerVR SDK | Imagination Technologies Ltd. | MIT |
| Signed 8 bit dot products; several groups of a compute job at once | Project Malum | cam396 | MIT |

If your work is in here and we did not name it, or named it wrongly, please tell us and we will put it right.
