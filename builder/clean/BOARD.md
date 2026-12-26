# Build the custom Pi 5 and Intel Mac images

Select `pi5-command` or `intel-command` in [Clean OS images](../../.github/workflows/images.yml).
Each job starts from a public commit with no Git credentials and an empty download cache.
The native runner builds Linux from upstream Git, then uses an Omarchy ARM64 or
Arch x86-64 multilib environment for the SteamOS disk. Third-party OS, client
and firmware files come from pinned public downloads. The jobs retain build
logs and checksums. They do not redistribute the disks.

| Workflow target | Linux | Mesa 27 development trees |
| --- | --- | --- |
| `pi5-command` | 7.4.0-rc6-command-pi5-r28-public, 4 KiB pages | `pi5-gallium` for V3D, EGL and GBM, `pi5-v3dv` for Vulkan |
| `intel-command` | 7.4.0-rc7-command-hsw14-public | `intel-joint-v` for Crocus, HasVK, EGL and GBM on x86-64 and i686 |

These are development images for evaluation on spare media. Retain the previous
boot medium and a verified backup. A VM cannot validate display, cooling,
wireless, controller, audio or GPU behavior on either board.

## Reproduce locally

Follow [Prepare a builder](README.md#prepare-a-builder) through **Compile the builder**
in a fresh native Linux environment. Start with at least 80 GiB of free space
if keeping the Linux work tree. Install Git, bc, flex, bison, kmod, zstd,
OpenSSL, libelf and ncurses including their development files. On Arch, use
`sudo pacman -S --needed bc bison flex git kmod zstd openssl libelf ncurses`.
Run from the public repository root as an ordinary user. Use the same shell
and variables as the builder instructions.

```bash
set -euo pipefail
cc -std=c11 -O2 -Wall -Wextra -Werror builder/drivers/command_io_test.c -o "$work/math-test"
"$work/math-test"
g++ -std=c++20 -Wall -Wextra -Werror builder/drivers/linux.cpp -o "$work/kernel"
"$work/kernel" "$target" "$work/native"
export COMMAND_KERNEL_PACKAGE="$work/native/package"
(cd "$COMMAND_KERNEL_PACKAGE" && sha256sum -c SHA256SUMS)
"$work/command-build" plan "$target"
"$work/command-build" fetch "$target" "$work/cache"
"$work/command-build" verify "$target" "$work/cache"
sudo env -i HOME=/root LC_ALL=C.UTF-8 PATH="$work/tools/bin:$build_path" \
  COMMAND_KERNEL_PACKAGE="$COMMAND_KERNEL_PACKAGE" \
  "$work/command-build" build "$target" "$work/cache" "$work/output"
sudo sh -ec 'cd "$1" && sha256sum -c command.img.sha256 command-modes.sha256' sh "$work/output"
```

Keep the package and workspace under your control. The inventory detects
corruption during assembly. It cannot authenticate a package from someone
else. Keep the variable set for every command, including the clean root
environment. An unset variable selects the generic build. This profile
rejects prebuilt Command Mesa archives.

## What the build verifies

* [Linux](../drivers/linux.cpp) checks the complete Git tree after patching.
  The Pi build then enables the [C board helpers](../drivers/command_io.c).
  The Intel build enables NTsync, Bluetooth RFCOMM, inet tables, CPU bandwidth
  and controller support. Both resolve the public configuration with an empty
  initramfs source and check required built-ins before compiling.
* The Pi boot partition uses the new compressed image and both Pi 5 device
  trees. The Intel EFI partition uses the new bzImage and an initramfs made
  with the matching module tree. The image builder checks installed modules,
  version strings and the contents of the boot partition.
* [Mesa replay](../drivers/README.md) checks each source series and reverses
  it to its starting tree. After verification, the build selects Mesa's own
  Expat compatibility wrappers in each exported tree. SteamOS lacks the
  64-bit location symbols introduced in Expat 2.9. The wrappers call the
  existing API and widen its result. Only the selected trees supply runtime graphics.
  The loader probe checks symbol ownership under the ordinary desktop UID.
  The board build compares graphics hashes on a read-only remount.
* Look under `/usr/share/doc/command-os-pi5` or `/usr/share/doc/command-os-intel`
  in the disk for kernel source, configuration, package and graphics records.
  Check `graphics.sha256` from the image root. Kernel package hashes are relative
  to the builder's package directory. Filesystem UUIDs, signing keys generated
  during compilation and timestamps can vary.

The exported Rusticl trees and optional OpenCL loader remain separate.
Experimental Intel BS, BW and wait changes, the D0-only AXI device tree
fragment and synthetic DRM test devices are excluded from the runtime selection.

## Optional isolated graphics review

Set `COMMAND_REVIEW_GRAPHICS=1` in the clean build environment to save
`output/graphics-review` alongside the disk. It contains only selected Mesa
libraries, relative library aliases, EGL and Vulkan manifests, notices and
checksums. Run `sha256sum -c SHA256SUMS` there before testing. The DRI
loader and Gallium library must stay together. Keep the host configuration
unchanged. A temporary test environment needs the intended graphics prefix
at `/opt/command-os/graphics` and its own loader selection.

In Actions, leave `review_certificate` blank for normal builds. A reviewer
can supply a base64-encoded **public** PEM certificate for a single run.
After the VM checks pass the job records the commit, run, target and disk
hash, then encrypts the review archive to that certificate using OpenSSL CMS.
Only the encrypted archive is uploaded, with one-day retention. Use an
anonymous, disposable certificate. Keep its private key off GitHub. Neither
the certificate nor the key is needed for disk assembly.
