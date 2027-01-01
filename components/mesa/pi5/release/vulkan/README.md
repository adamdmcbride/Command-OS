# A Vulkan driver for the Raspberry Pi 5

This is Mesa's Vulkan driver for the Pi 5 (V3DV) with changes: ours, and work that others offered to Mesa, such as tessellation, push descriptors and multi-draw. `AUTHORS.md` names them. It is an unofficial build: not from Raspberry Pi, not from the Mesa project, and **not conformance tested**. Problems with it are ours, please don't report them to them or to the people in `AUTHORS.md`.

- For the **Raspberry Pi 5** only (V3D 7.1), 64 bit. Not tested on, and refused by `install.sh` for, other computers with the same chip (Pi 500, Compute Module 5).
- Tested on a Raspberry Pi 5 with Command OS, our own system: the long test lists with builds before this one, and only shorter tests with exactly this library. `RELEASE-NOTES.md` says what was and was not run.
- Made for Raspberry Pi OS 13 and Debian 13 or newer, 64 bit: every library and function it needs is there. `install.sh` checks that before it changes anything.
- In Command OS it can only be tried, not installed: that system chooses its driver in another way.
- It only changes Vulkan. OpenGL programs and the desktop's own drawing keep the driver they have.

## Try it without installing

    ./try.sh vkcube

That one program uses the new driver, nothing else does. The same by hand: `VK_DRIVER_FILES=/full/path/share/vulkan/icd.d/command_v3dv.aarch64.json program`. `./try.sh vulkaninfo --summary` should show `Mesa 27.0.0-devel (git-3ce03d670d)`.

## Install, and the way back

    sudo ./install.sh
    sudo /opt/command-v3dv/remove.sh

`install.sh` checks the package, the Pi and the libraries it needs, and refuses if anything does not fit. It copies the library to `/opt/command-v3dv` and changes one file, the system's description of its Vulkan driver (`broadcom_icd*.json`), which it keeps. Mesa's own files stay where they are and nothing is restarted. `remove.sh` puts everything back; the copy in this folder does the same, also after an installation that was cut off. Our OpenGL package can be installed beside this one, in any order. A system update may put its own description back too; then the system's driver is in use again.

## Speed

We did not compare the speed of this release with the Vulkan driver of Raspberry Pi OS.

## Ray tracing: experimental

The Pi 5 has no ray tracing hardware. This driver does all of it **in shaders**, so expect it to be slow. It is on from the start. This turns it off for one program:

    V3DV_RT=0 ./try.sh program

Then `VK_KHR_acceleration_structure`, `VK_KHR_ray_query`, `VK_KHR_ray_tracing_pipeline`, `VK_KHR_ray_tracing_maintenance1`, `VK_KHR_deferred_host_operations` and `VK_KHR_pipeline_library` are no longer offered. Do this if a program picks ray tracing by itself and becomes slow or unstable.

- Ray queries work in **fragment and compute** shaders and in the shaders of a ray tracing pipeline.
- In **vertex, tessellation and geometry** shaders they are refused, although the driver offers the extension: creating the pipeline fails with `VK_ERROR_UNKNOWN` and a line in the log. **A program cannot find this out before.** Vulkan has a single switch, `rayQuery`, for all kinds of shaders, and we report it as on. In a test one such shader reset the graphics chip.
- Ray tracing pipelines are there too. Of hit and miss shaders that trace again (recursion) we tested the depths that the Khronos tests number 0 to 7; deeper ones are **untested on the hardware**. The driver ends such a ray after 65,536 steps, so a shader that recurses for ever gives a wrong picture.
- Large scenes can take longer than the system allows one job. Then the graphics chip is reset, and the program loses its device.
- When a structure is built from more than 512 boxes or triangles, the sorting shader lets groups wait for each other without a limit. If the chip does not run them together, it is reset in the same way. (Read from the code, not seen.)
- With a build before this library (`be8b3880`), ray tracing ran on the graphics chip like this: 57066 cases of the Khronos tests, 16373 passed, 39985 ask for something that the driver does not offer, 708 failed. Whole scenes: eight small scenes of ours, four with ray queries and four with ray tracing pipelines, with the build before this library (`38a2b856`), right when compared with the same pictures calculated by the processor.

## Good to know

**Counters written from vertex, tessellation or geometry shaders can come out higher than you expect.** The chip runs these shaders once while it sorts the drawing into tiles, and once more for each tile that the drawing covers. Their writes to memory then happen again too. Vulkan allows this: it only promises that these shaders run at least once. With earlier builds we counted 2 times as many writes for a drawing inside one block of 64x64 pixels, and 17 times as many for one that covered 16 blocks. In tessellation control shaders the driver leaves the repeated writes out, unless the shader also reads from a storage buffer, a storage image or a buffer address, or needs the result of an atomic operation. If you need an exact count, count in a compute shader. The driver of Raspberry Pi OS (26.2.8, run on Command OS) gave the same numbers in vertex and geometry shaders; it has no tessellation.

## Known faults

These are ours, or not in every Mesa release:

- Cooperative matrices (`VK_KHR_cooperative_matrix`) work only in the size the driver lists, 16x16. With another size, which the Vulkan rules forbid, `vkCreateComputePipelines` fails with `VK_ERROR_UNKNOWN`. Mesa 26.2.8 does not offer this extension.
- Tessellated **indirect** draws with more than 32,768 instances are not split, because only the graphics chip knows their number. They can give wrong pictures or hang the chip. Direct draws are split. Read from the code, not run.
- `vkCmdDrawIndirectCount` and `vkCmdDrawIndexedIndirectCount` can go wrong if they are recorded in a secondary command buffer inside a render pass, and that command buffer has many draws. Then more records can be drawn than the count says, and commands after them in the same command buffer can run twice. It happens most with records that the driver has to draw one by one: with a stride above 1,020 bytes, or with a vertex shader that reads `gl_DrawID` or `gl_BaseVertex`. With other records it is much rarer: in our test 1 of 128 such command buffers was wrong, and only with a count of 0. It does not happen if the program has enabled the feature `nestedCommandBuffer`. Way around it: enable that feature, or record these draws in the primary command buffer. We found it with a test on a simulated chip, not on the Pi: of 3,000 records with a stride of 1,024 bytes, a count of 0 drew 2 and a count of 5 drew 7. The driver of Raspberry Pi OS (26.2.8) does not offer these commands.
- **Dynamic rendering that is suspended and resumed** (`VK_RENDERING_SUSPENDING_BIT`, `VK_RENDERING_RESUMING_BIT`) has faults. Way around them: do not use `vkCmdDrawIndirectCount`, `vkCmdDrawIndexedIndirectCount` or conditional rendering (`VK_EXT_conditional_rendering`) in rendering that is suspended or resumed, and do not suspend rendering in a command buffer begun with `VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT`. Otherwise the program can crash in `vkQueueSubmit`, the picture can be wrong, and the graphics chip may hang. With `SIMULTANEOUS_USE` ordinary draws are enough, if there are many: the driver then submits a damaged copy of its commands. Mesa 26.2.8 has the same code for that copy; we read it there and did not run it. It offers neither these two draw commands nor conditional rendering. We found the faults by reading the code and with tests on a stand-in for the chip, not on the Pi.
- With several viewports: if a command buffer lowers the number of viewports (`vkCmdSetViewportWithCount`, or a pipeline with a fixed number), draws, and then goes back to the larger number with the same values as before, things in the added viewports can be clipped wrongly in depth or be missing. Way around it: keep the full number throughout, or set one viewport to another value and then to the right one before the next draw. We saw the wrong depth range in the recorded commands on another computer and know the rest from reading the code; it was not run on a Raspberry Pi.
- Gamescope 3.16.30 starts, but its colours are wrong. Gamescope itself also keeps a small shared-memory file open for each new mouse pointer image, so the number of its open files grows.
- With `robustBufferAccess2`, a vertex index past the end of the bound index range should count as index 0. The graphics chip leaves that vertex out instead. Programs that stay inside their index buffer are not affected. In our test with points nothing beside the range was read. The same happens without `robustBufferAccess2`, where the Vulkan rules allow it. Mesa 26.2.8 does not offer `robustBufferAccess2`.
- `VK_KHR_copy_memory_indirect` is offered without copies from memory to images (`indirectMemoryToImageCopy` is false), and `vkGetDeviceProcAddr` then returns NULL for `vkCmdCopyMemoryToImageIndirectKHR` instead of a function pointer. A correct program never calls that function.
- In a 3D image with more than 2 mip levels, a 2D view of level 2 or above (`VK_EXT_image_2d_view_of_3d`) and a storage view of a range of slices (`VK_EXT_image_sliced_view_of_3d`) can read and store the wrong texels inside that level. This can happen when the width or height of the level differs from the power-of-two size it is stored with, for example level 2 of an 18x64 RGBA8 image. Drawing to the slice as a colour attachment is right, and nothing outside the level is touched. We found this with a computer model of the memory layout, not by a test on the chip. Mesa 26.2.8 does not offer these extensions.
- If the driver joins two subpasses, and the second one reads an input attachment that the first one wrote, from an array with an index that is not constant, the shader can read the **old** content. Way around it: a constant index. Mesa 26.2.8 does not offer an index that is not constant here. Found in recorded jobs without a graphics chip, not seen on a Raspberry Pi.
- In dynamic rendering that is suspended and resumed, with a barrier for local read (`VK_KHR_dynamic_rendering_local_read`) in the resumed part, an attachment with the store operation `VK_ATTACHMENT_STORE_OP_NONE` can lose what was drawn or cleared before that barrier. The rest of the pass then sees the **old** content of the image. Way around it: `VK_ATTACHMENT_STORE_OP_STORE`. Mesa 26.2.8 does not offer local read in dynamic rendering. Found by reading the code, not seen on a Raspberry Pi.
- Ray queries in vertex, tessellation and geometry shaders are refused, see above.
- If the graphics chip is reset while a submission still waits for a timeline semaphore value that the program never signals, `vkQueueWaitIdle` can wait for ever. Mesa 26.2.8 has the same code.
- If `vkEndCommandBuffer` returns an error, do not submit that command buffer. Vulkan forbids it.

## Not offered in this version

The driver has parts of these, but they are not right yet, so it doesn't offer them. Programs that ask first take another way.

- Transform feedback and the query of generated primitives (`VK_EXT_transform_feedback`, `VK_EXT_primitives_generated_query`).
- Dynamic rendering with a pipeline that has other attachments than the rendering (`VK_EXT_dynamic_rendering_unused_attachments`).
- The line rasterization mode as dynamic state (`extendedDynamicState3LineRasterizationMode`).

## Known faults that Mesa 26.2.8 has as well

We have not fixed these yet:

- Two programs that start certain compute work at the same moment can make the graphics chip hang. The kernel then restarts it, and the work that was running is lost. In our test it happened 4 times in 640 double starts with an earlier build, and 4 times in 640 with the Raspberry Pi OS driver on the same system (Command OS). Raspberry Pi OS itself, with its own kernel, was not tested. We have not proven the cause.
- A multisample resolve at the end of a render pass can write every layer of the attached view, also layers outside the view mask or beyond the layers of the render pass, which Vulkan does not allow.
- `vkCmdResolveImage` into a 3D image writes the wrong slice, or none, if the format is 16 bit unorm or snorm, 32 bit float or integer. 8 bit unorm and sRGB and 16 bit float are right. In Mesa 26.2.8 we found this by reading the code, not by a test.
- Logic operations (`logicOpEnable` with another `logicOp` than `VK_LOGIC_OP_COPY`) can give wrong colours: if a target is a signed integer or snorm format, or a unorm format without 8 bits per channel (`VK_FORMAT_A2B10G10R10_UNORM_PACK32` is right, `VK_FORMAT_A2R10G10B10_UNORM_PACK32` is not); if the shader also writes depth, stencil or the sample mask, or leaves out a target before the last one; and with multisampling, in sRGB and float targets beside a target that has the operation. A shader that declares a colour output with fewer than four channels can be refused or give wrong colours. Found by reading the code and with a test without a graphics chip. Mesa 26.2.8 has the same code; we read it there and did not run it.
- Pixels next to the drawn area can be overwritten in two cases, if the old contents are not loaded (a render pass that clears or does not load, some uploads and blits). First, if the part of the picture from its top left corner to the end of the area has more than 256 tiles, for example 1920x1080 with tiles of 64x64 pixels: the driver then works on groups of tiles, and if the area begins inside such a group, the pixels of the same group that lie before the area can change. Tiles are smaller with multisampling and with several or large colour formats, so smaller pictures are affected too. Second, if a `VkFramebuffer` is smaller than its image and does not end at the edge of a tile: its last tiles can change pixels of the image outside the framebuffer. Areas that cover the whole picture are not affected, and a render pass with `VK_ATTACHMENT_LOAD_OP_LOAD` keeps the pixels. Found by reading the code and with a computer model, not seen on a Raspberry Pi. In the model Mesa 26.2.8 is wrong for exactly the same areas; we did not run it.
- Reads outside an image or a storage texel buffer that has no declared format in the shader return alpha 1 instead of 0, for formats with alpha, with `robustImageAccess2` or, for texel buffers, `robustBufferAccess2`. Mesa 26.2.8 does not offer `robustBufferAccess2`, so there this is about images only.
- A pipeline barrier without memory access flags, or one that names only `TOP_OF_PIPE` or `BOTTOM_OF_PIPE`, does not make the vertex stages of the next draw wait for earlier compute work. A single barrier with access flags, directly between the two, works, except for the storage texel buffers in the next but one point. Mesa 26.2.8 behaves the same.
- A draw or dispatch that reads the results of `vkCmdCopyQueryPoolResults` after a barrier from the transfer stage can read them before the copy is done. A barrier from `ALL_COMMANDS` with access flags works. Mesa 26.2.8 behaves the same.
- A vertex, tessellation or geometry shader that reads a storage texel buffer after a barrier can read it too early, if the barrier names only the newer access `VK_ACCESS_2_SHADER_STORAGE_READ_BIT`. Mesa 26.2.8 has this in vertex and geometry shaders; it has no tessellation. Way around it: name `VK_ACCESS_2_SHADER_READ_BIT`. Found by reading the code.
- When several barriers or transfers follow each other, a wait can be missing. This release misses fewer of these waits than Mesa 26.2.8: 56 against 95 of 412 orders of commands that we recorded. If a barrier from compute to transfer is followed by one from transfer to vertex input, with no transfer in between, the draw does not wait for the compute shader. If two transfers follow one barrier, the second may not wait. This concerns all kinds of transfers: copies, fills, updates, clears, blits and resolves. Way around it: put one barrier directly before the command that reads, with the stage that wrote as its source. Mesa 26.2.8 misses these waits too. Found by comparing recorded jobs without a graphics chip. Our one test on the Raspberry Pi with this library, a buffer copy after an image clear, did not show wrong data. It could not have shown any, because the same copy without any barrier was right as well. The orders that end in a draw's vertex stages were not tested on the chip.
- H.265 with Vulkan Video: the `ffmpeg` command of FFmpeg 6.1 to 7.1 (Debian 13, Raspberry Pi OS) decodes with several threads by default, also with `-hwaccel vulkan`, and can then submit pictures out of order. The driver may then show some wrong pictures. It writes no message and reports the decode as complete. Workaround: `-threads 1` before `-i`. mpv 0.40 and FFmpeg 8 submit in order and are not affected.
- A shader loop that counts down to a changing limit whose largest value the compiler knows, such as `for (int i = 20; i >= int(gl_LocalInvocationIndex); i--)`, can end too early, so its last rounds are missing. Way around it: count upwards, `for (int i = int(gl_LocalInvocationIndex); i <= 20; i++)`. Loops whose limit is read from a buffer were right in our test. We saw it in the code that an earlier build of this driver makes, not on a Raspberry Pi; this version has the same source for it. The source of Mesa 26.2.8 made the same mistake in our test.
- A few faults in Mesa's shader compiler remain. In rare shaders they can give wrong results or crash while the shader is compiled. We know them from reading the code and from test patterns, not from a real program.
- When two threads load the same pipeline from the shader cache on disk at the same moment, a little memory can stay in use until the program ends. We saw it in a test without a graphics chip. Mesa 26.2.8 has the same code; we read it there and did not run it.
- `VK_GOOGLE_display_timing`, which mostly programs that draw to the screen without a desktop get: if presenting a picture with a display time fails, `vkGetPastPresentationTimingGOOGLE` reports no times for the pictures after it until 60 more with a display time have been presented. The pictures themselves are still shown. We saw it in a test without a graphics chip and without a real screen. Mesa 26.2.8 has the same code; we read it there and did not run it.
- If the graphics chip is lost while a program waits in `vkWaitForFences` or `vkWaitSemaphores` without a time limit, the wait may never end.
- `vkGetSemaphoreCounterValue` can return a value and `VK_SUCCESS` although the graphics chip was lost, if no other call has noticed the loss yet.
- Some failures of memory are not checked, so a program can crash when the system has no memory left. Among them are a wait for more than 8 fences or semaphores, and long lists in the older calls for barriers, events and submits (those without a 2 in their name).
- If exporting a fence as a sync file fails, a file can stay open.
- A new swapchain can inherit the private data (`vkSetPrivateData`) of a destroyed one.
- `vkResetCommandPool` and `vkResetCommandBuffer` keep the memory of command buffers that were recorded but not submitted. The next `vkBeginCommandBuffer`, or freeing them, gives it back, so it does not grow.

We tested the last six points without a graphics chip: the one about `vkResetCommandPool` with an earlier build, the other five on the source code only. The source of the Raspberry Pi OS package (Mesa 26.2.8) failed the same tests.

For programs that show on a display directly, without a desktop, the driver reads the colours and HDR10 support of the monitor through libdisplay-info (`.so.2` or `.so.3`). If that library is not installed, HDR10 is not offered there.

The driver waits a little longer than it must after draws that could run out of tile memory. That costs some speed, and without it a program can freeze.

## Source and licence

`source/` has all changes as patches against upstream Mesa and `source/BUILD.md` how to build them. The patches also hold work of others, which `AUTHORS.md` names. Our own changes are under the MIT licence; `LICENSE` says exactly what it covers. The rest keeps its own licences, see `licenses/`. `SHA256SUMS` lists every file.
