# Command OS storage: protected releases, kept user data

The owner asked for the file-system items from the
[Dec 15 design](../../reports/design/command-os-omarchy-steamos-1215.md) section 5 (R-0647). This page
says what each item means on the Pi, how far it has got, and what is checked.

## How the Pi stores Command OS today

| Part | Where | Writable |
| --- | --- | --- |
| Command OS system and the user's home | one ext4 file system, `Command.img` partition 2, on the Pi OS card | yes, all of it |
| Command OS boot files inside the image | `Command.img` partition 1 (FAT) | yes |
| The kernel that actually boots | a folder on the card's own FAT, chosen once by `tryboot.txt` | yes |
| Omarchy | its own read-only image, `omarchy-root.sfs`, with its own package database | no |
| Fallback | Pi OS, the card's normal boot | — |

Measured on Dec 18: the image is 121 GB with 72 GB used: `/usr` 7.8 GB, `/opt` 1.9 GB, `/var` 21 GB and
the home folder about 40 GB (Steam 8.1 GB). The card has 248 GB free. `/opt/command-os/graphics/current`
points at `mesa-command`, one of eight Mesa copies, and the image holds 20 kernel module folders: the
system is a development system, changed in place.

## The seven items

| # | Item | Plan | State |
| --- | --- | --- | --- |
| 1 | A protected release and a separate writable area | [`split-home`](split-home), run from Pi OS with Command OS off: `check` changes nothing; `apply` copies `/home` (57 GB: settings, projects, Steam, saves, SteamOS's own log and temp folders) into `Home.img` beside `Command.img`, verifies it with a second checksum pass, keeps the old copy at `/home.before-split` and mounts `Home.img` at `/home`; `undo` copies `Home.img` back so nothing done since is lost. If `Home.img` fails to mount, boot carries on (`nofail`) and the empty `/home` says why, so a trial boot still returns to Pi OS | built; [22 checks](test-split-home.sh) pass on a throwaway image on the Pi; not run on the real image (needs a restart into Pi OS and back) |
| 2 | One record of the kernel, firmware, Mesa, compositor, Steam tools and desktops | [command-release](../release) records the Pi's selected provider or the [Mac's direct graphics directory](../intel/storage/README.md#release-record-on-the-mac). The check names changed parts. | Eight tests passed on macOS, Linux ARM64 and emulated Linux x86-64. Physical checks remain open. |
| 3 | Keep the previous system bootable; prove recovery before changing the default | [`keep-previous`](keep-previous), run from Pi OS with Command OS off: `check` changes nothing; `save` makes a sparse copy `Command-previous.img`, checks it with `cmp`, and records its card boot folder (`os_prefix`) in `Command-previous.img.boot`. It refuses before the home split, while `/home.before-split` is still inside, or without the copy's size plus 16 GiB free (`COMMAND_OS_KEEP_FREE_GIB`), and keeps an existing copy unless given `--replace`. `swap` exchanges the two images and their records with renames through a third name, so one image is always in place; a swap cut short is finished by running swap again, and two swaps restore everything exactly. `set-boot FOLDER` records a new boot folder after an update. Records are tied to their image by inode. `Home.img`, `config.txt`, `cmdline.txt` and `tryboot.txt` are never changed: `swap` prints the `os_prefix` line `tryboot.txt` needs, and the owner edits it by hand. Pi OS stays the normal boot | built; [48 checks](test-keep-previous.sh) pass on throwaway images on the Pi; not run on the real image |
| 4 | No shared package databases; no two updaters changing the graphics stack at once | Omarchy already has its own database in a read-only image. [`system-lock`](system-lock) lets one system change run at a time: the graphics switch takes it, pacman's [hook](00-command-os-system-lock.hook) refuses to start while it is held, and a change that holds it may run pacman. [`install.sh`](install.sh) adds both to new images | built; 12 checks pass on the Pi in a private folder; installer checked on a fake root; not yet installed on the Pi. Kernel and Mesa installers that work on a mounted image, and `steamos-update`, are not wrapped yet |
| 5 | Projects shared on purpose; each desktop's settings and caches kept apart | Already so: KDE keeps its settings in `~/.config/command-kde` and its own runtime folder; Omarchy runs in a sandbox whose home is its own profile (`~/.local/share/command-os/omarchy`), so its settings and caches are its own. Shared on purpose: `~/.local/share` (app data and Steam), `~/.steam`, Desktop, Documents, Downloads, Music, Pictures, Videos, and now `Games`, which was missing | `Games` added to the session and its [test](../omarchy/tests/integrated-session.sh); not yet installed or run on the Pi |
| 6 | Game saves and Steam data kept across updates | Follows from item 1: Steam's library (8.1 GB), saves and settings move into `Home.img`, which no system update or rollback touches | follows item 1 |
| 7 | A failed update tested on a throwaway account before rollback is trusted | [`test-failed-update.sh`](test-failed-update.sh): a small system image and its own `Home.img`; `keep-previous save`; an "update" overwrites a kernel module and deletes `usr/lib/os-release`; `keep-previous check` sees the broken system; `swap` brings the good one back, `Home.img` stays byte-identical and the save in it is still there; a second `swap` returns the broken one unchanged. Where `rustc` exists, `command-release` records the good system first, names `changed kernel usr/lib/modules/...` on the broken one and `same` after the rollback. Booting the restored image is not part of the test | built; 16 checks pass on throwaway images on the Pi, the release-record part skipped there (no `rustc` on the Pi; that part was run by hand on macOS on plain folders); not run on the real image |

## Checks

```sh
out=$(mktemp -d)
rustc --edition 2021 -D warnings --test components/release/main.rs -o "$out/release-tests" && "$out/release-tests"
rustc --edition 2021 -D warnings -O components/release/main.rs -o "$out/command-release"
"$out/command-release" record / /mnt/card-boot command-valve-76482fd6042a "$(uname -r)" > release.txt
"$out/command-release" check / /mnt/card-boot command-valve-76482fd6042a "$(uname -r)" release.txt
```

`bash components/storage/test-system-lock.sh`, `sudo bash components/storage/test-split-home.sh`,
`sudo bash components/storage/test-keep-previous.sh` and `sudo bash components/storage/test-failed-update.sh`
(the last three on Linux) each print one PASS or FAIL line. The last three build their own small disk images in
a temporary folder and never touch a real image, the card's boot folder or `tryboot.txt`.
`test-failed-update.sh` builds `command-release` from `../release/main.rs` when `rustc` exists (or uses
`COMMAND_RELEASE_BIN`) and otherwise says the release-record part was skipped.

`check` prints `same: N parts match` and exits 0, or one line per changed part and exits 1. A bad
record or bad arguments exit 2 with what to do instead. Personal boot settings (`config.txt`,
`cmdline.txt`, `tryboot.txt`) are not part of a release.
