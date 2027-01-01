# Drivers for the Raspberry Pi 5

Vulkan 1.4, OpenGL 4.6, OpenGL ES 3.2 and OpenCL 3.1 for the graphics chip of the Raspberry Pi 5. They are Mesa's drivers with our changes and those of many others. They are unofficial, not from Raspberry Pi and not from the Mesa project, and **not conformance tested**.

**[Pictures, comparisons and the whole story](https://adamdmcbride.github.io/Command-OS-Pi5-Driver-Page/)** · **[Download](https://github.com/adamdmcbride/Command-OS/releases/tag/pi5-drivers-1.0)** · [Every feature](FEATURES.md)

| | Driver of Raspberry Pi OS (Mesa 26.2.8) | This driver |
|---|---|---|
| Vulkan | 1.3 | **1.4** |
| OpenGL | 3.1 | **4.6** |
| OpenGL ES | 3.1 | **3.2** |
| Features in total | 703 | **1,285** |

Compared with the driver of Raspberry Pi OS, new are, among others, tessellation, 64 bit numbers in shaders, a million textures within reach of one Vulkan shader, PC game textures (BC1 to BC7) in Vulkan, H.265 video in Vulkan, ray tracing in shaders, and OpenCL with images, half and double precision. Not all of it is our work: tessellation, for example, is based on work by JaeHoon Lee and Rusi Genev for Mesa. [AUTHORS](AUTHORS.md) names whose work is in here.

## Speed

We did not compare the speed of these versions with the driver of Raspberry Pi OS, so we give no numbers.

## How it was tested

We ran parts of the public Khronos tests for Vulkan, OpenGL, OpenGL ES and EGL on a Raspberry Pi 5 in Command OS, and our own tests for many of the repairs. For OpenCL we ran only our own tests. This is not a conformance test, and not all of it ran on the exact files in these downloads. The Vulkan library was built last, with late repairs in three source files: the long test lists ran on the builds before it, and the short tests on the final one. Each download says in its notes what ran on which build: [Vulkan](vulkan/RELEASE-NOTES.md#tests), [OpenGL](opengl/RELEASE-NOTES.md#tests), [OpenCL](opencl/RELEASE-NOTES.md#tests).

## Install, and the way back

You need a Raspberry Pi 5 with a 64 bit system: Raspberry Pi OS 13 (trixie) for OpenGL; Raspberry Pi OS 13, or Debian 13 or newer, for Vulkan and OpenCL. There are three downloads: OpenGL, Vulkan and OpenCL. Each works without the others. OpenCL is the largest, about 73 MB, because it brings its own compiler. Unpack one, open a terminal in its folder and try it first. This installs nothing, only that one program uses the new driver:

    ./try.sh your-program

In the OpenCL download this is `./use.sh your-program`.

If your programs work, install it:

    sudo ./install.sh

For OpenCL it is `sudo ./install.sh add`.

It checks the Pi and the system first, and changes nothing if something does not fit. The driver files of your system stay as they are. The way back:

| | |
|---|---|
| OpenGL | `sudo /opt/command-os/mesa-command/remove.sh`, then restart the Pi. This also works without a picture on the screen. |
| Vulkan | `sudo ./remove.sh` in the folder of the download. Keep that folder. |
| OpenCL | `sudo /opt/command-opencl/install.sh remove`. End programs that use OpenCL first. |

The OpenGL driver also draws your desktop. Please read [what installing changes](opengl/README.md#what-installing-changes-for-your-programs) and [what to do if the screen stays black](opengl/README.md#the-way-back) **before** you install it.

## What does not work

- **Ray tracing is experimental.** The Pi has no hardware for it, so it is slow, and very large scenes can take longer than the system allows. It works in compute and fragment shaders and in ray tracing pipelines. In vertex, tessellation and geometry shaders it is refused. `V3DV_RT=0` turns it off.
- **Counting in shaders before the fragment shader.** What a vertex, tessellation or geometry shader writes to memory may be written more than once, so counters can be too high.
- **Tessellation in Vulkan** can draw wrong things or hang the chip in indirect draws with more than 32,768 instances.
- **Six limits of OpenGL 4.6** are 64 where the standard asks for 128. They are named in [FEATURES](FEATURES.md#opengl).
- **OpenGL without the graphics chip** is much slower than in Raspberry Pi OS. This is for Xvfb, xrdp and some VNC servers.
- **Mipmaps of sRGB textures** in OpenGL are exact, and slower to make than in Raspberry Pi OS.
- **When memory for graphics runs out**, a program can crash.
- **OpenCL** calculates double precision in software, which is slow. One buffer can have 1 GB at most, and a kernel that runs too long is stopped by the system.
- **Video through VA-API** is part of Command OS and not in these downloads.

The full lists: [Vulkan](vulkan/README.md#known-faults), [OpenGL](opengl/README.md#known-faults) and [OpenCL](opencl/README.md#known-limits).

## Share something with us

A black screen, a number, an idea or a patch: everything helps, and you and your AI are both welcome. [How to share](../../../../CONTRIBUTING.md). Please report problems to us and not to Mesa or Raspberry Pi.

## Whose work this is

Most of it is Mesa, made by many people over many years. [LICENSES](../../../../LICENSES.md) names the others and their licences, and [AUTHORS](AUTHORS.md) says which parts are based on whose work. Our own changes are under the MIT licence: Copyright (c) 2026 Command Team. Each download has its source as patches in its folder `source`.
