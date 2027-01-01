# OpenCL driver for the Raspberry Pi 5, version 1.0

**New and optional.** This is our first OpenCL package: Mesa's OpenCL front end, carried over to C++, on Mesa's V3D driver, both with our changes. `AUTHORS.md` names the authors it is based on. It is unofficial: not from Raspberry Pi, not from the Mesa project.

## What it adds

Raspberry Pi OS has OpenCL for this chip only in an extra package (Mesa 26.2.8), where it has to be switched on by hand.

| | Raspberry Pi OS (Mesa 26.2.8), switched on | This driver |
|---|---|---|
| OpenCL | 3.0 | 3.1 |
| Extensions | 17 | 62 |
| Optional parts of OpenCL C 3.0 | 2 of 17 | 16 of 17 |

Both numbers of extensions count `cl_khr_icd`. The table shows what the drivers report. That is not proof that all of it works.

## Which systems

- **Made for Raspberry Pi OS 13 (trixie), 64 bit, on a Raspberry Pi 5.** Debian 13 or newer on a Pi 5 should work the same way. We have run this version on neither: the tests on the chip below ran on Command OS.
- 230 MB of disk space.
- It stands beside an OpenCL driver that is installed already and replaces nothing. It can also be used for one program without installing.

## Tests

**This driver is not certified, and we do not claim that it conforms to OpenCL.**

On a Raspberry Pi 5 with Command OS (kernel 7.4.0-rc6, 2.8 GHz), on 30 December 2026: 110 small tests, all right. They compare every result with the processor: numbers, loops, local memory, barriers, atomics, images, packed structs, generic pointers, printf, semaphores and imported memory. Six tests of semaphores ran 50 times more alone and 50 times beside two busy programs, all right. The graphics chip was never reset and reported no wrong memory access. With 17 faults planted into the expected results the tests found every one. Not run on Raspberry Pi OS yet. Four kernels with barriers inside a branch, inside a loop, or in small or odd groups are compiled there but were not run on the chip.

Without the graphics chip:

- In Debian 13, with the same source on the processor: 185 runs of small kernels, from OpenCL C and from SPIR-V, were right. 2 with a linear filter differ from the expected values, and also with Mesa's own OpenCL driver on the processor. 2 write to unaligned places in local memory, which the driver for the processor cannot do; with the Pi's own way of splitting such accesses put in front of it they are right. 13 more use functions that the driver does not offer there. With faults planted into the 185, the tests found every one.
- The translator from OpenCL C gives the same result, byte for byte, as Mesa's own in 1,771 checks.
- The part in C++: 36,916 checks, all right, also with the tools that look for memory faults (address and undefined behaviour).
- `install.sh`: put in and taken out again in an empty folder, and stopped in the middle at 36 places. The folder was as before each time.

Not run with this driver: the Khronos conformance tests, sharing with OpenGL and EGL on the graphics chip, and speed against other drivers. For the same reason we give no numbers for speed.

`README.md` has the known limits.
