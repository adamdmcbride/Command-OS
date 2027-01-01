# OpenGL 4.6 and OpenGL ES 3.2 for the Raspberry Pi 5

This is Mesa's OpenGL and OpenGL ES driver for the Pi 5 (V3D) with our changes. It is an unofficial build: not from Raspberry Pi, not from the Mesa project, and **not conformance tested**. Problems with it are ours, please don't report them to them.

**It offers OpenGL 4.6, but below six of its limits.** Geometry and tessellation shaders can pass at most 64 components (16 `vec4`) to the next stage, and tessellation and fragment shaders take in at most 64. OpenGL 4.6 asks for 128 in these six places, so bigger shaders fail to link. Some of Khronos' tests fail for this reason; `RELEASE-NOTES.md` names them.

- For the **Raspberry Pi 5** only (V3D 7.1), with 64 bit **Raspberry Pi OS 13 (trixie)**. `install.sh` refuses anything else, also the Raspberry Pi 500 and the Compute Module 5: they have the same graphics chip, but nothing was tested on them.
- Command OS, our own system, has a driver of ours built in already. `install.sh` refuses there, `try.sh` works.
- What is new and what does not work: `RELEASE-NOTES.md`.
- It only changes OpenGL and OpenGL ES. Vulkan keeps the driver it has.

## Unpack it

    sha256sum -c command-v3d-pi5-1.0.tar.zst.sha256
    tar xf command-v3d-pi5-1.0.tar.zst && cd command-v3d-pi5-1.0

The first line must end with `OK`, or the download is broken: fetch it again. If `tar` can't find `zstd`: `sudo apt install zstd`.

## Try it without installing

    ./try.sh glmark2-es2-wayland

Any program can stand there. That one program, and what it starts, uses the new driver. Nothing is installed and nothing else changes. To see which driver a program gets (`sudo apt install mesa-utils`):

    ./try.sh eglinfo -B

It should show `Mesa 27.0.0-devel (git-411970f09b)`, and as renderer

- `V3D 7.1.10.2`: the graphics chip draws. This is what you want.
- `softpipe`: the processor draws, slowly, because the program can't reach the graphics chip. A program that gets this without asking for it also prints `Mesa: no graphics chip for this program, the processor draws (softpipe, slow)`.

Without `./try.sh` you see the version of your system. For X11 programs, `./try.sh glxinfo -B` shows the same.

A program that is already running takes no notice. Chromium, for example, only opens a new window of the running one, so close it first or give it its own profile: `./try.sh chromium --user-data-dir=/tmp/try`. Its page `chrome://gpu` shows the driver.

Please try the programs you need this way before you install. Installing also changes what draws your desktop.

## Install

    sudo ./install.sh

It checks the package, the Pi, the system and the libraries it needs. If anything does not fit, it stops and changes nothing. Then it

- copies the driver to `/opt/command-os/mesa-command`,
- adds one file, `/etc/ld.so.conf.d/00-command-gl.conf`, that puts this folder first where the system looks for libraries, and runs `ldconfig`,
- checks that programs would now get the new driver, and that every other OpenGL file is still the system's. If not, it takes everything back.

No file of the system is replaced, and nothing is restarted. Restart the Pi when it suits you.

If the disk is full, it takes everything back. If the power goes in the middle: `sudo ./remove.sh` in this folder, then install again.

## The way back

    sudo /opt/command-os/mesa-command/remove.sh

That one command works without this download, without a network and **without a picture on the screen**. It removes the added file first, then the driver, and tells you whether the system's own files are what they were. Then restart the Pi.

If the screen stays black or the desktop does not start:

1. From another computer, if ssh is on: `ssh you@your-pi`, then the command above, then `sudo reboot`.
2. At the Pi: `Ctrl`+`Alt`+`F2` for a text console, log in, the same two commands.
3. If the keyboard does nothing either: switch the Pi off, put its card into another computer, open `cmdline.txt` on the small partition (`bootfs`) and add ` systemd.unit=multi-user.target` at the end of its only line. The Pi then starts with text only. Log in, run the command, take the words out of `/boot/firmware/cmdline.txt` again, and `sudo reboot`.

If `remove.sh` itself is gone: `sudo rm /etc/ld.so.conf.d/00-command-gl.conf && sudo ldconfig`.

## What installing changes for your programs

| | after installing |
|---|---|
| OpenGL and OpenGL ES programs | Every 64 bit one that you start from then on uses the new driver. One that is running keeps the old. |
| How they find it | They still open the system's `libEGL.so.1`, `libGL.so.1`, `libGLESv2.so.2` (from libglvnd). These files stay the system's, the package has none with such names. libglvnd then opens `libEGL_mesa.so.0` or `libGLX_mesa.so.0`, and these two, `libgbm.so.1` and `libgallium-27.0.0-devel.so` come from the new folder. |
| The desktop (labwc) and Xwayland | They use it from the next login or restart, and so does the login screen. A fault in the driver could therefore cost you the picture: see the way back. |
| Chromium | It has its own OpenGL library (ANGLE). Where that draws with OpenGL, it opens the system's `libEGL.so.1`, and so gets the new driver from its next start. Where it draws with Vulkan or in software, nothing changes. The sandbox of its graphics process stays on, the package changes nothing about it. |
| Vulkan, video decoding | No change. |
| **OpenGL without the graphics chip** | **Too slow for games and 3D desktops.** This is for X servers of their own, such as Xvfb, xrdp and some VNC servers, for programs without the right to open `/dev/dri`, and for `LIBGL_ALWAYS_SOFTWARE=1`. The system's driver draws there with llvmpipe, which turns shaders into machine code. This package has only softpipe, which works them out step by step and on one processor core. In the EGL tests the pictures were right; GLX by software is not proven (see below); A remote session that shows your normal desktop is not affected. |
| Zink (OpenGL on top of Vulkan) | Not in this package. `MESA_LOADER_DRIVER_OVERRIDE=zink` no longer works. |
| Flatpak, containers, 32 bit programs | No change, they bring their own driver. |
| System updates | They may renew the system's Mesa. The new driver stays in use until you remove it. |

One program can go back to the system's driver while this one is installed, for example to get llvmpipe or Zink:

    LD_LIBRARY_PATH=/usr/lib/aarch64-linux-gnu program

Not tested: a whole day of work on a Raspberry Pi OS desktop that runs on this driver, a desktop on X11 (Xorg) instead of Wayland, and programs confined by AppArmor.

## Known faults

- **A shader can run for ever and reset the graphics chip** if it has a `continue` inside a `switch` that is itself inside another `switch` in a loop. Stock too. Way around it: set a variable and `continue` behind the outer `switch`.
- Mipmaps of sRGB textures (`glGenerateMipmap`) are averaged in linear light, which takes more time. This gives the faster way to one program, which averages the stored values like stock and makes fine patterns too dark in the smaller levels: `v3d_fast_srgb_mipmaps=true ./try.sh program`.
- When the Pi runs out of memory for graphics, a program can crash where it should only lose a picture: when it makes views of images or textures, draws with indices from its own memory, or lets a geometry shader choose among several viewports. Upstream Mesa has this too, by reading its code.
- A vertex or tessellation shader that passes the result of an atomic operation on to the fragment shader, or needs it in another way for what it draws, runs that operation more than once per vertex: again for every tile of the picture that the triangle touches. So its counters can come out too high, and all other writes to memory of that shader repeat too. Geometry shaders may repeat their writes as well: we have not counted it. Stock has no storage buffers in vertex shaders. Its atomic operations on images there, which it offers in OpenGL ES, repeat in the same way, by reading its code. Way around it: count in a compute shader.
- Geometry and tessellation shaders can pass at most 64 components (16 `vec4`) to the next stage, and tessellation and fragment shaders take in at most 64. OpenGL 4.6 asks for 128, so bigger shaders fail to link. Stock has the same 64, which is enough for the OpenGL 3.1 that it offers.
- A draw can be missing although its shaders stay within the 64 components. The driver then prints `reads more input components than the 64 the hardware has` or `a tessellated draw was dropped (capacity)`. It happens with triangles, lines and points:
  - without a geometry shader, if a vertex or tessellation evaluation shader writes `gl_Layer` or `gl_ViewportIndex` and passes on 60 components or more (59 if it writes both, and one less if it writes `gl_PointSize` too),
  - with a tessellation evaluation shader but no control shader, if the fragment shader reads `gl_PrimitiveID`, from 57 components on (53 with `gl_Layer` or `gl_ViewportIndex`, 49 with both).
- `gl_PrimitiveID` in a fragment shader was wrong in multiview drawing. The code has changed, but we have no test that proves it right.
- A valid shader with `xfb_offset` on an array of two or more blocks does not link: the linker says that a variable "is causing aliasing". Way around it: write the blocks one by one. Stock's OpenGL 3.1 does not offer `xfb_offset`.
- Two threads that make Wayland windows at the same moment could stop the program or make it wait for ever: both wait for answers at the same place. We know this from reading the code. In our test with four threads this driver went on in 3 of 3 runs, stock in none of 3.
- `EGL_KHR_cl_event2` is offered only to a program that has loaded OpenCL before it starts EGL, and then it works (tested with our own OpenCL driver, which is not in this package). The Raspberry Pi OS driver always lists it, but refused every attempt to use it.
- A program that goes on drawing into an X11 window that is already destroyed can wait for ever. Stock too, by reading its code.
- An X11 program can hang if one thread waits for a screen time while another thread uses the same X11 `Display`. It happens in two calls: `eglSwapBuffersRegion2NOK` with a swap interval above 0, which is new with this driver, and `glXWaitForMscOML`, where the Raspberry Pi OS driver has the same fault (Mesa 26.2.8, built from source). For `glXWaitForMscOML` it is enough that the other thread swaps a window of its own. Ordinary buffer swaps are not affected: `eglSwapBuffers` went on beside a second thread. We ran the source of both drivers with a simulated graphics chip and a test X server, not on a Raspberry Pi: each of these cases hung in 3 of 3 runs, and with one thread the same calls came back.
- In an X11 program, `glXWaitVideoSyncSGI` right after `glXSwapBuffers` often returns too early, with a count that does not have the remainder the program asked for. One thread is enough. Mesa 26.2.8, built from source, has the same fault. We ran the source of both drivers with a simulated graphics chip and a test X server, not on a Raspberry Pi: 155 to 199 of 200 answers were wrong. The repair is planned for the next version.
- After `glBitmap` with a shader that samples textures, changing textures or the program before the bitmap is drawn can crash the program or draw the bitmap with the wrong texture. Way around it: `glFlush` after the bitmap. Stock has the same code, by reading. We saw it with other Mesa drivers and did not try it on the Pi. The repair is planned for the next version.
- A short loop that counts down to a changing limit whose largest value the compiler knows, such as `for (int i = 20; i >= int(gl_LocalInvocationIndex); i--)`, can end too early, so the last values are missing. Way around it: count upwards, `for (int i = int(gl_LocalInvocationIndex); i <= 20; i++)`. Stock's source has the same fault. Found without the graphics chip, not run on the Pi. The repair is planned for the next version.
- Logic operations (`glLogicOp` other than `GL_COPY`) can give wrong colors, and some shaders are refused by the compiler. It happens if the shader also writes depth, stencil or the sample mask, or leaves out a render target before the last one; if the shader writes, or the target has, fewer than four channels; if the shader writes a 16-bit float color such as `f16vec4`; if the target holds signed integers, signed normalized values, or normalized values with 4, 5, 6 or 16 bits; in 10-bit windows and imported buffers that store blue in the low bits (`GL_RGB10_A2` textures and renderbuffers are right); and with multisampling, in an sRGB or float target beside one that the operation applies to. Stock has the same code, by reading, but does not offer 16-bit float colors. Found with a test on the processor, not tried on the Pi. The repair is planned for the next version.
- Reading pixels with `GL_BGRA` and `GL_UNSIGNED_INT_2_10_10_10_REV` into a buffer object (`glReadPixels` or `glGetTexImage`, `GL_PIXEL_PACK_BUFFER`) writes nothing: the buffer keeps its old contents. Way around it: read into the program's own memory, which is right. Stock is wrong there too: it writes wrong pixels into the buffer. We compared 68 pairs of format and type; this was the only one that differed.
- Integers that do not fit keep only their low bits. OpenGL wants the largest or smallest value that fits: 300 as `GL_BYTE` must give 127, and gives 44. It happens
  - when integer pixels are read into a buffer object as a narrower type. We measured 32 bit signed and 16 bit unsigned pixels as `GL_BYTE`, `GL_UNSIGNED_BYTE` and `GL_SHORT`, and 16 bit signed pixels as `GL_RGBA_INTEGER` with `GL_UNSIGNED_INT_8_8_8_8_REV`. Stock gives the same wrong values. Into the program's own memory these were right, with both drivers,
  - when integer pixels are read as `GL_RGBA_INTEGER` with `GL_UNSIGNED_INT_2_10_10_10_REV`, into the program's own memory too. We measured `GL_RGBA16UI`, `GL_RGBA32UI` and `GL_RGBA32I`. Stock gives the same wrong values. Way around it: `GL_BGRA_INTEGER` or `GL_UNSIGNED_INT_10_10_10_2`, which were right with both drivers,
  - when 16 or 32 bit RGBA integers are loaded into a `GL_RGB10_A2UI` texture, from the program's own memory or from a buffer object. Stock gives the same wrong values. Loading numbers that do not fit into `GL_RGBA8I`, `GL_RGBA8UI` and `GL_RGBA16I` was right, with both drivers,
  - when a shader stores them into an image (`imageStore`). We measured `rgba8i`, `rgba8ui` and `rgba16i`, where stock gives the same wrong values, and `rgb10_a2ui`, not compared with stock. Way around it: `clamp` in the shader.
- A shader that stores a negative constant into an image with 8 bit signed normalized channels (`rgba8_snorm`, `rg8_snorm`) gets a wrong value in the next channel: a negative red spoils green, a negative blue spoils alpha. Stock does the same with `rgba8_snorm`. Way around it: take the value from a uniform, which was right.
- 82 of Khronos' OpenGL 4.6 cases fail because of these faults with pixels, integers and image stores. They pass with a trial build that has first repairs. These do not cover every such read and upload yet. The repairs are planned for the next version.
- Drawing or copying stencil into a one-dimensional texture (`GL_TEXTURE_1D` or `GL_TEXTURE_1D_ARRAY` with `GL_DEPTH32F_STENCIL8`) can stop the graphics chip, which is then reset. Only in desktop OpenGL. Stock too. Two other projects report this memory layout as unsafe on this chip; we have not seen it. Way around it: a 2D texture of height 1, or `GL_DEPTH24_STENCIL8`.
- Queries that count fragments, and geometry shaders that write to storage buffers or images, use memory without spare room at its end. At worst the kernel logs an MMU error for a read past the end; nothing is written there. By reading the code, never seen. Stock does not have these two.
- A desktop OpenGL program can crash in `glLinkProgram`, or be refused although it is right, if it has several shader objects of one stage that share a variable and only a later one gives it the starting value. Mesa 26.2.8, built from source, does the same. OpenGL ES and WebGL cannot reach this fault. Way around it: give the starting value in the first shader object that declares the variable. The repair is planned for the next version.
- A shader that names a constant in one of two layout numbers crashes the program in `glCompileShader`: `const int n = 1; layout(xfb_buffer = n, xfb_stride = 16) out;` or `const int n = 2; layout(num_views = n) in;`. The first is right GLSL, only in desktop OpenGL (GLSL 4.40 and later, or `GL_ARB_enhanced_layouts`); stock on this chip does not offer it. The second, in a vertex shader, also crashes in OpenGL ES 3.0 to 3.2, where a compile error is due, and without the multiview extension; stock has the same fault. We ran the GLSL compiler alone, built from the source of this driver and of Mesa 26.2.8: both crash with both shaders, and not with thirteen other layout numbers. What stock offers we only read. WebGL in Firefox and Chromium should not reach it: their shader translator takes only written numbers there (read, not run). Way around it: write the number itself. The repair is planned for the next version.
- `glLinkProgram` can crash when another thread changes an attached shader at the same moment, through a shared context. Stock too: 9 of 200 runs, this driver 4 of 200.
- OpenGL through GLX without the graphics chip is not proven. The X server for it on our test system, Xvfb, offers no GLX, with the system's own libraries neither. EGL windows on the same server were right. GLX with the graphics chip is tested: Godot 3 draws through it, in windows of Xwayland.
- Shaders that use 64 bit floating point (`double`) together with subgroup operations can take minutes to compile. The graphics chip has no 64 bit floating point, so the driver replaces it with very long integer code. Of Khronos' tests, 35 of this kind ran between 17 seconds and 15 minutes. They pass. Stock's OpenGL has no `double`, so there is no comparison.
- `MESA_SPIRV_DEBUG` can't print SPIR-V as text in this build.

## Repaired, but without a test of its own on the Pi

The repairs of these faults are in the source. We have not proven each of them on a Raspberry Pi 5 with this driver.

- A buffer that a shader writes during a draw, and that a later draw reads as indices, vertices or uniforms, could still hold the old data there, even after `glMemoryBarrier`.
- `eglQueryDeviceStringEXT` could return NULL for the driver name, and the device UUID could be all zeros, if two threads asked the same EGL device for the first time at the same moment.
- A renderbuffer made from an EGL image ignored the colour space that the program asked for (`EGL_EXT_image_gl_colorspace`).

## Source and licence

`source/` has all changes as patches against upstream Mesa, and `source/BUILD.md` says how to build them, and why the driver shows the name of our source before its last repair. Our changes are under the MIT licence; `LICENSE` says exactly what it covers. Some changes are based on work that others offered to Mesa, also under the MIT licence: `AUTHORS.md` names them. The rest keeps its own licences, see `licenses/`. `SHA256SUMS` lists every file.
