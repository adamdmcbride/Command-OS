# Whose work is in here

This driver stands on the work of many people. Most of it is Mesa. This page says what belongs to whom and under which licence. It is an overview: **the notice in each file, and the full texts in [licenses](components/mesa/pi5/release/licenses), are what counts.**

It covers our three downloads for the Raspberry Pi 5: the Vulkan, the OpenGL and the OpenCL driver, version 1.0. Their source is the same but for one patch each, so unless a line says otherwise, a part is in the source of all three. Which of them is built into a driver says the `LICENSE` of that download.

## Our own changes: MIT

The changes to Mesa that we made for Command OS, with their scripts and texts, are under the MIT licence:

> Copyright (c) 2026 Command Team

The full text is in [LICENSE](components/mesa/pi5/release/LICENSE). Command Team means everybody who made one of these changes. Files in the source say "Command OS contributors", "Command contributors", "Command Engine contributors" or "Command OS": the same people are meant.

We don't change the licence of anything else. Where we changed a file of somebody else, their notice stays and their licence goes on.

## Changes that others wrote for Mesa

Some of what this driver has and Mesa does not have yet, or did not have in the version that we started from, was written by others and offered to Mesa: tessellation (JaeHoon Lee, Rusi Genev), push descriptors in Vulkan (Stefano Marchesi), several draws in one command (Maíra Canal) and smaller parts. We took that code and changed it. It is under the MIT licence of Mesa and stays the copyright of its authors. [AUTHORS](components/mesa/pi5/release/AUTHORS.md) has the full list, with links.

## Mesa

Copyright of its many authors, mostly under the MIT licence. Each file says so itself. Mesa's own overview is `docs/license.rst`, and its licence texts are in `licenses/`.

Many files of Mesa, such as EGL, the texture formats and the OpenCL front end, we wrote again after Mesa's own. [AUTHORS](components/mesa/pi5/release/AUTHORS.md) names whose files they were.

The Raspberry Pi 5 driver inside Mesa carries notices of Broadcom, Raspberry Pi Ltd, Intel Corporation, Valve Corporation, Google, Red Hat and others.

## Parts that come with Mesa and have their own notice

| Part | Where | Owner | Licence |
|---|---|---|---|
| Berkeley SoftFloat 3e | `src/util/softfloat.c`, `.h`; `src/compiler/glsl/float64.glsl` | The Regents of the University of California (John R. Hauser) | BSD 3-Clause |
| xxHash | `src/util/xxhash.h` | Yann Collet | BSD 2-Clause |
| BLAKE3 1.8.2 | `src/util/blake3/` | the BLAKE3 team | CC0 1.0, or Apache 2.0, or Apache 2.0 with LLVM exceptions, as you choose |
| C11 threads | `src/c11/impl/threads_posix.c` | yohhoy | Boost 1.0 |
| Vulkan headers and `vk.xml` | `include/vulkan/`, `include/vk_video/`, `src/vulkan/registry/` | The Khronos Group Inc. | Apache 2.0 or MIT |
| OpenGL list `gl.xml` and platform headers | `src/mesa/glapi/glapi/registry/`, `include/GLES*/` | The Khronos Group Inc. | Apache 2.0 |
| OpenCL headers | `include/CL/` | The Khronos Group Inc. | Apache 2.0 |
| SPIR-V headers | `src/compiler/spirv/` | The Khronos Group Inc. | MIT |
| Linux graphics headers | `include/drm-uapi/` | see the files | mostly MIT; `dma-buf.h` is GPL 2.0 with the Linux system call note, which lets any program use it |

Our own 64 bit multiply-add in `float64.glsl` follows SoftFloat's `softfloat_mulAddF64` and stays under SoftFloat's notice.

## Parts we added from other projects

| Part | Where | Owner | Licence |
|---|---|---|---|
| astcenc 5.3.0, reads ASTC textures | `src/util/astcenc/` | Arm Limited; one header also Jose Fonseca | **Apache 2.0** |
| BC6H, BC7 and RGTC shaders, from or after Granite | `src/broadcom/vulkan/bc/` | Hans-Kristian Arntzen | MIT |
| ASTC shader | `src/broadcom/vulkan/astc/astc_decoder_fast.comp` | Hans-Kristian Arntzen, Intel Corporation | MIT |
| ATC and 3DC textures, after Compressonator | `src/mesa/main/texcompress.c`, `src/mesa/state_tracker/st_vendor_tc.cpp` | Advanced Micro Devices, Inc. | MIT |
| PVRTC1 textures, after the PowerVR SDK | `src/mesa/state_tracker/st_vendor_tc.cpp` | Imagination Technologies Ltd. | MIT |
| Ray tracing parts after other Mesa drivers | `src/broadcom/vulkan/bvh/` and the `v3dv` ray files | Bas Nieuwenhuizen, Konstantin Seurer, Valve Corporation, Google | MIT |
| Cooperative matrix, after Mesa's lavapipe | `src/broadcom/vulkan/v3dv_nir_lower_cooperative_matrix.c` | Red Hat | MIT |
| Texel buffer offsets | `src/broadcom/compiler/v3d_nir_lower_texel_buffer_offset.c` | Rusi Genev | MIT |
| Fix for signed 8 bit dot products | `src/broadcom/compiler/qpu_schedule.c` | Project Malum, cam396 | MIT |

PVRTC2 was written from the Khronos Data Format Specification.

## Only in the OpenCL download

OpenCL needs a compiler, so this download brings parts of others with it. libclc and SPIRV-Tools are inside our compiler library. The others are Debian 13's own files without their debugging symbols.

| Part | Owner | Licence |
|---|---|---|
| LLVM 19 and clang 19 | the LLVM project | Apache 2.0 with LLVM exceptions |
| libclc, the functions of OpenCL C | the LLVM project | Apache 2.0 with LLVM exceptions, parts MIT or University of Illinois |
| SPIRV-LLVM-Translator | see its text | University of Illinois |
| SPIRV-Tools | the Khronos Group and others | Apache 2.0 |
| Z3 | Microsoft Corporation | MIT |
| libxml2, libffi, libedit, libbsd, libmd, ncurses (libtinfo), liblzma | see their texts | MIT, BSD, MIT/X11, and BSD Zero Clause or public domain |

## Ideas we learned from

- [Project Malum](https://github.com/Cam396/ProjectMalum) (cam396, MIT) also found that several groups of a compute job can run at the same time (used in Vulkan), and pointed out that a tile buffer read should not be interrupted. That code is ours.

If your work is in here and we did not name it, or named it wrongly, please tell us, and we will try to put it right.

## What this means if you pass the driver on

- Keep `LICENSE` and the folder `licenses/` with it, also when you pass on only the built files.
- astcenc is under Apache 2.0, not MIT. It is part of the built OpenGL and OpenCL drivers.
- SoftFloat and xxHash ask for their notice with built files too.

## Files without a licence yet

These files of this repository are **not** part of the driver, and have no licence line of their own. Until that is settled, please ask before you use them. Some of them are changes to other projects, such as the Linux kernel or Gamescope; those projects' licences go on for them.

| Folder | Files |
|---|---|
| `.github/workflows` | 2 |
| `builder/clean` | 30 |
| `builder/drivers` | 20 |
| `builder` | 2 |
| `components/gaming` | 171 |
| `components/intel` | 808 |
| `components/mesa` | 186 |
| `components/omarchy` | 28 |
| `components/performance` | 13 |
| `components/pi5` | 153 |
| `components/release` | 2 |
| `components/storage` | 11 |
| `components/valve-kernel` | 20 |
| `extras/driver-bundles` | 132 |
| `reports/design` | 2 |
| `tests/lib` | 2 |
| `tests` | 8 |
| `top folder` | 2 |

Every file by name: [no-licence-yet.txt](components/mesa/pi5/release/no-licence-yet.txt).
