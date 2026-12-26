# Public build verification

The [image workflow](../../.github/workflows/images.yml) fetches an exact
public revision with Git credentials disabled. It uses Git-tracked files
and public downloads in a disposable native Linux VM. Neither the source
checkout nor the initial download cache contains a private graphics package.
Linux runs the builder. SteamOS, KDE Plasma, Omarchy and Gamescope come
from the image recipe.

## Custom kernels and graphics

The final [board builds](BOARD.md) passed native disk assembly and virtual
boot checks. Each used a fresh checkout and rebuilt Linux and the runtime
graphics libraries. The two revisions differ only in the Pi VM test.

| Native environment | Run | Disk SHA-256 |
| --- | --- | --- |
| ARM64 Omarchy, r28 and custom V3D/V3DV | [fa6c456](https://github.com/adamdmcbride/Command-OS/actions/runs/51908059040) | `e38721821bd73df687107ccc2122592a4f9d29d449c797772bd6a0d5595f93ec` |
| Arch x86-64 multilib, HSW14 and Joint V | [8cca69e](https://github.com/adamdmcbride/Command-OS/actions/runs/51907573925) | `9225ba4514bf9fded1ed3dba3e2a2b334e9951b354083b55ce4473aa4c40d918` |

The [Pi VM](pi-boot.cpp) extracted the kernel from the finished FAT partition
and used a temporary test initramfs. It booted the matching r28 module tree
and the SteamOS root from a snapshot, checked the firmware and Omarchy
mounts, and inspected the KDE, Omarchy and switch units. Both Gaming Mode
instances were loaded and inactive, assigned tty2 and configured to return
to the desktop on success and failure. The Intel VM passed the three-boot
UEFI recovery test again. The original disk and both saves matched.

The Intel review package from that run also passed an isolated physical
test on Iris 5100 under the existing HSW14 kernel. Both 32-bit and 64-bit
HasVK transfers matched 4,096 words. Both GBM/EGL OpenGL ES 3.2 probes
matched 115,200 pixels. A 64-bit X11 client under nested Wayland Gamescope
matched 115,200 pixels before swap and completed both swaps. This checks
client buffers only. The test did not capture the final display or replace
installed drivers. Neither full image has a verified physical boot here.

### Earlier attempts

Both [board images](BOARD.md) reached final disk verification from public
commit [b0228ab](https://github.com/adamdmcbride/Command-OS/commit/b0228ab0db68a791ac7a6d4ed67da70b7c91da0e).
The first attempts had linked to an Expat API missing from SteamOS. This
build used Mesa's older API wrappers and checked the resulting libraries
under the desktop UID with the image's loaders.

| Native environment | Disk and kernel | Bytes | SHA-256 of this run's disk |
| --- | --- | ---: | --- |
| Omarchy ARM64 | [Pi r28 assembly](https://github.com/adamdmcbride/Command-OS/actions/runs/51903308643) | 21,747,466,240 | `1225699a231a86b6b4f597562643c4e70fbc356489f13176233f5dd922b81ebf` |
| Arch Linux x86-64 multilib | [Intel HSW14 assembly and recovery](https://github.com/adamdmcbride/Command-OS/actions/runs/51903005570) | 21,748,514,816 | `b7c19c34830db1926801b670b01dd124d57350f26ddf70a84e43339fbb64550f` |

The Pi loaded V3D and V3DV. The subsequent virtual boot selected the disk's
own r28 kernel and reached the SteamOS root. That run failed because the
service check did not report the expected Steam Gaming Mode unit marker.
The successful repeat explicitly ordered the firmware mount, gave the
emulated services more time and flushed each unit result immediately.
The Intel build loaded Crocus, HasVK and the Gamescope layer at both widths.
Three UEFI VM boots verified that the previous root returned and both saves
survived. Neither result qualifies the physical desktop or GPU.

## SteamOS 3.9.10 on Intel and Frame 0.5.11 on Pi

Both native builds used [ec620ba](https://github.com/adamdmcbride/Command-OS/commit/ec620baa11b50ec482390c74ed6a87e52ef9f151).
Each started from an empty cache, compiled Mesa 26.3.2 and verified the
disk and Command Modes checksums. The Intel job failed in a separate test
after assembly, before the first virtual boot. The host test tried to
create an empty directory name when preparing the VM. The corrected
[recovery test](INTEL-VM.md) on [55b73bb](https://github.com/adamdmcbride/Command-OS/commit/55b73bb748678a938d7f082646957ae5ee6b8234)
used absolute paths and writable scratch copies. Only the test harness
changed. The repeat Intel image build and all three virtual boots passed.

| Environment | Build log | Bytes | SHA-256 of this run's disk |
| --- | --- | ---: | --- |
| Omarchy ARM64 | [Pi 5](https://github.com/adamdmcbride/Command-OS/actions/runs/51889767925) | 21,747,466,240 | `e233f67f18eb90f2c9b8372a6be75d99f31c94403b978f9dfc9c89c78d175c4f` |
| Arch Linux x86-64 with multilib | [Intel assembly](https://github.com/adamdmcbride/Command-OS/actions/runs/51889765463) | 21,748,514,816 | `fc57baab7fec39851f37f99a0657762f5c42256c91e80f1497b1da207c14eea2` |
| Arch Linux x86-64 with multilib | [Intel rebuild and recovery](https://github.com/adamdmcbride/Command-OS/actions/runs/51892445890) | 21,748,514,816 | `73239c5034eb8dea4a4f3ee32f3f16ecefdec215737926cd88b15e533034f1cb` |

The Pi run loaded V3D and V3DV, checked the ARM64 launcher and verified seven
kernel modules. The Intel image includes Omarchy 4.6.3 and ten checked modules
for `7.2.15-valve-stable3.9-3-1-neptune-72-g113d0e79f3b2`. The Intel run
staged 42 desktop files and loaded Crocus, HasVK and the Gamescope Vulkan
layer through the 32-bit and 64-bit loaders.

## Earlier native Arch builds

Both jobs built the complete disk from [the same public commit](https://github.com/adamdmcbride/Command-OS/commit/d5e1894627400bd01937f498f7783387aaac649e).
Choose `pi5-arch` or `intel-arch` in the workflow to repeat these builds.
Each ran the layout and input rejection tests without privileges, compiled
Mesa 26.3.2 and checked the resulting image.

| Native build environment | Build log | Bytes | SHA-256 of this run's disk |
| --- | --- | ---: | --- |
| Omarchy ARM64 | [Pi 5](https://github.com/adamdmcbride/Command-OS/actions/runs/51211365540) | 21,747,466,240 | `8976444db3cef443720cb83fcbb045dc2ac288b31173ad72430ce82554ad6483` |
| Arch Linux x86-64 with multilib | [Intel](https://github.com/adamdmcbride/Command-OS/actions/runs/51211386478) | 21,748,514,816 | `fc76d3eb4aab249890700b18582e1889b7b44d4a9af5447f18722780c2034ff9` |

* Pi 5 verified seven modules for `6.18.65+rpt-rpi-v8`, six ARM64 graphics
  entry points including V3D and V3DV, and the Steam launcher helper.
* Intel verified ten modules for `7.2.15-valve1-nofrl-1-neptune-72-g904927b2f2ed`
  and loaded Crocus, HasVK and the Gamescope Vulkan layer on both ABIs.

## Additional disk builds with Debian 13 toolchains

| Native runner | Public build | Bytes | SHA-256 of this run's disk |
| --- | --- | ---: | --- |
| ARM64 | [Pi 5 fbf22de](https://github.com/adamdmcbride/Command-OS/actions/runs/51207884961) | 21,747,466,240 | `4c817874726cddf21e8d861fde2717faa422a24a551fd007a7b320c5c2967d91` |
| x86-64 | [Intel 0734178](https://github.com/adamdmcbride/Command-OS/actions/runs/51205953762) | 21,748,514,816 | `944e43df5dc807e38a8df670cf230331e21ec194c5d204fb5f4cafbbd5ca662d` |

The older Wayland scanner on the Debian Intel builder warned about the
new `frozen` protocol attribute. Generation and both driver builds completed.

Each of the four jobs checked the embedded Omarchy capsule, remounted the image
read-only, verified Command Modes, checked the partition table and
recomputed the disk and Modes checksums. Disk identifiers and timestamps
can vary between runs. The digests identify individual build outputs.
The workflow retains logs and deletes the VM without publishing disk images.

## Custom driver verification

The [C++ driver checks on 712e509](https://github.com/adamdmcbride/Command-OS/actions/runs/51888970898)
verified 23 Pi and 26 Intel kernel paths in both directions and reconstructed
ten Mesa source variants. The [BW tests](../../components/intel/mesa/iris-bw)
exercise reusable EGL sync, pipeline feedback and cleanup at all 32 injected
failure positions. These tests run on the CPU. The image builds above
retain their standard Mesa selection.

The [independent driver job for d5e1894](https://github.com/adamdmcbride/Command-OS/actions/runs/51212355880)
verified the Pi r28 and Intel HSW13/HSW14 driver changes, reconstructed nine
development Mesa source trees, checked the separate Iris88 export and
verified ten versioned symbols in the optional OpenCL loader. The
[source replay guide](../drivers/README.md) describes the inputs and outputs.

These checks cover image assembly and source integrity. They do not
establish that an image booted on physical hardware, that the development
drivers were selected, or that Steam login, Gaming Mode and controllers
worked in a live session.
