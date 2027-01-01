# An OpenCL driver for the Raspberry Pi 5

OpenCL on the graphics chip of the Pi 5, on top of Mesa's V3D driver with our changes. The part that programs talk to is Mesa's OpenCL front end and its compiler part, carried over to C++, changed and extended. `AUTHORS.md` names the people whose work this is based on. It is an unofficial build: not from Raspberry Pi, not from the Mesa project, and **not conformance tested**. Problems with it are ours, please don't report them to them.

- **New in our packages, and optional.** It is its own package. OpenGL, Vulkan and the desktop don't need it and don't notice it.
- For the **Raspberry Pi 5** only (V3D 7.1), 64 bit. `install.sh` refuses other computers.
- Made for Raspberry Pi OS 13 and Debian 13 or newer, 64 bit. It needs glibc 2.38, libstdc++ of GCC 14, zlib 1.2.4, zstd 1.4 and libdrm 2.4.99, each or newer; everything else is in the package. `install.sh` checks that every library and function it needs is there.
- It is large: **about 73 MB to download, 230 MB on the disk**. Nearly all of that is LLVM and clang, which translate OpenCL C for the chip. The driver itself is 13 MB.
- Programs find OpenCL drivers through a loader. If `clinfo` or your program says that `libOpenCL.so.1` is missing: `sudo apt install ocl-icd-libopencl1`.

`RELEASE-NOTES.md` says what was and was not run.

## Use it for one program, without installing

    ./use.sh clinfo -l
    ./use.sh PROGRAM

That one program sees this driver and no other. `clinfo -l` should show the platform `Gallium OpenCL` with the device `V3D 7.1`. The same by hand: a folder with a file `command-opencl.icd` that has the full path of `lib/libGalliumOpenCL.so.1` as its only line, and `OCL_ICD_VENDORS=/that/folder PROGRAM`.

## Install, and the way back

    sudo ./install.sh add
    sudo /opt/command-opencl/install.sh remove

`add` copies the driver to `/opt/command-opencl` and writes one new file, `/etc/OpenCL/vendors/command-opencl.icd`. Nothing of the system is changed or replaced, and nothing is restarted. An OpenCL driver that is installed already stays, and programs then see two platforms. Many programs take the first one, and which one that is depends on the loader: choose `Gallium OpenCL` in the program, or start it with `use.sh`.

`remove` deletes the file and the copy, also after an installation that was cut off. End programs that use the driver first: one that runs keeps the driver, but it can no longer translate a new kernel.

## What it offers

OpenCL 3.1 with OpenCL C up to 3.1, and programs in SPIR-V. On the Pi's chip it reports 62 extensions, `cl_khr_icd` counted, and 16 optional features of OpenCL C. Among them are images, half and double precision, subgroups, 64 bit atomics, command buffers, shared virtual memory for buffers, device enqueue, pipes, and sharing with OpenGL and EGL. Doubles are calculated in software and are slow. "Reports" is not "tested": `RELEASE-NOTES.md` has the difference.

Not there: semaphores shared through an opaque file descriptor (`cl_khr_external_semaphore_opaque_fd`; those through a sync file are there), native kernels (`clEnqueueNativeKernel`), sub-devices, and fine-grained sharing of the whole memory of the system.

## Known limits

- The first program in OpenCL C takes longer, because LLVM is loaded and the kernel is translated. The result is kept in Mesa's shader cache, and the next start is faster.
- One buffer can have 1 GB at most, one work group 256 work items.
- A kernel that runs too long is stopped by the system: the graphics chip is reset and the program loses its device. Divide long work into several calls.
- Kernels with very many operations in double precision can take very long to translate. We saw this with an earlier driver of ours and have not measured it with this one.
- An image that another program shares is refused if it has a distance between its layers (slice pitch), and so is an OpenGL texture made with `glTexImage` that has several levels.
- Images and double precision are offered on chips that call themselves V3D 7.1.10. On 7.1.7 the driver leaves out both and what belongs to them, 13 extensions in all. `./use.sh clinfo` shows the number. We have not run it on a 7.1.7.
- Two rare uses of pointers in a kernel give wrong values. Official Mesa has the same fault. The first: a pointer to a struct is cast to a pointer to its first member, that member is an array of length 1, and the kernel steps with this pointer. `&s->member` is right, and so is a pointer to the number itself (`uint *`). The second: a private or local vector is read through a pointer to a vector of smaller numbers, for example `uint3` as `uchar8`. `as_uchar8(v.xy)` is right.

## Source and licences

`source/` has the driver's source, our changes to Mesa, and `BUILD.md`. `AUTHORS.md` says whose work it is based on. Our changes are under the MIT licence; `LICENSE` says exactly what it covers and lists the parts of others, with their texts in `licenses/`. `SHA256SUMS` lists every file.
