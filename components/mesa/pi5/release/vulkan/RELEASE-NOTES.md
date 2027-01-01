# Vulkan driver for the Raspberry Pi 5, version 1.0

Mesa's Vulkan driver for the Pi 5 with changes, some of them ours and some by others. It is unofficial: not from Raspberry Pi, not from the Mesa project.

## What it adds

| | Raspberry Pi OS (Mesa 26.2.8) | This driver |
|---|---|---|
| Vulkan | 1.3 | 1.4 |

New for programs are, among others:

- tessellation shaders
- 64 bit numbers in shaders
- BC1 to BC7 textures, and HDR textures in ASTC
- large tables of textures and buffers that a shader chooses from freely (descriptor indexing). For input attachments this has a fault, see the known faults in `README.md`
- indirect draws with a count that the graphics chip has written
- several viewports, and drawing into several layers at once
- pipeline statistics
- H.265 decoding with Vulkan Video
- ray tracing, done in shaders. It is experimental and slow, and `V3DV_RT=0` turns it off
- a program whose work made the graphics chip hang, so that the kernel reset the chip and that work was lost, is told so with `VK_ERROR_DEVICE_LOST`. Raspberry Pi OS's own driver (26.2.8) does not report it

Not all of this is our work. Tessellation is based on a merge request to Mesa by JaeHoon Lee (!43506), push descriptors on one by Stefano Marchesi (!42842), and drawing many draws in one command is by Maíra Canal (!46894). Ray tracing, texture decoding and other parts are based on other open source drivers and projects. `AUTHORS.md` names them all.

## Which systems

- **Raspberry Pi OS 13 (trixie), 64 bit, on a Raspberry Pi 5.** It can be tried without installing, installed, and taken back with one command. Debian 13 or newer on a Pi 5 should work the same way.
- **Command OS** has a driver of ours built in already. There the package can only be tried, not installed.
- Nothing else. The installer refuses other computers, also the Pi 500 and the Compute Module 5.

## Repaired

- `vkGetPipelineCacheData` with a buffer that is too small returned data that a program cannot use again at 8,044 of 8,077 sizes with Mesa 26.2.8; with ours at 0 of 12,642. We tried every size from 0 to the full one, without a graphics chip.
- Parts of a drawing could be missing or wrong if a vertex shader reads `gl_VertexIndex` or `gl_InstanceIndex` and other attributes, but does not need its first attribute for the position. It happened if the values for the position fill exactly 8, 16 or 24 places, or if the first attribute only feeds an output that the next stage does not read. The Vulkan driver of Raspberry Pi OS (Mesa 26.2.8, run on Command OS) has the same fault.
- With `robustBufferAccess`, a vertex attribute whose offset put it outside its vertex buffer could be read from other memory, or cause a memory error on the graphics chip. Now it reads zeros, or data from the memory of its own buffer.
- If the memory for shaders that need more registers than the chip has could not be allocated, the program crashed at its first draw or compute job. Now creating the pipeline fails with `VK_ERROR_OUT_OF_DEVICE_MEMORY`.
- If the graphics chip was reset while a submission still waited for a timeline semaphore value that the program never signals, `vkDestroyDevice` could wait for ever. Now it returns. We tested this without a graphics chip.
- Vulkan Video: a program that breaks the rules and decodes a 10-bit video into an 8-bit image could hang the graphics chip. Now the driver does not decode a picture into an image of another bit depth, and the status query reports the failure.
- If a program sampled its swapchain images, or used them as storage images or input attachments, and the display took only linear images, the pixels were read or written in the wrong places, partly outside the image. Now the driver shows a copy in that case. Programs that only draw or copy into their swapchain images are not affected.
- If a compute job or a copy wrote vertices or other data for a drawing, another drawing waited for it, and the barrier of the next one named only that other drawing, the chip could begin to sort the next one into tiles before the data was written. That drawing could then be wrong.
- The driver can join a render pass with the pass after it. If the passes drew only a part of an image, pixels beside that part could be overwritten. Now only passes that cover the whole image are joined.
- With a render area that begins inside a picture, pixels beside it could be overwritten if the pass did not load the old contents: with dynamic rendering, if the area ends at the right and lower edges of its images, and in passes that draw only multisampled depth. Now the old contents are loaded in these cases. For areas that fit the tiles exactly see the known faults in `README.md`.
- An input attachment that was written earlier in the same render pass could be read with its **old** content after a barrier in that pass. This concerned elements after the first one of an array of input attachments, also with a constant index, where Mesa 26.2.8 ends its job at the barrier, and three uses that Mesa 26.2.8 does not offer: an array with an index that is not constant, local read in dynamic rendering with a pipeline made for attachment feedback loops, and rendering that is suspended and resumed, with a memory barrier and attachments with the store operation `VK_ATTACHMENT_STORE_OP_DONT_CARE`. Now such a barrier ends the driver's job, and the next job loads the content again. With a constant index other than 0 the shader could also read **another** picture of the same render pass, because the driver added the index twice. Now it is added once. Found and checked in recorded jobs, not tested on the chip.
- The query for the number of bottom level pointers in an acceleration structure returned 8 times the right number, so a program that relied on it could write past the end of its own memory.
- Pipeline statistics queries could report counts that were too low, because drawing could begin before the query was set to zero.
- A closest hit or miss shader that traced rays at two places in one loop could give a wrong result, because the stack was measured for the last call and not for the largest. This was in Mesa's shared code.

## Known faults worth knowing first

| What goes wrong | When | Raspberry Pi OS's own driver (26.2.8) |
|---|---|---|
| The graphics chip can hang, and the kernel restarts it | if two programs start certain compute work at the same moment: 4 times in 640 double starts in our test with an earlier build. The cause is not proven | 4 times in 640 with the Raspberry Pi OS driver on the same system (Command OS). The kernel of Raspberry Pi OS was not tested |
| Wrong colours | in Gamescope 3.16.30. It starts. Gamescope itself also keeps a small shared-memory file open for each new mouse pointer image | not checked |
| Some wrong pictures in H.265 | `ffmpeg` 6.1 to 7.1 with several threads. Way around it: `-threads 1` before `-i` | not checked |

`README.md` has all of them, and ways around them.

Good to know: counters written from vertex, tessellation or geometry shaders can come out higher than you expect, because the chip runs these shaders more than once. Vulkan allows this. `README.md` says more.

## Tests

**This driver is not certified, and we do not claim that it conforms to Vulkan.** Programs can ask a driver for its "conformance version", and this one answers 1.4.6.2. That number comes unchanged from Mesa. This build was not submitted to Khronos.

**The long test lists did not run with exactly this library, but with builds before it.** All of this ran on a Raspberry Pi 5 with Command OS.

- With exactly this library (its SHA-256 begins with `93d9615a`): the tests for the wait before a drawing is sorted into tiles, for pixels beside joined passes and for pixels beside a render area, hidden pixels, vertex input after a clear or a blit, vertex shaders that read the vertex or instance number, H.265 video, and a window on the desktop.
- With the build before it (`38a2b856`): pixel comparisons, ray tracing scenes of ours; 17 lists of the memory model and 4 lists about synchronization; one list of single cases; 7 lists about lines, adjacency and other drawing; 15 of 19 robustness lists; the random sample of 30 lists; the small programs for the repairs, except those named with a later build.
- With an older build, 2 before this one (`be8b3880`): 55 main lists, with the memory model and synchronization; the list of single cases; the same 7 lists about drawing; 20 lists of queries; 42 more lists of robustness; 16 lists of ray tracing; 50 more lists of ray tracing; all 19 robustness lists; the random sample.

The numbers of the Khronos tests, of all these builds together:

- 262979 cases of the Khronos Vulkan tests, in 314 lists: 129189 passed, 1695 failed and 132095 ask for something that the driver does not offer. A case that is in several lists counts once. The whole suite has more than 3 million cases, so this is a small part of it.
- A random sample of 30 lists ran with two of the builds (`be8b3880` and `38a2b856`): 29,990 names that none of our other lists had when we drew it. 27,872 of them exist in our version of the tests: 13,238 passed, 2 failed and 14,632 ask for something that the driver does not offer. A sample can miss faults that show in few cases.
- 4661 more names in our lists do not exist in the version of the tests that we used, so they were not run and are not in these numbers. A list that ran with two builds counts twice here.
- The failures by cause: 960 failed with a fault that we know: reads outside an image or a storage texel buffer that has no declared format in the shader return alpha 1 instead of 0. `README.md` has it.
21 failed with a fault that we know: with `robustBufferAccess2`, a vertex whose index lies past the end of the bound index range is left out, where index 0 should be used. `README.md` has it.
1 failed with a fault that we know: `vkCmdResolveImage` into a 3D image writes the wrong slice, or none, for some formats. `README.md` has it.
1 failed with a fault that we know: `vkGetDeviceProcAddr` gives no address for `vkCmdCopyMemoryToImageIndirectKHR`, a function that the driver does not support. `README.md` has it.
708 failed with a fault that we know: ray queries in vertex, tessellation and geometry shaders are refused: creating the pipeline fails with `VK_ERROR_UNKNOWN`. `README.md` has it.
2 failed: the test itself reads cached memory without `vkInvalidateMappedMemoryRanges`, which Vulkan asks for. We looked for the cause, and with that call added they passed.
- With `be8b3880`, a program of ours read all four channels back in vertex, fragment, compute and ray generation shaders: where the alpha fault shows, only alpha is wrong. It covers the image types and texel buffer lengths of these cases, not their volatile, unrolled, push descriptor and template variants.
- In the runs with `be8b3880` two cases crashed, once each. The repeats ran with exactly this library: `dEQP-VK.robustness.image_robustness.push.notemplate.rg32ui.dontunroll.nonvolatile.sampled_image.no_fmt_qual.img.samples_1.2d.comp` ended with a crash of the test program. We then ran it alone 20 times, and it passed every time. We do not know the cause.
`dEQP-VK.robustness.image_robustness.push.notemplate.rgba32ui.dontunroll.volatile.storage_image.no_fmt_qual.img.samples_1.2d_array.comp` ended with a crash of the test program. We then ran it alone 20 times, and it passed every time. We do not know the cause.
- Ten of the lists, about synchronization, ran with the kernel's timeline syncobj capability hidden from the driver, so that it takes the same path as on Raspberry Pi OS, whose kernel does not offer it. The other lists ran with the capability visible, as on Command OS.
- With an earlier build, one case of those ten lists ended with a crash of the test program, once: `dEQP-VK.synchronization.op.multi_queue.timeline_semaphore.write_clear_attachments_read_image_geometry.image_128x128_r8g8b8a8_unorm_exclusive`. It then passed about 98 repeats, and it passed in the run with `be8b3880`. We do not know the cause.
- With another earlier build, two other cases of the robustness lists crashed the test program, once each. Each then passed 40 repeats. In both crashes one address was wrong in the same single bit. We have not proven the cause.
- 17 small programs of ours, each for a fault or an unwanted behaviour that this version repairs: all right, with the builds named above. With exactly this library, two more programs were right: 33 cases in which hidden pixels must not write to memory, and 10 in which the vertex input must survive a clear or a blit.
- Also right with exactly this library: 80 cases of vertex shaders that read the vertex or instance number, and 15 runs of H.265 video decoding with five clips in 8 and 10 bits, from 720p to 4K.
- Right with `be8b3880`, not repeated since: 704 draws with `robustBufferAccess` and `robustBufferAccess2` whose vertex data lies inside, at the end of or behind its buffer, and 24 kinds of swapchain, shown by a test program instead of a real desktop.
- The two barrier faults in `README.md` were seen on the Raspberry Pi with an earlier build (`8e48550b`) and with Mesa 26.2.8, both on Command OS. We did not repeat that with this library. The part about `TOP_OF_PIPE` and `BOTTOM_OF_PIPE` we checked only without a graphics chip, and that check showed whether a job waited, not for which job.

Not run with this library:

- **No list of the Khronos tests was complete with exactly this library when we packed it.** That includes the ray tracing, memory model and robustness lists. They ran with the builds before it, as said above.
- The two repairs of input attachments, the only changes since the build before, were found and checked in recorded jobs, without a graphics chip. They were not tested on the chip.
- The ray tracing tests, the query tests and most of the main lists ran only with the older build (`be8b3880`), not with the two builds after it.

Not run with any of these builds:

- 1,367 robustness cases, because they could read or write memory that is not theirs, use up the memory, or stop the machine.
- Cases that we hold back because they could stop the machine, such as reads of memory from other programs, and numbers of draws or textures at the limit.
- 210 cases of the memory model, one of our lists. 70 of them are of a kind that we hold back.
- 14,979 of the 72,184 ray tests: sparse resources, stress and watertightness tests, barycentric coordinates, structures with more than 512 triangles, boxes or instances, and very deep recursion.
- What the random sample leaves out: among others sparse resources, protected memory, very large images, and subgroup operations with 64 bit types.
