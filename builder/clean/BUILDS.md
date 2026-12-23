# Public build verification

The [image workflow](../../.github/workflows/images.yml) fetches an exact
public revision with Git credentials disabled. It uses Git-tracked files
and public downloads in a disposable native Linux VM. Neither the source
checkout nor the initial download cache contains a private graphics package.
Linux runs the builder. SteamOS, KDE Plasma, Omarchy and Gamescope come
from the image recipe.

## Native Arch builds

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

The [independent driver job for d5e1894](https://github.com/adamdmcbride/Command-OS/actions/runs/51212355880)
verified the Pi r28 and Intel HSW13/HSW14 driver changes, reconstructed nine
development Mesa source trees, checked the separate Iris88 export and
verified ten versioned symbols in the optional OpenCL loader. The
[source replay guide](../drivers/README.md) describes the inputs and outputs.

These checks cover image assembly and source integrity. They do not
establish that an image booted on physical hardware, that the development
drivers were selected, or that Steam login, Gaming Mode and controllers
worked in a live session.
