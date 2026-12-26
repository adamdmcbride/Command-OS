# Standalone Command OS builds

Use a fresh checkout and a disposable Linux build environment on the
matching CPU. Choose `pi5` on a 64-bit Pi 5 or `intel` on a Linux
MacBookPro11,1. The output is a regular disk image. Nothing here installs a
boot entry or writes an existing disk. Keep the build and output on a separate
Linux filesystem with loop, ext4, Btrfs, ISO9660, SquashFS and mount namespace
support. Budget at least 64 GiB free including downloads, development packages
and temporary files. The assembler checks for 32 GiB of free workspace after
downloads. Use a trusted checkout and keep its cache and build directories
private to the builder.

For the r28 and HSW14 kernels and custom graphics, follow the
[board build instructions](BOARD.md) after compiling the builder below.

The generic builds use Valve's public binary OS, firmware and
Steam client, publicly downloadable Omarchy, and [pinned sources](inputs.hpp).
Intel pairs [SteamOS 3.9.10 build 20261217.1](https://holo-images.steamos.cloud/steamdeck/20261217.1/steamdeck-20261217.1-3.9.10.manifest.json)
with [Omarchy 4.6.3 for x86-64](https://github.com/omacom/omarchy/releases/tag/v4.6.3).
Use a fresh cache for a new release. The Intel builder checks the update bundle,
chunk index, reconstructed root, ISO and embedded Omarchy filesystem separately.
The root hash also matches the 5 GiB rootfs-A partition of Valve's full disk image.
If Mesa's archive is unreachable, the builder tries Buildroot and Alpine
in order. All three sources must match the same SHA-256. A checksum failure
stops the build and leaves the partial download for inspection.
The Pi uses the Pi OS 6.18.65 4 KiB kernel and the Mac uses Valve Neptune 7.2.
Both support an optional [graphics package](COMMAND-MESA.md). Without a
package the public workflow builds Mesa 26.3.2 locally. Both paths configure
system graphics for new processes. The generic kernels differ from the r28 and
HSW14 kernel and driver packs. They exclude personal Steam data, SSH keys,
Wi-Fi credentials, device backups, proprietary games and Studio. Steam
provisioning and sign-in are separate first-run operations. Do not redistribute
third-party content without permission.

The Intel image includes Crocus and HasVK for x86-64 and i686 with shared driver manifests.
The two SteamOS loaders check six Mesa entry points and one Gamescope
Vulkan layer entry point each against the matching libraries. The Pi loader
checks six entry points for ARM64. KWin, portal services and Steam can resolve
the system provider without inheriting a private library path.
The Pi starts the Omarchy session controller before Hyprland so the display
callback, Steam requests and return to the previous workspace share one socket.
Pi Gaming Mode uses a separate ARM64 Gamescope with the three
[V3D patches](../../components/gaming/pi5/gamescope) and the matching Steam
launcher helpers. The Intel build keeps its own Gamescope and Vulkan layers.

## Prepare a builder

The target system comes from the pinned SteamOS and Omarchy downloads.
Use a disposable Arch Linux or Arch Linux ARM builder with the dependencies
below. The complete Pi image has been assembled on ARM64 Omarchy and
on the alternative Debian 13 environment. The target is SteamOS in both cases.
Keep the running desktop and its system packages separate from the builder.

Run in the disposable Linux environment. The commands assume the repository
root as working directory and Bash. Keep the source path and output path free
of whitespace for the upstream build tools.

```bash
set -euo pipefail
case "$(uname -m)" in
  aarch64) target=pi5; arch=arm64
    sha=d6a98ffd44449bf55a9eebc266be100cebae9a48eab135ce5a14e2e98eca6e0f ;;
  x86_64) target=intel; arch=amd64
    sha=d4b72ef67ba5fdf30a0f406a523bda3477d1d44abc545af165fa994092e9655a ;;
  *) exit 1 ;;
esac
build_path=/usr/sbin:/usr/bin:/sbin:/bin
```

### Arch Linux, Omarchy or Arch Linux ARM

Start with a current, fully updated disposable installation. For Intel,
enable the Arch `multilib` repository in the builder. The 32-bit Mesa build
uses the [Arch lib32 metadata](https://archlinux.org/packages/multilib/x86_64/lib32-libdrm/files/).
The builder checks for libdrm, Wayland and XCB together in a single 32-bit
package directory before assembling the Intel disk.

```bash
sudo pacman -S --needed \
  base-devel cmake pkgconf rust perl python python-pip python-mako python-yaml \
  python-packaging python-ply python-jinja python-tqdm bison flex ninja curl ca-certificates gnupg \
  squashfs-tools xz zstd bzip2 rsync systemd util-linux e2fsprogs dosfstools \
  mtools kmod btrfs-progs patchelf bubblewrap patch sdl2-compat cairo libdrm \
  expat zlib libelf libglvnd wayland wayland-protocols libx11 libxcb \
  libxshmfence libxxf86vm libxext libxfixes libxrandr xcb-util-keysyms \
  vulkan-headers vulkan-icd-loader glslang spirv-tools nano
if [[ $target = intel ]]; then
  sudo pacman -S --needed \
    llvm clang spirv-llvm-translator libclc lib32-gcc-libs lib32-glibc \
    lib32-libdrm lib32-expat lib32-zlib lib32-zstd lib32-libelf lib32-libglvnd \
    lib32-wayland lib32-libx11 lib32-libxcb lib32-libxshmfence lib32-libxxf86vm \
    lib32-libxext lib32-libxfixes lib32-libxrandr lib32-systemd lib32-xcb-util-keysyms
fi
```

Continue at [Compile the builder](#compile-the-builder).

### Alternative Debian 13 environment

```bash
sudo apt-get update
sudo apt-get install -y --no-install-recommends \
  build-essential cmake pkg-config rustc perl python3 python3-venv python3-mako \
  python3-yaml python3-packaging python3-ply bison flex ninja-build \
  curl ca-certificates gpg gpgv squashfs-tools xz-utils zstd bzip2 rsync \
  systemd util-linux fdisk e2fsprogs dosfstools mtools kmod btrfs-progs patchelf bubblewrap patch \
  libsdl2-dev libcairo2-dev libdrm-dev libexpat1-dev zlib1g-dev libzstd-dev \
  libelf-dev libglvnd-dev libwayland-dev libwayland-egl-backend-dev wayland-protocols \
  libx11-xcb-dev libxcb-dri2-0-dev libxcb-dri3-dev libxcb-present-dev \
  libxcb-sync-dev libxcb-xfixes0-dev libxcb-randr0-dev libxshmfence-dev \
  libxxf86vm-dev libxext-dev libxfixes-dev libxrandr-dev libxcb-shm0-dev \
  libxcb-glx0-dev libxcb-shape0-dev libx11-dev libxcb-keysyms1-dev \
  libudev-dev libvulkan-dev glslang-tools spirv-tools
if [[ $target = intel ]]; then
  sudo dpkg --add-architecture i386
  sudo apt-get update
  compat=(libdrm-dev libexpat1-dev zlib1g-dev libzstd-dev
          libelf-dev libglvnd-dev libwayland-dev libwayland-egl-backend-dev
          libx11-xcb-dev libxcb-dri2-0-dev libxcb-dri3-dev libxcb-present-dev
          libxcb-sync-dev libxcb-xfixes0-dev libxcb-randr0-dev libxshmfence-dev
          libxxf86vm-dev libxext-dev libxfixes-dev libxrandr-dev
          libxcb-shm0-dev libxcb-glx0-dev libxcb-shape0-dev libx11-dev
          libxcb-keysyms1-dev libudev-dev)
  sudo apt-get install -y --no-install-recommends gcc-multilib g++-multilib "${compat[@]/%/:i386}"
  sudo apt-get install -y --no-install-recommends llvm-19-dev clang-19 \
    libclang-19-dev libclang-cpp19-dev libllvmspirvlib-19-dev libclc-19-dev libclc-19
  build_path=/usr/lib/llvm-19/bin:$build_path
fi
```

### Compile the builder

```bash
work=$(mktemp -d "$HOME/command-build.XXXXXXXX")
python3 -m venv --system-site-packages "$work/tools"
"$work/tools/bin/pip" install meson==1.10.2
export PATH="$work/tools/bin:$PATH"
file=desync_1.2.1_linux_$arch.tar.gz
curl -qfLSs --proto '=https' "https://github.com/folbricht/desync/releases/download/v1.2.1/$file" -o "$work/$file"
printf '%s  %s\n' "$sha" "$work/$file" | sha256sum -c -
tar -C "$work/tools/bin" -xzf "$work/$file" desync
g++ -std=c++20 -O2 -Wall -Wextra -Werror builder/clean/main.cpp -o "$work/command-build"
```

## Optional Intel Steam client

For a new Intel image with the full Steam client, run this step after
preparing the builder and before fetching the inputs. It replaces the
builder executable in the disposable workspace. The default build keeps
Valve's smaller first-stage installer. Pi builds already use Frame's
native client archive.

```bash
if command -v pacman >/dev/null; then
  sudo pacman -S --needed libzip openssl zlib
else
  sudo apt-get install -y --no-install-recommends libzip-dev libssl-dev zlib1g-dev
fi
g++ -std=c++20 -O2 -Wall -Wextra -Werror -DCOMMAND_OFFLINE_STEAM \
  builder/clean/main.cpp -o "$work/command-build" -lzip -lcrypto -lz
```

The [Valve Steam Deck stable manifest](https://client-update.steamstatic.com/steam_client_steamdeck_stable_steamrt64)
is [pinned byte for byte](steamrt64.manifest) at version 1797451042.
The optional build fetches 27 public packages totaling 770,664,246 bytes.
It verifies their SHA-256 values, computes a space and inode budget,
stages under the fresh home and refuses to replace a destination. The
two local client receipts share one pinned digest. File sizes, times,
checksums, ownership, directory permissions, modes and symlink contents
are checked before publication and again after the image root is remounted.
The builder checks that UID 1000 can execute the launcher, client and web
helper and read both receipts. No Steam account data is used.
Steam may require a network connection for sign-in and later updates.
If an upstream package disappears, rebuild with the default options or
review a fresh Valve manifest, package list and receipt digest together.

After fetching, test the client independently in a new scratch directory
as an unprivileged user. Allow 3 GiB free in the workspace. The test needs
no network or display and removes its own temporary tree on success.

```bash
g++ -std=c++20 -O2 -Wall -Wextra -Werror builder/clean/steam-test.cpp \
  -o "$work/steam-test" -lzip -lcrypto -lz
"$work/steam-test" "$work/cache/intel" "$work/steam-test-output"
```

## Fetch, verify and build

The manual [Clean OS images workflow](../../.github/workflows/images.yml)
builds on native ARM64 and x86-64 Linux runners from an anonymous Git
checkout with empty caches. Select `intel-arch` for an x86-64 Arch Linux
builder with multilib or `pi5-arch` for a temporary copy of Omarchy 4.6.1
on ARM64. The latter verifies the ISO and its root filesystem, checks
[18 public build packages](omarchy-arm.sha256) before extracting their
tools and reuses the verified ISO as an image input. It requires no
installed Omarchy system. The `both`, `pi5` and `intel` jobs use disposable
Debian 13 environments. Each runs the layout fixtures as an unprivileged
user before downloading the OS. The disk uses SteamOS and Omarchy. Only build logs and
checksums are retained. The workflow does not publish vendor images.

The wlroots 0.20.2, libdisplay-info 0.4.0 and libliftoff 0.5.0 pins use
mirrored upstream source releases and accept verified earlier encodings.
The files and executable bits match after stripping the top-level directory.
The historical cache filenames still end in `.tgz`. The builder checks SHA-256 at
download, cache verification and extraction, then lets tar detect compression.

Continue in the same shell. `plan` prints every source, chunk store and
digest. `fetch` checks the bundle before extracting its index, checks the
index before reconstructing the root, and verifies the complete root.
This reproduces previously reviewed hashes. It does not renew Valve signature
verification or require a private recovery certificate. A changed upstream
artifact is an error. Inspect a failed `.partial` download and move it out of
the cache before retrying. Never substitute personal images for vendor roots.

```bash
"$work/command-build" plan "$target"
"$work/command-build" fetch "$target" "$work/cache"
"$work/command-build" verify "$target" "$work/cache"
sudo env -i HOME=/root LC_ALL=C.UTF-8 \
  PATH="$work/tools/bin:$build_path" \
  "$work/command-build" build "$target" "$work/cache" "$work/output"
sudo sh -ec 'cd "$1" && sha256sum -c command.img.sha256 command-modes.sha256' sh "$work/output"
printf 'Image in %s/output/command.img\n' "$work"
```

Only `fetch` needs network access after prerequisites are installed.
`build` rechecks all hashes and requires a new output directory. It builds
Command Modes, command-release, command-update, the desktop and Steam helpers
and native graphics. The Pi also verifies the Arch Linux ARM Vulkan package
against the capsule's keyring. The Mac builds its own initramfs without
Valve's Deck partition override. Both use a 256 MiB FAT boot partition and
20 GiB ext4 root. The builder checks the table, compares the FAT bytes,
remounts the root read-only and verifies the desktop and Omarchy payload
before publishing the image. A child process drops supplementary groups
and switches to UID and GID 1000 in the new root. It checks access to the
launchers, graphics configuration and Omarchy mount point. The workspace
and login home stay private even when the builder uses a permissive umask.
The [kernel check](kernel.hpp) reads the selected release, checks module
names and kernel versions with the image's module index and saves the results
in `output/module-versions`. Both targets require the controller preloads.
Neptune also requires NTsync. The pinned Pi OS kernel lacks NTsync, so
the Pi image masks only Frame's single-purpose `ntsync.conf`. Recheck
that mask before switching to a kernel that supports NTsync.
Filesystem UUIDs and timestamps can differ.
The first boot asks for a local password, then starts a local graphical seat.
Use only on a machine whose physical console you trust.

## Compact workspace

When the public cache lives on a separate volume, the output and compiler
scratch files can share a smaller Btrfs filesystem. Use an existing dedicated
mount with `compress-force=zstd:3`. Check the active options and free space
before running the following commands. Substitute its actual mount point.

```bash
volume=/mnt/command-build
findmnt -T "$volume" -o TARGET,FSTYPE,OPTIONS
df -h "$volume"
sudo env -i HOME=/root LC_ALL=C.UTF-8 \
  PATH="$work/tools/bin:$build_path" \
  "$work/command-build" build-compact "$target" "$work/cache" "$volume/output"
sudo sh -ec 'cd "$1" && sha256sum -c command.img.sha256 command-modes.sha256' sh "$volume/output"
```

Compact mode requires 15 GiB available before assembly. It checks space again
before compiling Mesa and before embedding Omarchy. It mounts the verified
capsule read-only during setup, removes generated intermediates and installs
the full capsule before remounting the finished root for verification.
The disk layout, checksums and runtime checks are the same as for `build`.
Allow more space for Intel's two Mesa builds and optional Steam packages.
The minimum is an admission check. It cannot predict compression on your
filesystem. Keep enough room for the full logical disk size when copying
`command.img` to an uncompressed volume.

## Pi Gaming Mode from public sources

The Pi download plan includes Anatase Gamescope, eight dependencies and
Valve Steam Runtime Tools 0.20261208.0. The builder uses the compiler in
the verified read-only SteamOS Frame root. Meson downloads are disabled.
Bubblewrap runs the compiler as UID 1000 with isolated networking, processes
and temporary files. Only the extracted build tree is writable on disk.
The builder checks the three patches in order and the resulting source hashes.

The new image selects `/usr/local/lib/command-os/gamescope` in
`switch.env`. It leaves `/usr/bin/gamescope` intact and needs no local
launcher bundle from an existing home. The read-only check verifies the
patched binary, 12 Lua files, three Valve helpers, the service link and
the stock binary. It runs an echo through the launcher service and client
on a private bus. Keep `output/gamescope.sha256` with the image.

After fetching the Pi inputs, run this smaller check in a disposable ARM64
builder with OverlayFS support. It uses the same source builds and tests a
damaged script on a scratch overlay. It requires no GPU or Steam account.

```bash
g++ -std=c++20 -O2 -Wall -Wextra -Werror builder/clean/gamescope-test.cpp -o "$work/gamescope-test"
sudo "$work/gamescope-test" "$work/cache/pi5/root.img" "$work/cache/pi5" "$work/gamescope-trial"
```

The [physical check](../../components/gaming/physical/STEAM-DESKTOP.md#pi-nested-gamescope-on-boardup3)
covers a nested window. A boot of the completed generic disk and a dedicated
DRM session require separate testing.

## Launcher updates and rollback

The builder runs [command-update](../../components/gaming/updates/README.md)
as UID 1000 inside the image to stage and activate the `factory` release.
The same updater rechecks the selection after the read-only remount.
Keep `output/command-modes.sha256` with the matching image record. Its first
field is the launcher digest. Use the independently retained digest to run
`command-update status factory "$digest"` on the initial desktop or
`command-update rollback factory "$digest"` after the first launcher update.
The latter works only when the factory release is the immediate predecessor.
This changes the launcher only. Existing homes and boot files are outside
the clean builder's scope.

To exercise the launcher update without assembling a disk, first fetch the
vendor root and build the native session tests below. Run the following in
the disposable builder with a private Linux filesystem supporting OverlayFS.
The test checks the vendor root digest, mounts it read-only in a private
namespace, and writes to a new scratch overlay with networking disabled.

```bash
g++ -std=c++20 -O2 -Wall -Wextra -Werror builder/clean/modes-test.cpp -o "$work/modes-test"
sudo "$work/modes-test" "$work/cache/$target/root.img" "$work/session-tests" "$work/modes-trial"
```

The test deliberately damages a trial payload. Expect a launcher digest
mismatch followed by a successful rollback. It checks the original selector,
launcher digest and a user file. It never executes the damaged payload.

## Checks that do not require a boot

Run as a regular user. These tests create sparse temporary files. They use no
network, credentials or private downloads.

```bash
g++ -std=c++20 -Wall -Wextra -Werror builder/clean/test.cpp -o "$work/test"
"$work/test" "$work/layout-test"
bash components/gaming/pi5/sessions/switch/tests/run-tests.sh
python3 -B components/gaming/test-session.py components/gaming/overlay/usr/local/bin/command-os-session
cmake -S components/gaming/modes -B "$work/session-tests" -DCOMMAND_SESSION_TOOLS=ON
cmake --build "$work/session-tests" --parallel 2
ctest --test-dir "$work/session-tests" --output-on-failure
for src in components/release/main.rs components/gaming/updates/main.rs; do
  rustc --edition 2021 --test "$src" -o "$work/test-rust"
  "$work/test-rust"
done
```

The disk test uses fixture boot files. It checks the standard and compact
space requirements, required mount options, both partition tables,
FAT readback, kernel command lines, ext4 UUID selection and rejection of
missing, altered and symlinked inputs. Both targets include the [game profile
helper and Vulkan checker](../../components/gaming/runtime/README.md). The
session tests use a simulated Vulkan driver and a stand-in Proton launcher.
They need no Steam account or compatibility tool. This does not establish physical boot,
Steam sign-in, controller operation, GPU acceleration or desktop recovery.
See [physical results](../../components/gaming/physical/STEAM-DESKTOP.md)
for the separate installed systems.

For the finished Pi image, follow the [QEMU boot check](VM.md). It uses a
Debian test kernel, the actual disk contents and a disposable snapshot.
The [Intel UEFI and NVMe rehearsal](INTEL-VM.md) tests the generated
initramfs and one-attempt boot fallback on two minimal test roots using
the public SteamOS kernel. The test checks saves created on both boots
against the recovered user's files on a third volume.

## Verification on 21 December 2026

Inside a read-only Omarchy 4.6.1 ARM64 root with networking disabled,
GCC 16.1.1 compiled the builder, both plans ran and the disk fixtures
passed. The test added mtools from the matching Arch Linux ARM repository.
Five C++ Modes tests passed, and the static Steam checker compiled.
Package names were checked against the two Omarchy repository indexes.
The three Intel multilib packages matched their pinned package hashes
and provided `libdrm.pc`, `wayland-client.pc` and `xcb.pc` under
`/usr/lib32/pkgconfig`. The fixtures reject native-only metadata and
partial trees split across the two supported layouts. Full assembly on
x86-64 Arch still needs verification.

### Complete Pi build on Omarchy

The read-only Git archive of `66824daad4374b293a66412b3478f7c6bece0cdb`
built the full 21,747,466,240-byte disk without a network adapter or
personal build files. The ARM64 VM used hardware virtualization on an
Apple M3, the pinned Omarchy 4.6.1 ARM64 filesystem with a temporary
overlay, Arch Linux ARM packages, GCC 16.1.1, Rust 1.100.1, Python 3.14.10
and Meson 1.10.2. The Debian cloud kernel supplied virtual hardware support
only. The image contains the Pi kernel `6.18.65+rpt-rpi-v8`.

`command-build build-compact pi5 /inputs /work/pi1` used a read-only
mirror of the public inputs and 23 GiB of Btrfs workspace with
`compress-force=zstd:3`. About 13 GiB was in use after assembly.
The exported disk and Modes passed their checksums. The layout tests,
66 switch cases, session simulator and ten release checks passed.
The initial root test run failed the updater's user check. UID 1000
passed all nine configured CTest groups. A fresh Omarchy VM with nano
installed before CMake configuration passed all ten groups including
editor continuity. A [separate compatibility run](../../components/gaming/pi5/compat/games/README.md#december-21-omarchy-arm64)
used the disk's own launcher and profile helper with public ARM64 Proton.

| Omarchy build output | SHA-256 |
| --- | --- |
| Generic disk | `cb64bbf04e71960b40fcac8109df5a2c2a7f9aabb749ab495a6eba21bc28fe40` |
| Command Modes | `23f8cccce7eaaa0e10b725b86e2d69a357b745d0de49486f4b8390c393f24fb4` |
| V3DV | `a4789fec587672f373b4408b8669a1ca498dcb3f40a2e81b929037177b2f2584` |
| Patched Gamescope | `fdddc14053688797a17a84edcae8dd0ddb5bfcc9412f9b21a103ffafe1d6e725` |

The [VM check](VM.md) passed all nine systemd unit checks on the initial
boot and after manually selecting the previous image. A masked Back
service failed the check. A separate boot with a damaged init failed before
systemd started. The read-only home volume stayed identical across both
failure tests. Recovery preserved the desktop user's random save and
passed the offline ext4 check. No Pi firmware, display or controller was
involved.

### Earlier Debian builder and subsequent checks

The generic Pi image completed on an ARM64 Debian 13 builder with an empty
home, a read-only source tree and no network during assembly. The public
cache was mounted read-only. The test used a 16 GiB Btrfs workspace with
`compress-force=zstd:3` and finished with 2.6 GiB available. The resulting
21,747,466,240-byte disk and Command Modes passed independent checksum checks.
All five read-only ext4 checks passed, seven service definitions verified
and no local account marker, host keys, personal SSH files, saved Steam
login or NetworkManager connections were found. A second isolated run as
UID 1000 passed 66 switch cases, the session simulator, 10 CTest groups,
10 release checks and 14 updater checks. Layout tests passed on ARM64
and under x86-64 emulation.

QEMU booted this disk's userspace using Debian's 6.12.122 cloud kernel.
The firmware partition and both Omarchy mounts were active. The firewall
reported running. First-user setup was waiting, and the two Gaming Mode
instances were loaded and inactive. Poweroff interrupted setup and retried
the old root unmount after its child mounts. No password was entered.
The [VM test](VM.md) covers neither Pi firmware boot nor a graphical login.
Two separate recovery trials then booted the same disk, rejected a
damaged systemd in a disposable layer and booted the previous disk again.
Each recovered the same random user save and passed the offline ext4 check.
The VM operator selected the previous disk explicitly.

Subsequent KDE changes are outside the disk hash below. New images use
the Plasma application menu, rebuild the cache with a bounded timeout and
fill missing Foreground Booster metadata for the desktop user. Existing
menu links and local desktop entries take precedence. Against read-only
SteamOS roots, kbuildsycoca6 rebuilt both caches. Its menu test listed
Steam, Dolphin and Konsole on both, plus Foreground Booster under System
on Intel. Intel ran under x86-64 emulation. The C++ image layout checks
also passed inside ARM64 Omarchy using the supplemental mtools package.

| Debian build output for Pi | SHA-256 |
| --- | --- |
| Generic disk | `c881779506455216a65c7c3ad27581b34e08a647c5ccfe8b5ec681019e115d8e` |
| Command Modes | `709a995bd63cc1b1f47af68248d46b4cdad1da70d7ae0701bc4e01cf68937012` |
| V3DV | `b21ead096b83ff0ad237f0ac016af3455419508a0a72a8a563c178614f99cb8c` |
| Patched Gamescope | `fdddc14053688797a17a84edcae8dd0ddb5bfcc9412f9b21a103ffafe1d6e725` |

All 18 direct download checks returned HTTP 200. With an empty home, desync
retrieved 512 KiB at the start, middle and end of each SteamOS root from the
public chunk stores. All six samples matched the corresponding pinned roots.
The full builds can reuse those verified public inputs. This check did not
download every chunk again. Debian 13 resolved the Intel amd64 and i386
build packages together against an empty package database.

The ARM64 test passed against the pinned Frame root, including an empty
`/dev` during staging. A separate x86-64 QEMU machine booted the EFI and
Neptune test image with SteamOS utilities and ran the same update and
rollback sequence in a minimal root. Both restored the previous selection
after refusing damaged launcher bytes. Neither test booted a full desktop.

The optional Intel client expanded 13,819 entries on Linux with networking
disabled. Both ARM64 and emulated x86-64 builds verified the same two
receipts. The x86-64 test refused same-length corruption, extra files,
an existing destination, a wrong owner and a read-only directory. It
also checked that the ZIP reader restored the build timezone on both
success and failure. The UID 1000 check passed in both SteamOS overlays.
It rejected a non-executable Intel web helper and an unreadable receipt.
The two unmodified SteamOS launcher scripts
selected the staged location in a disposable home. A stand-in for
`steam.sh` received both `-gamepadui` and the desktop URI on separate runs.
Nine video symlinks in the pinned ZIPs lack a matching target in the fresh
tree. They retain the upstream values. Media playback, a visible offline
login screen and a complete image boot remain untested.

The launcher at `f157883d8a1` passed all ten ARM64 CTest groups and four
simulated KDE and Omarchy sessions. The x86-64 SDL smoke test under QEMU
passed 158 checks. The virtual controllers exercised disconnection, stale
presses after reconnection, focus changes, button releases and stick input.
These tests stop before dispatching a real game or switching the console.

The [Bazzite x86 review](../../reports/design/bazzite-x86-2026-12-21.md)
added module checks for ten Intel and seven Pi drivers. On the pinned
vendor roots the checks refused a missing NTsync module, a controller
preload mask and a different module from the same kernel in NTsync's place.
Both Intel SteamOS loaders resolved all seven entry points, and both
refused a missing Gamescope layer. No graphics session was started.

A fresh archive of `4a9e749e28d` passed all 10 CTest groups, four
simulated desktop seats and 66 switch tests. Both Intel ABI probes
refused a mismatched provider. The follow-up permission tests reproduced
an inaccessible Omarchy path under umask 077. With the fix, UID 1000
passed on both disposable SteamOS overlays. Both rejected a root-only
mount. A private Pi checkout kept the source launcher at 0700 while the
installed copy was 0755. The disk and permission fixtures passed on
ARM64 and emulated x86-64. Seven Intel unit checks passed with warnings
for newer vendor systemd directives unknown to the builder.

The Intel SteamOS 3.9.8 root had the 32-bit Vulkan loader without the
matching HasVK and Crocus drivers. On an ARM64 Linux builder we cross-built
both Intel ABIs from Mesa 26.3.2 using existing native shader tools. Under
QEMU each SteamOS loader resolved six graphics libraries and each symbol
matched the expected file on disk. This tests library selection without
opening a GPU.

An isolated QEMU machine with OVMF, emulated NVMe and no network booted the
generated EFI layout through Neptune 7.2.15 and a SteamOS-built initramfs.
The test process reached PID 1 on the ext4 partition selected by UUID.
The root held a minimal test program. The initramfs build warned about
firmware for other devices and Bash for Valve mount helpers. The test used
neither the Valve partition override nor those helpers.

On a disposable SteamOS Frame overlay, the Pi Omarchy service started the
real session controller with D-Bus and the graphics environment. A stand-in
compositor queried the socket before display readiness. Six service checks
passed. The desktop, physical input and GPU still need a real boot.

Archive `b9d7cdbf2a9` added the profile helper and Vulkan checker. The Pi
overlay passed the SteamOS loader and five service checks. All nine ARM64
CTest groups passed as an unprivileged user. On x86-64 under QEMU the Intel
SteamOS loader resolved both helpers and the profile test exercised both
default and fallback decisions with a simulated HasVK driver. The cross-built
Intel desktop runtime contained 42 files before clean-image integration.
These tests used no physical GPUs, Steam clients or Proton installation.

The earlier Linux builder run used a Git archive of `dae2153c9a58ad20587b2e46ce1e00fcdd1c9501`.
It downloaded both small Valve bundles again and extracted their indexes.
Large downloads and reconstructed vendor roots came from a local mirror
and matched all twelve cache checks across the two targets. Both mounted
Omarchy capsules matched the pins. The layout test passed on ARM64.

| Target | Checked offline | Still open |
| --- | --- | --- |
| Pi 5 | Full images assembled on ARM64 Omarchy and Debian. Booted SteamOS userspace, checked desktop and Gaming Mode units and recovered a test save in a VM. Verified controller modules and SteamOS loader dependencies. | Physical boot, HDMI, input and dedicated Gaming Mode on this generic kernel. |
| Intel Mac | [Native x86-64 image assembly](BUILDS.md) passed including initramfs, 32-bit and 64-bit Mesa, ten kernel modules and the desktop runtime. The SteamOS initramfs and automatic fallback passed on minimal roots in QEMU. | Physical EFI boot, cooling, desktop switching and Gaming Mode on this generic kernel. |

A read-only Git archive of the desktop sources at `f9a403897f0` passed
all ten Linux ARM64 CTest groups without networking. This includes a
simulated Proton launch with [runtime file verification](../../components/gaming/runtime/README.md#check-runtime-libraries-at-launch).
The launcher checks changed files and recovers the previous cache when
the files are restored. A real game and its runtime still need an
independent launch test.

The earlier standalone Pi Vulkan library SHA-256 was
`1ce73de2c3e02ba6b22c70dd6d3a9eeb9ddea68c4abc1d1b1402efa90bd5e62d`.
The Intel desktop MANIFEST SHA-256 was
`e6e41ff17ef4ff65416af931dfc342d97a35e1988edc5e6543a2c4c025987bdf`.
These identify individual test outputs. The complete Intel image still
needs a native x86-64 builder with sufficient free space.
