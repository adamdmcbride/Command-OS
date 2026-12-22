# Pi 5 OpenCL (rusticl + v3d) — status

Lane: `claude/pi5-opencl`. Base: the standards lane's full stack (Mesa 5040b58efe + Pi5-next +
cl/clfix/sem, M5 tree `src/mesa-sem` at 350f069). Everything this lane changed is in
`patches/opencl.patch` (`git diff 350f069` of the M5 tree `work/claude-opencl/src/mesa-cl`,
new files included). This patch also carries, stacked as given and not this lane's: the Intel GL lane's three shared
NIR fixes (`claude/intel-gl` 8283c2a `components/mesa/shared-nir/`, sha256 d8cc8ed3…, ee525ea1…,
daa90046…), and the perf lane's 0005 (`claude/pi5-perf` d746d67, has_control_barrier from the
final NIR). `shared/` holds this lane's generic fixes as standalone patches for other lanes.

Hardware: Raspberry Pi 5, VideoCore VII, V3D 7.1.10.2, Command OS r26. The libraries are private,
in `~/claude-opencl/kits/<kit>`, and nothing is installed into the system. Every GPU run is
`flock ~/claude-gpu.lock command-fan-max -- env -u DISPLAY -u WAYLAND_DISPLAY -u LD_PRELOAD`.
"Pi GPU" means a run on the Pi. "Shim" means the no-device DRM shim on the M5, which checks
compilation only and gives no values.

Everything stays native: rusticl drives the V3D GPU, and what the hardware lacks is emulated on
the GPU. There is no CPU device and no translation layer (owner R-0667).

## Results on the Pi GPU

The kit is the newest one each result was measured on. Probe results are values checked against
the host. CTS = OpenCL-CTS from the standards lane's build (`~/claude-opencl/clcts`).

| What | Result | Kit |
|---|---|---|
| CTS API / Compute Info / Common / Geometric / Relationals / Thread Dim / Events / Device Partitioning / Mem Host Flags / Select / Device timer / semaphore | all pass (151, 4, 18, 8, 17, 6, 30, 9, 9, 22, 2, 27; standards lane, kit-cl6, reported) | cl6 |
| CTS Printf | 22/22 | s6 |
| CTS Contractions (float) | 8/8 (Mesa's own v3d-rpi5 CI lists all 8 as expected fails) | s6 |
| CTS Atomics | 13/13 | s17 |
| CTS Subgroups | 18/18 | s17 |
| CTS Kernel clock | 3/3 | s17 |
| CTS SPIRV new | 234/234 | s17 |
| CTS Images API / Kernel Methods | 6/6, 6/6 | s17 |
| CTS Pipes | 55/55 | s21 |
| CTS Non Uniform Work Groups | pass | s26 |
| CTS cl_khr_command_buffer | 129/129 | s30 |
| CTS cl_khr_command_buffer_mutable_dispatch | 36/37 (mutable_dispatch_defer_arguments open) | s26 |
| CTS Execution Model (device enqueue) | 12/12 | s30 |
| CTS Half Ops | 13/13 with supergroup packing off (10/13 and a GPU reset with packing on, s30) | s31 |
| CTS Compiler | 70/73: features_macro (fixed in s31), opencl_c_versions (OpenCL C 1.1 header guard, built), compiler_defines_for_extensions (CTS list gap, see "Left") | s30 |
| integer convert_*_rte/rtz/rtp/rtn probe (cvsat) | right (every CTS conversions int→int rounding case failed to build before) | s31 |
| fp64 mix() probe | right on s31 (`-g 1 -l 1`). The s35 "regression" was the probe, not the driver. b26/b27 ran it with clk's default 64 work-items, and every item writes the same o[]. Every s35 value is right for g=15 (a=16, tv=15.25). A rerun with `-g 1 -l 1` is pending until the GPU is free | s35 |
| ByVal kernel/function parameters, Physical32 and Physical64 SPIR-V (byval probe) | 3/3 right (byval32, byval64, and nobyval64's by-reference result) | s35 |
| SPIR-V launch compile of 6 modules incl. 3 AdaptiveCpp SSCP kernels (spvtry) | 6/6 on release s35 and asserts-on s35a | s35 |
| CTS-main bufferreadwriterect | pass | s35 |
| CTS Generic Address Space | 22/23 (builtin_functions, 10 of 308 subcases) | s21 |
| CTS Buffers | 101/102 (image_migrate) | s21 |
| CTS C11 Atomics | 19/34 on s30 with two GPU resets (supergroup packing, see "Left"); rerun in the reset slot | s30 |
| CTS Basic | 205 passed in part 1 (s21); explicit_s2v passes (s30); part 2 (s30) all pass except async_copy/async_strided_copy (supergroup packing) and bufferreadwriterect (a CTS bug, fixed in CTS main acdacf6b45) | s30 |
| CTS Workgroups | skipped on s30: the device query for collective functions said false (fixed in s31); run in the reset slot | s30 |
| async/barrier copy probe (asy) at sizes 9/19/39 | 0 wrong with packing off, millions wrong with packing on | s30 |
| wg256 probe (sizes 64–256, non-uniform 1D/2D, NULL local) | 0 wrong | s26 |
| work-group collective probe (reduce/scan/broadcast/all/any, 7 shapes incl. non-uniform) | 0 wrong | s26 |
| work-group uniform arithmetic probe (mul/and/or/xor/logical) | right | s26 |
| image writes probe RGBA/BGRA/sRGBA/sBGRA, kernel write + read back | 0 wrong (BGRA and sRGB writes were dropped before) | s28 |
| sRGB probe (transfer, kernel read decode, kernel write encode) | 0 wrong | s28 |
| half→double run-time conversion probe | right | s28 |
| program-scope globals across kernels, pointer initializers | right | s24 |
| program-scope blocks (3 CTS kernels) | right | s24 |
| fp64 probe (24 ops × 262144 inputs vs aarch64, bit-exact) | 0 wrong; on by default | s6 |
| fp32 subnormals (262144 inputs) | none flushed; div/sqrt ≤1 ulp; CL_FP_DENORM reported | s6 |
| 64-bit subgroup probe | 13/13 | s6 |

fp64 speed (chain kernels, ns per dependent op, kit-s4): fp32 fma 8.3, double add 20.8,
mul 11.3, fma 38.3, div 50.6, sqrt 172.

clinfo on the real GPU (kit-s35, clcaps): OpenCL 3.1 EMBEDDED_PROFILE, from image2d max 4096 (< 16384) and 24 read images (< 128).
The FULL_PROFILE result above came from the M5 shim, not the GPU. The way to FULL_PROFILE is in FINAL_SERIES. Max work-group size 256. Extensions are
listed below.

## Extensions and features now reported

These are on top of what rusticl reports for v3d upstream. Each has a probe or a CTS group run
on the Pi GPU unless the row says otherwise.

- cl_khr_fp64 by default. Soft-fp64 is correctly rounded, including fma, div and sqrt.
- cl_khr_int64_base_atomics and cl_khr_int64_extended_atomics.
- Float atomics (cl_ext_float_atomics).
- Read-write images (`__opencl_c_read_write_images`).
- cl_khr_srgb_image_writes. CL_BGRA / CL_sBGRA are now write formats.
- cl_khr_image2d_from_buffer.
- cl_khr_subgroups and the subgroup extension set, including 64-bit types.
- Generic address space (`__opencl_c_generic_address_space`).
- Program-scope global variables.
- Device-side enqueue (`__opencl_c_device_enqueue`) and pipes (`__opencl_c_pipes`).
- Work-group collective functions (`__opencl_c_work_group_collective_functions`).
- cl_khr_work_group_uniform_arithmetic.
- Non-uniform work-groups.
- cl_khr_command_buffer 0.9.8, with simultaneous use and printf.
- cl_khr_command_buffer_mutable_dispatch 0.9.5. All five fields are updatable.
- cl_khr_spirv_extended_debug_info, which accepts OpenCL.DebugInfo.100 and
  NonSemantic.Shader.DebugInfo.100.
- Kernel clock (cl_khr_kernel_clock).
- Fine-grained buffer SVM. Fine-grained system SVM and SVM atomics are not reported (see "Left").
- printf: 4 MiB buffer.

## What changed, and what each was learned from

- **Doubles** (`cl_fp64.cpp`, `nir_lower_double_ops.c`): Mesa's `float64.glsl` soft-fp64,
  as the GL state tracker does it. Exact division comes from Codex's quotient code. `__ffma64`
  is ported from Berkeley SoftFloat 3e. half↔double now goes through float:
  double→half narrows with integer round-to-odd (the Intel GL lane's fix, learned from the Pi 5
  Vulkan lane's v3dv patch 0047), and half→double widens exactly.
- **fp32 subnormals**: the SFU's recip/rsqrt are scaled by exact powers of two (libclc / LLVM
  AMDGPU technique).
- **64-bit subgroup ops** (`v3d_nir_lower_subgroup64.cpp`): split into 32-bit halves, as
  `nir_lower_subgroups` does for shuffles.
- **64-bit atomics** (`cl_atomic64.cpp`): hashed spin locks in a screen BO with 32-bit L2T
  atomics. This is the PoCL / CUDA per-lane lock pattern.
- **Float atomics** (`cl_atomic_float.cpp`): CAS loops, as in clvk and PoCL.
- **Generic address space** (`cl_generic.cpp`, `rusticl_generic.cpp`):
  - Flat 32-bit addressing, so local and private memory sit at real addresses.
  - NULL fix at casts, after `nir_lower_explicit_io`'s 62bit_generic format.
  - A variable's own address is never NULL-checked. That check had hidden block literals from
    alias analysis.
- **image2d_from_buffer** (`cl_tex2d_buf.cpp`): the TMU takes a raster row stride from the
  width, so a padded pitch reads through a tiled shadow, kept up to date with TFU copies. This
  is the v3d raster-shadow approach, also used in Panfrost.
- **Device enqueue** (`vtn_enqueue.cpp`, `core/kernel.rs`):
  - The kernel writes launch records and the queue thread runs them on the GPU, depth-first.
    This is the shape of ROCclr's device queue.
  - Events carry their times in a table.
  - capture_event_profiling_info stores at once if the command is done. Otherwise the runtime
    writes the times after that command runs.
- **Pipes** (`vtn_pipe.cpp`): ring buffers with reservations. Learned from PoCL's pipes.
- **Command buffers and mutable dispatch** (`api/command_buffer.rs`): PoCL-style record and
  replay of cloned kernels. Mutable dispatch follows PoCL's clUpdateMutableCommandsKHR: updates
  are atomic and applied to a fresh clone.
- **Non-uniform work-groups** (`core/kernel.rs`, `vtn_variables.c`):
  - The launch is split into uniform regions, as clvk does.
  - get_global_id uses the enqueued size.
  - SPIR-V WorkgroupSize now maps to the real group size and EnqueuedWorkgroupSize to the
    enqueued one. Both used to map to the enqueued size, which gave a wrong get_local_size in the
    last group. That was the SYCL vector-add failure.
- **Work-groups above 64** (`v3d_uniforms.c`, `nir_to_vir.c`): the CSD payload's local-index
  shift and wg-in-mem mask are launch uniforms for variable-size kernels. The maximum is
  256 (`core/device.rs`).
- **Work-group collective functions** (`vtn_workgroup.cpp`): subgroup reduce, then per-subgroup
  partials in shared memory with barriers, combined branch-free. Learned from PoCL's and clvk's
  work-group builtins.
- **Uniform arithmetic**: a header of declarations and SPIR-V-friendly
  `__spirv_GroupBitwise/Logical*KHR` calls, because clang 19 has no declarations for them.
- **Program-scope blocks and globals** (`vtn_constants.c`, `vtn_variables.c`):
  - Constant access chains through generic casts.
  - Constants with pointer initializers become CrossWorkgroup, so they are relocated.
  - CrossWorkgroup and UniformConstant globals are kept when a SPIR-V 1.4 entry point leaves
    them out of its interface.
- **Image stores** (`images.cpp`, `v3d_nir_lower_image_load_store.c`, `v3d_screen.c`):
  - sRGB formats are encoded before packing.
  - BGRA8 channels are reordered by the store packer, so B8G8R8A8 (UNORM and SRGB) are now
    shader-image formats.
  - The Pi5-next store specialiser had silently dropped writes to both.
- **printf**:
  - `%s` index size.
  - 4 MiB buffer.
  - The length word is initialised in full. A recycled BO kept old bytes, so earlier launches'
    output printed again (the command-buffer printf failure).
- **Supergroups**: perf lane 069a54c (`v3d_csd_sg.cpp`) and 0005 (`v3d_barrier_scan.cpp`),
  stacked. kit-s32 keeps one work-group per supergroup for variable-size kernels with barriers
  (interim); kit-s33 has packing on with 0005 (to be proved in reset slot 2). `V3D_CS_INFO=1`
  prints the compute prog_data (barrier flag, supergroups, local size) after each compile.
- **SPIR-V ByVal** (`vtn_cfg.c`, `shared/vtn-byval-pointer-width.patch`): a called function's
  ByVal parameter gets a local copy whose pointer now has the SPIR-V pointer width (Physical64
  modules on the 32-bit device failed in OpBitcast). AdaptiveCpp SSCP passes every argument so.
- **spirv64 (Physical64) modules on the 32-bit device** (`shared/rusticl-spirv64-on-32bit.patch`,
  generic, for any 32-bit-address device; the Intel GL lane stacks it for crocus). Physical64
  struct-argument kernels crashed the v3d backend: vtn makes 64-bit pointers for Physical64, but
  rusticl gave it the device's 32-bit address formats (upstream only asserts they agree). Now
  rusticl reads the width from OpMemoryModel per build: address formats, the libclc variant
  (both are built in), pointer and size_t kernel inputs, global-variable relocations and the
  device-enqueue literal. When the module is wider than the device it runs the new NIR pass
  `nir_narrow_global_addresses` (`src/compiler/nir`, C++). The pass keeps pointers and struct
  layouts at 64 bits (matching the host) and narrows each global access address to 32 bits, and
  loads base pointers at 32 bits, zero-extended. Learned from nir_lower_explicit_io's address
  formats and Panfrost's pan_nir_lower_mem_to_global. AdaptiveCpp SYCL passes every argument as
  a struct, so this is what SYCL needs.
- **Integer conversions with rounding** (`clc_helpers.cpp`, `shared/clc-int-convert-rounding.patch`):
  renamed to the plain names before llvm-spirv, which maps only those. libclc leaves conversions
  to the translator on SPIR-V. Confirmed on the Intel GL lane too (416 build failures to 0).
- **fp64 mix** (`cl_fp64.cpp`): flrp64 lowered before soft-fp64, so the backend never sees
  double fadd/fmul.
- **Work-group collective query** (`api/device.rs`): CL_DEVICE_WORK_GROUP_COLLECTIVE_FUNCTIONS_SUPPORT
  reports the real value (it was hard-coded false).
- **Uniform-arithmetic header**: only for OpenCL C 2.0, or 3.0 with collective functions
  (OpenCL C 1.1 rejected its `static`).
- **`MESA_SPIRV_PRINT_FAIL=1`** prints the vtn failure reason in release builds.

### New files (all C++ or Rust)

- `src/broadcom/common/v3d_csd_sg.cpp` (perf lane)
- `src/broadcom/compiler/v3d_nir_lower_subgroup64.cpp`
- `src/compiler/spirv/vtn_enqueue.cpp`, `vtn_pipe.cpp`, `vtn_workgroup.cpp`
- `src/gallium/drivers/v3d/cl_atomic64.cpp`, `cl_atomic_float.cpp`, `cl_fp64.cpp`,
  `cl_generic.cpp`, `cl_tex2d_buf.cpp`
- `src/gallium/frontends/rusticl/api/command_buffer.rs`
- `src/gallium/frontends/rusticl/rusticl_generic.cpp`
- `src/compiler/nir/nir_narrow_global_addresses.cpp`

Edits to existing upstream C files are kept small.

## Left, with reasons

- **Supergroup packing with barriers** (OpenCL kernels, variable work-group size):
  - With several work-groups per supergroup, barrier copies at sizes 9/19/39 give wrong data.
  - CTS Half Ops (vstore local) and C11 Atomics reset the GPU. A V3D reset takes down KDE's
    kwin, so these cases run only in coordinated reset slots.
  - The barrier flag was stale (prog_data barrier=0). Perf 0005 fixes it, but csdlog shows the
    chosen packing at 9–256 is unchanged.
  - Next hypothesis: the local-index / wg_in_mem payload split inside packed supergroups. sgd3
    checks every item and runs in reset slot 2.
  - kit-s32 is the interim: packing off for these kernels, correct.
- **compiler_defines_for_extensions**: CTS main's approved list lacks cl_khr_work_group_uniform_arithmetic
  and cl_khr_spirv_extended_debug_info. Both are ratified in Khronos cl.xml
  (`ratified="opencl"`), so the extensions stay. This is a CTS gap.
- **CTS main**: `scripts/build-clcts-main.sh` builds CTS main c93fafa765 against OpenCL-Headers
  main, which has test fixes missing from the Mesa CI pin (e.g. bufferreadwriterect pitches). It
  is staged at `~/claude-opencl/clcts-main`; use `CTS=~/claude-opencl/clcts-main pi-cl.sh`.
- **mutable_dispatch_defer_arguments**, **Generic builtin_functions** (10 of 308 subcases),
  **Buffers image_migrate** (results shifted by 8 work items on a 16×16 RGBA32UI image across
  sub-devices): open.
- **Fine-grained SVM atomics**: not possible. V3D's L2T cache is not coherent with the CPU: there
  is no snooping, and it is flushed only at job boundaries. A CPU and a running kernel therefore
  cannot see each other's atomics.
- **Fine-grained system SVM: revisit once r29 carries the hw lane's 0003 (DRM_V3D_USERPTR).**
  Userptr pins any page-aligned anonymous/file range into the V3D MMU, with CPU caches kept in
  step by userspace. Analysis (device-free; nothing built yet):
  - Address translation. A system-SVM pointer is the malloc'd host address, above 4 GiB on
    aarch64 Linux (heap at 0xaaaa..., mmap at 0xffff...), and the V3D MMU only has 32 bits of
    address. The GPU address of a pinned range cannot equal its host address. So every global
    access with the top 32 bits set would go through a range table in the shader: an extra step
    in nir_narrow_global_addresses, with GPU address = host - range base + userptr offset.
    Addresses under 4 GiB (cl_mem buffers and device-placed SVM, already mapped host = GPU) stay
    on the fast path. Pointers stored in memory stay host addresses, so host and kernel agree.
  - Which ranges get pinned. V3D cannot take page faults and replay them, so everything a kernel
    may touch must be pinned before launch. "Pin on first use" can only see pointers the runtime
    is given (kernel arguments and CL_KERNEL_EXEC_INFO_SVM_PTRS), not pointers stored inside data
    (lists, trees). Those are exactly what system SVM promises. Pinning every writable private
    mapping from /proc/self/maps at each launch would cover them, because without SVM atomics the
    kernel can only learn pointers that existed at the sync point. But it commits physical memory
    for every touched-or-not page of each mapping (thread stacks, malloc arenas), and the total
    must fit the 4 GiB GPU address space that all BOs share.
  - Coherency. CPU caches: clean every pinned range before launch, clean+invalidate after
    completion. The spec allows the host and device to update non-overlapping bytes at the same
    time without atomics. With malloc memory mapped cacheable on a non-coherent GPU, a host write
    and a kernel write to different bytes of the same 64-byte line during a kernel can lose one
    update (the CPU's write-back of the whole line overwrites the GPU's bytes, or the reverse).
    The existing fine-grained buffer SVM avoids this because its BOs are write-combined on the
    CPU. Userptr pages cannot be.
  - What can be offered honestly: system SVM only for programs where host and device never write
    the same cache line during a kernel, with every touched range either passed to the kernel or
    pinned through the /proc/self/maps sweep. That is less than CL_DEVICE_SVM_FINE_GRAIN_SYSTEM
    promises, so it cannot be reported in CL_DEVICE_SVM_CAPABILITIES. At most it is an opt-in
    (RUSTICL_FEATURES-style) mode with the cache-line rule written down. The shader translation
    also costs a range lookup on every access through such a pointer.
  - What userptr does give in full: zero-copy CL_MEM_USE_HOST_PTR buffers, through a v3d
    resource_from_user_memory on DRM_V3D_USERPTR with clean on unmap/launch and
    clean+invalidate on map/finish. That matches the vk14 lane's 0074
    VK_EXT_external_memory_host. Planned for when r29 is on the Pi.
- **cl_khr_device_enqueue_local_arg_types**: needs a clang change. clang 19 accepts only
  `local void *` block arguments.
- **Mipmaps (cl_khr_mipmap_image, _writes)**: written and built (kit-s36 onward), shim-clean.
  probes/mip.c has not run on the GPU yet.
- **cl_khr_gl_event, cl_khr_egl_event, cl_khr_egl_image**: written and built on the std1219 stack
  (build-stack-egl: rusticl, libEGL_mesa, libgallium and libgbm all build). The shim reports all
  three plus gl_sharing. None has run on the GPU yet: kit-s37e (EGLKIT=1, carries the lane's
  EGL/GL) and probes/glev.c (30 checks) are staged on the Pi, waiting for the GPU.
  No open-source implementation of any of the three exists to reuse. The upstream rusticl
  table leaves them None, and neither PoCL nor clvk has them. They are built on Mesa's own CL/GL
  interop (MR 19242, MR 21305) and EGL_MESA_image_dma_buf_export.
  - gl_event: mesa_glinterop_flush_out gains a version 2 field, export_sync. st_interop
    returns the GL sync object's fence as a sync_file fd, flushing first when its context is
    current. rusticl makes an event of type CL_COMMAND_GL_FENCE_SYNC_OBJECT_KHR, and a thread
    poll()s the fd to complete it.
  - egl_event: eglGetSyncAttribKHR checks the type (FENCE or NATIVE_FENCE). A thread waits with
    eglClientWaitSyncKHR, which needs no current context.
  - egl_image: new Mesa EGL entry eglGLInteropExportImageMESA (version-checked, agreed with the
    standards lane, which owns EGL). It returns width, height, fourcc, modifier, plane-0 fd,
    stride and offset. rusticl maps the fourcc to a CL format and imports the dma-buf with
    modifier and offset. Acquire/release are ordered by the dma-buf's implicit fences.
  - clSetUserEventStatus now rejects events that are not user events (CL_INVALID_EVENT).
- **cl_khr_external_semaphore_opaque_fd**: in patches/opencl-next.patch (M5 branch clgl-next,
  dc1a656). Built with EGL (rc=0); the shim reports it with sync_fd and gl/egl interop, and the
  shim's caps query on this base now says FULL_PROFILE. Kit kit-s38e is staged. Not run on the
  GPU; probes/semopq.c
  (exportable semaphore, export opaque fd, import into a second semaphore, signal/wait across two
  queues with a kernel, error cases) compiles and waits for the GPU.
  Learned from Mesa's Vulkan common code (vk_drm_syncobj: an opaque fd is a DRM syncobj fd,
  drmSyncobjHandleToFD/FDToHandle) and the GL_EXT_semaphore_fd path that radeonsi/iris and the
  standards lane's v3d_fence.c use (create_fence_fd(PIPE_FD_TYPE_SYNCOBJ)). Upstream rusticl,
  PoCL and clvk have no opaque-fd path to reuse (clvk hands the fd to Vulkan directly).
  - Import: create_fence_fd(SYNCOBJ) on the helper context; the fd is closed only on success.
  - Export: rusticl creates its own syncobj on the screen's DRM fd (get_screen_fd; raw syncobj
    ioctls in mesa/pipe/syncobj.rs, matching libdrm), imports it as the payload and hands out
    HandleToFD fds. No change to v3d_fence.c (standards lane).
  - A shared (opaque) payload skips rusticl's signalled-state ordering, since the other API may
    signal or wait on it. Today the signal must be submitted before the wait, because
    v3d_fence_server_sync skips a syncobj that has no fence yet. Proposed to the standards lane
    (owner of v3d_fence.c): wait with DRM_SYNCOBJ_WAIT_FLAGS_WAIT_AVAILABLE before exporting the
    sync file, as Mesa's Vulkan wait-before-signal does. Once that lands, semopq drops its
    clFinish before the wait.
  - Reported when the screen has fence_signal (what enables GL_EXT_semaphore_fd), external
    semaphores and get_screen_fd. CL_SEMAPHORE_EXPORT_HANDLE_TYPES_KHR now returns the export
    type (upstream always returned none). clReImportSemaphoreSyncFdKHR rejects opaque imports.
- gl_sharing and external memory are reported but not yet verified on the GPU (glev checks
  gl_sharing with a GL buffer).
- **b1220**: opencl-b2aee6c.patch (cfd3fd7) is 595797f's content on the GL-rebased base; the
  interop and opaque fd are for the next bundle.
- **Full CTS in parts**: Images (read/write/copy/fill), Math, Integer Ops, Conversions, Vectors,
  Profiling, Allocations, rerun of Compiler (the include files packaging fix is done) — queued
  part by part.

## Downloads

Source only, from upstream git (no binaries):
- OpenCL-CTS main, https://github.com/KhronosGroup/OpenCL-CTS, commit
  c93fafa7659cb8b7fb38f3f9fdea4adef7875859, Apache-2.0 (built on the M5; tarball
  `work/claude-opencl/opencl-cts-c93fafa7….tar.zst`, 8.4 MB).
- OpenCL-Headers main, https://github.com/KhronosGroup/OpenCL-Headers, commit
  7bb4d0f409b4f8087e1a978f67f508d6fe9f2e7f, Apache-2.0 (headers for that CTS build).
Other source dependencies are the standards lane's (`standards/cldeps.sha`).
