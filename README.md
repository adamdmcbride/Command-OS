# Command OS

Command OS builds Linux disk images for Raspberry Pi 5 and the Intel MacBook Pro 11,1. It combines a SteamOS base with KDE Plasma, Omarchy and a Gamescope gaming session. Command Modes lets you choose a desktop or launch Steam.

**Development status** · Both [custom disk builds](builder/clean/BUILDS.md) passed on native ARM64 and x86-64 Linux runners from anonymous checkouts. QEMU booted the Pi r28 kernel and checked the desktop and Gaming Mode services. [Intel UEFI fallback](builder/clean/INTEL-VM.md) preserved both test saves. The Intel graphics package passed isolated physical checks on Iris 5100. Physical boots of the complete images still need verification. Use disposable media and keep a recovery copy of your existing system.

## Build an image

Start with the [clean checkout guide](builder/clean/README.md). It covers the native Linux toolchain, public downloads, checksum verification and image assembly. Use a disposable builder with at least 64 GiB free. The build produces a regular disk image.

| Target | Architecture | Base and graphics |
| --- | --- | --- |
| `pi5` | ARM64 | SteamOS Frame 0.5.11, Raspberry Pi kernel, V3D, VC4 and V3DV |
| `intel` | x86-64 | SteamOS 3.9.10, Omarchy 4.6.3, Valve Neptune kernel, Crocus and HasVK for both 64-bit and 32-bit applications |

The default path compiles Mesa 26.3.2 from source. No personal disk image, SSH credentials or private driver package is required. Steam account setup is separate.

For the custom builds, select [`pi5-command` or `intel-command`](builder/clean/BOARD.md). These compile the Command Linux kernel, matching modules and Mesa 27 development drivers from the public source series. The Pi image pairs r28 with V3D and V3DV. The Intel image pairs HSW14 with Joint V for both Steam client architectures.

## Drivers for the Raspberry Pi 5

We are working on faster and more complete Vulkan, OpenGL and OpenCL drivers for the Raspberry Pi 5. They are Mesa's drivers with our changes and those of many others. They are unofficial and not conformance tested.

**[Download](https://github.com/adamdmcbride/Command-OS/releases/tag/pi5-drivers-1.0)** · [Read this first](components/mesa/pi5/release/README.md) · [Vulkan](components/mesa/pi5/release/vulkan) · [OpenGL](components/mesa/pi5/release/opengl) · [OpenCL](components/mesa/pi5/release/opencl) · [Whose work is in here](LICENSES.md) · [Share something with us](CONTRIBUTING.md)

## Explore the source

See [Rebuild Command driver sources](builder/drivers/README.md) for the separate Pi and Intel Mesa development trees.

* [Image builder and pinned downloads](builder/clean/inputs.hpp)
* [Command Modes](components/gaming/modes), [desktop switching](components/gaming/pi5/sessions/switch) and [Gaming Mode](components/gaming/pi5/gamescope)
* [Runtime profiles](components/gaming/runtime/README.md) and [Proton, FEX and DXVK tests](components/gaming/pi5/compat/games/README.md)
* [Pi graphics](components/mesa/pi5), [Intel graphics](components/intel/mesa) and [kernel patches](components/pi5/kernel)
* [Pi image boot and recovery tests](builder/clean/VM.md), [Intel UEFI rehearsal](builder/clean/INTEL-VM.md) and [desktop tests](tests/JOURNEY.md)

## Scope and attribution

This source snapshot includes the generic image builder, desktop and gaming components, tests and selected driver research. Experiment notes describe specific development machines and may reference historical builds or measurements outside the checkout. Use the clean checkout guide to build the OS.

This is an independent project. Upstream software, patches and assets retain their respective licenses. See the [Mesa notices](components/mesa/notices), [Gamescope dependency notices](components/performance/graphics/gamescope/notices) and [Omarchy license](components/omarchy/sources/Omarchy-LICENSE). Downloaded OS images, game files and Steam client binaries are excluded.
