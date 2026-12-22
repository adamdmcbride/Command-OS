# Command OS Intel storage: the Pi plan on the MacBook

This ports the [Pi storage work](../../storage/README.md) (R-0647) to the MacBookPro11,1 described in
[macbookpro11](../macbookpro11/README.md). Nothing here has run on the Mac.

## How the Mac stores Command OS today

| Part | Where | Writable |
| --- | --- | --- |
| Command OS system and the home folder | one ext4 root on `nvme0n1p5`, `/home` a folder on it; 25 GB free | yes, all of it |
| What boots | `EFI/OC/Tools/Command.efi` on the EFI partition: one unified file (kernel, initramfs, command line), an OpenCore Misc → Tools entry | only as root; the EFI partition is not in fstab |
| Fallback | the OpenCore menu: macOS (default), the other macOS, Windows | — |

The kernel release is `7.4.0-rc7-command-hsw13`. There is no tryboot and no carrier system to work
from: the only root on the Mac is the boot file's initramfs. The deck account has no sudo and stays that
way, so system changes ship in a new boot file and a reboot with the owner at the keyboard. Codex measured
the EFI partition on Dec 18: 743424 bytes free; Tools holds `Command.efi` 18079744, `HSW13.efi`
17668608, `OpenShell.efi` 1167360, `BootKicker.efi` 40960, `PanelRead.efi` 5120 and `XeCheck.efi` 4608
bytes.

Root changes reach the Mac by one route: the boot file's initramfs publishes runtime units and files into
`/run` before the system starts (being built in `components/intel/runtime/`). Below, "root via the boot
file" means that route.

## The items

Columns: **root** (needs root on the Mac), **owner** (a decision or the keyboard), **Codex** (owns the
Mac's boot files and reboots).

| # | Item | Plan on the Mac | Root | Owner | Codex | State |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | A protected release and a separate writable area | Two ways to take `/home` out of the system tree. **`Home.img`**: an ext4 loop file on the root, e.g. `/var/lib/command-os/Home.img`, mounted at `/home` by a `home.mount` unit as on the Pi. No partition change; undone by copying back; caps home's size so a full home cannot fill the system. It does not survive reformatting `nvme0n1p5`. **Home partition**: shrink the root and cut a new partition from `nvme0n1p5`. Survives a root reinstall, but ext4 can only be shrunk unmounted (from the initramfs or other media), the partition table changes next to macOS and Windows, and [check-map](../macbookpro11/check-map.cpp) must first learn the new layout. Both copy home while the old copy still exists, so both need the image size free at once. Recommended: `Home.img` first. The copy must run before the desktop session holds `/home`: a one-shot unit published by the boot file, ordered before `command-seat.service`, the Pi's `split-home apply` steps (copy, second checksum pass, keep the old copy aside) without the Pi OS image mounting. [`check-home /`](check-home) says, read-only, whether it fits: `/home` used plus a quarter, at least 4 GiB, plus 8 GiB kept free. `systemctl cat home.mount` (read-only) must be checked first: SteamOS ships one for its own home partition | copy and unit: yes, via the boot file; `check-home`: no | choose image or partition; at the keyboard for the reboot | builds the boot file with the unit, reboots | planned; `check-home` built, [18 checks](test-check-home.sh) pass; not run on the Mac (`du -sx /home` not yet measured there) |
| 2 | One record of kernel, firmware, Mesa, compositor, Steam tools and desktops | `command-release` records the direct Intel graphics directory. BOOT is the mounted partition's `EFI/OC`, PREFIX is `Tools` and KERNEL is `uname -r`. Changes to any OpenCore tool appear under kernel. The Pi firmware file list excludes OpenCore's `.efi` and `config.plist`. | EFI mount via the boot file, read-only. The checker runs as deck. | none | supplies the binary and read-only mount | Eight tests passed on macOS, Linux ARM64 and emulated Linux x86-64. The updated checker still needs a physical Mac run. |
| 3 | Keep the previous system bootable | A second OpenCore Tools entry for the previous boot file. **Blocked by EFI space.** Keeping a copy as a new file needs 18145280 bytes (18079744, plus 64 KiB for the `config.plist` rewrite) against 743424 free: 17401856 bytes short. Even replacing `Command.efi` safely (write beside, then rename) does not fit; today only an in-place overwrite fits. One plan that fits: if the owner agrees `HSW13.efi` may become the previous-boot slot, overwrite it in place with the current `Command.efi` (grows 411136 bytes), check it with `cmp`, then overwrite `Command.efi` with the new file; a good file is on the disk at every step. `HSW13.efi` then needs a Tools entry labelled as the previous Command OS (added or relabelled; whether it has one now is not known here). Peak need 476672 bytes: fits. Otherwise space must be freed or the partition grown. The modules folder of the previous kernel must stay on the root too (it is named by its own release, so a new kernel release does not overwrite it). [`check-boot-space`](check-boot-space) checks all of this read-only | yes: the EFI partition | whether `HSW13.efi` may be overwritten, or what else may go; at the keyboard for the reboot that tries the new file | makes the change, edits `config.plist`, runs `ocvalidate`, reboots | plan and check only; [34 checks](test-check-boot-space.sh) pass, including Codex's measured figures; no change made |
| 4 | No two updaters changing the graphics stack at once | [`system-lock`](../../storage/system-lock) and its [pacman hook](../../storage/00-command-os-system-lock.hook) work unchanged on x86: bash, util-linux `flock`, `/run/lock`, `/var/lib/pacman/db.lck`; nothing in them is ARM-specific. Install: `install.sh` writes `/usr/local/lib/command-os/system-lock` and `/etc/pacman.d/hooks/...` on the root, which needs root; or the boot file publishes the lock into `/run` and the hook as `/run/...`, with `HookDir` added to `pacman.conf` only once that file itself is changed by root | yes, either way | none | builds it into the boot file | the Pi's [12 checks](../../storage/test-system-lock.sh) pass in the builder's Debian Linux (arm64 userland; the scripts are architecture-free); not installed on the Mac |
| 5 | Each desktop's settings kept apart | As on the Pi, follows from the Omarchy and KDE session files; nothing Mac-specific | — | — | — | as on the Pi |
| 6 | Game saves and Steam data kept across updates | Follows from item 1 | as item 1 | as item 1 | as item 1 | follows item 1 |
| 7 | A failed update tested before rollback is trusted | The Pi's [`test-failed-update.sh`](../../storage/test-failed-update.sh) swaps whole images, which the Mac does not have. The Mac's rollback is item 3: pick the previous Tools entry in OpenCore. A Mac test: boot the new file once with the owner at the keyboard, then pick the previous entry and run `command-release check` against the record made before the update; it should name only the kernel parts | via item 3 | at the keyboard | the reboots | waits for item 3 |

CMA 512 MB is not part of this page.

## Release record on the Mac

The direct Mesa layout has no `graphics/current` selector. The record retains
the absent link and adds a tree digest for `opt/command-os/graphics` covering
both library architectures and Vulkan manifests. An older Intel record reports
this tree as new on its first comparison. Verify the installed files before
accepting a new baseline. No extra link or root access is required.

The binary is std-only Rust built static for `x86_64-unknown-linux-gnu`, so it needs nothing on the
Mac. Once the boot file mounts the EFI partition read-only at, for example, `/run/command-os/esp`:

```sh
./command-release record / /run/command-os/esp/EFI/OC Tools "$(uname -r)" > ~/release-before.txt
./command-release check  / /run/command-os/esp/EFI/OC Tools "$(uname -r)" ~/release-before.txt
```

Until then deck can record everything but the boot file by naming an empty folder as BOOT (the line then
reads `kernel tree boot/Tools absent`):

```sh
mkdir -p ~/.cache/command-os/no-esp
./command-release record / ~/.cache/command-os/no-esp Tools "$(uname -r)" > ~/release-before.txt
```

## Checks

```sh
bash components/intel/storage/test-check-boot-space.sh   # PASS check-boot-space: 34 checks
bash components/intel/storage/test-check-home.sh         # PASS check-home: 18 checks
```

Both run offline on fake folders with sparse files; the measured figures are injected with
`COMMAND_ESP_FREE_BYTES` (and `COMMAND_ESP_CLUSTER_BYTES`), or `COMMAND_ROOT_FREE_BYTES` and
`COMMAND_HOME_USED_BYTES`. Each also checks that nothing was written.

On the Mac, read-only, once the EFI partition is mounted:

```sh
components/intel/storage/check-boot-space /run/command-os/esp                       # a second copy as a new file
components/intel/storage/check-boot-space /run/command-os/esp NEW.efi HSW13.efi     # rotation into HSW13.efi
components/intel/storage/check-home /
```

`check-boot-space` exits 0 when the previous copy fits (as a new file, or by rotation when a slot is
named), 1 when it does not and prints the bytes short, 2 on bad arguments. `check-home` exits 0 when a
`Home.img` fits, 1 when not, 2 on bad arguments, 3 when home is already split. Free space comes from
`df -P`; FAT's allocation unit from `stat -f` (512 if unknown).
