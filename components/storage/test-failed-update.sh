#!/bin/bash
# A failed update, rolled back, on throwaway images only (R-0647 item 7; Linux, as root). Makes a small
# Command system image and its own Home.img, keeps the previous system with keep-previous save, breaks the
# current one the way a bad update would, swaps the kept one back and checks that the home image never
# changed. If rustc is there, command-release (components/release) records the good system first and
# must name the broken part. Booting the restored image is not part of this test.
# Prints one line: PASS or FAIL and why.
set -u
export LC_ALL=C
here=$(cd "$(dirname "$0")" && pwd)
release_src=${COMMAND_OS_RELEASE_SRC:-$here/../release/main.rs}
t=$(mktemp -d) loop=
cleanup() {
    mountpoint -q "$t/m" && umount "$t/m"
    [[ -n $loop ]] && losetup -d "$loop"
    local l; for l in $(losetup -nO NAME,BACK-FILE | awk -v t="$t/" 'index($2, t) == 1 {print $1}'); do losetup -d "$l"; done
    rm -rf "$t"
}
trap cleanup EXIT
b=$t/base card=$t/card k=6.12.0-command
mkdir -p "$b" "$card/command-a" "$card/overlays" "$t/m"
export COMMAND_OS_DUAL_BOOT=$b COMMAND_OS_CARD_BOOT=$card COMMAND_OS_TRYBOOT=$card/tryboot.txt COMMAND_OS_KEEP_FREE_GIB=0
printf '[all]\nos_prefix=command-a/\n' > "$card/tryboot.txt"
echo kernel > "$card/command-a/kernel_2712.img"; echo dtb > "$card/bcm2712-rpi-5-b.dtb"; echo ovl > "$card/overlays/vc4.dtbo"
fail=() n=0 note=
check() { n=$((n + 1)); [[ $2 == "$3" ]] || fail+=("$1: got '$2' want '$3'"); }
quiet() { "$@" >/dev/null 2>&1; }
sum() { sha256sum "$1" | cut -d' ' -f1; }
open_root() { # [ro]
    loop=$(losetup --find --show --partscan ${1:+--read-only} "$b/Command.img"); udevadm settle 2>/dev/null
    mount ${1:+-o ro,noload} "${loop}p2" "$t/m"
}
close_root() { umount "$t/m"; losetup -d "$loop"; loop=; }

# The user's home, in its own image, with a game save in it.
truncate -s 32M "$b/Home.img"; quiet mkfs.ext4 -q -L command-home "$b/Home.img"
mount -o loop "$b/Home.img" "$t/m"; mkdir -p "$t/m/steamos/Games"; echo "level 7" > "$t/m/steamos/Games/save.dat"; umount "$t/m"
home=$(sum "$b/Home.img")

# A system image after split-home: kernel modules, Mesa, Steam tools, a package database.
truncate -s 64M "$b/Command.img"
printf 'label: dos\n,16M,c\n,,83\n' | quiet sfdisk "$b/Command.img"
loop=$(losetup --find --show --partscan "$b/Command.img"); udevadm settle 2>/dev/null
quiet mkfs.vfat "${loop}p1"; quiet mkfs.ext4 -q "${loop}p2"
mount "${loop}p2" "$t/m"; r=$t/m
mkdir -p "$r/usr/lib/modules/$k/kernel" "$r/etc" "$r/home" "$r/opt/command-os/graphics/mesa-command/lib" "$r/usr/lib/steam" "$r/var/lib/pacman/local/kwin-6.4.0-1"
echo ID=steamos > "$r/usr/lib/os-release"
printf '%s\n' "PARTUUID=434d4435-02 / ext4 defaults 0 1" "/run/command-carrier/var/lib/command-os/dual-boot/Home.img /home ext4 loop,nofail 0 0" > "$r/etc/fstab"
echo "good module" > "$r/usr/lib/modules/$k/kernel/v3d.ko"
echo "good mesa" > "$r/opt/command-os/graphics/mesa-command/lib/libvulkan_broadcom.so"
ln -s /opt/command-os/graphics/mesa-command "$r/opt/command-os/graphics/current"
echo "steam" > "$r/usr/lib/steam/steam.sh"
printf '%%NAME%%\nkwin\n\n%%VERSION%%\n6.4.0-1\n' > "$r/var/lib/pacman/local/kwin-6.4.0-1/desc"
close_root

release=
if [[ -n ${COMMAND_RELEASE_BIN:-} ]]; then release=$COMMAND_RELEASE_BIN
elif command -v rustc >/dev/null && [[ -f $release_src ]]; then
    rustc --edition 2021 -O "$release_src" -o "$t/command-release" 2>"$t/rustc.log"; check "command-release builds" $? 0
    [[ -x $t/command-release ]] && release=$t/command-release
else note=" (release record part skipped: no rustc on this machine)"; echo "note: no rustc here; skipping the command-release part" >&2
fi
if [[ -n $release ]]; then
    open_root ro; "$release" record "$t/m" "$card" command-a "$k" > "$t/release.txt"; check "record the good release" $? 0; close_root
fi

"$here/keep-previous" save > "$t/out" 2>&1; check "save the working system" $? 0
good=$(sum "$b/Command-previous.img")

# The failed update: a kernel module is overwritten and the release file is lost.
open_root; echo "half-written module" > "$t/m/usr/lib/modules/$k/kernel/v3d.ko"; rm "$t/m/usr/lib/os-release"; close_root
broken=$(sum "$b/Command.img")
[[ $broken != "$good" ]]; check "the update changed the system" $? 0
"$here/keep-previous" check > "$t/out" 2>&1
grep -q '^Command.img: .*not-command-os' "$t/out"; check "keep-previous check sees the broken system" $? 0
if [[ -n $release ]]; then
    open_root ro; "$release" check "$t/m" "$card" command-a "$k" "$t/release.txt" > "$t/diff"; check "release check fails on the broken system" $? 1; close_root
    check "release check names the broken part" "$(cut -d: -f1 "$t/diff")" "changed kernel usr/lib/modules/$k"
fi

"$here/keep-previous" swap > "$t/out" 2>&1; check "swap back" $? 0
check "the good system is Command.img again" "$(sum "$b/Command.img")" "$good"
check "the broken one is kept aside unchanged" "$(sum "$b/Command-previous.img")" "$broken"
check "Home.img byte-identical after the rollback" "$(sum "$b/Home.img")" "$home"
check "boot folder still recorded" "$(sed -n 1p "$b/Command.img.boot")" os_prefix=command-a/
open_root ro
check "restored system has its release file" "$(cat "$t/m/usr/lib/os-release")" ID=steamos
check "restored module is the good one" "$(cat "$t/m/usr/lib/modules/$k/kernel/v3d.ko")" "good module"
if [[ -n $release ]]; then
    "$release" check "$t/m" "$card" command-a "$k" "$t/release.txt" > "$t/diff"; check "release check passes on the restored system" "$? $(cut -d' ' -f1 "$t/diff")" "0 same:"
fi
close_root
mount -o loop,ro "$b/Home.img" "$t/m"; check "the save is still there" "$(cat "$t/m/steamos/Games/save.dat")" "level 7"; umount "$t/m"

"$here/keep-previous" swap > "$t/out" 2>&1; check "second swap" $? 0
check "second swap returns the broken system unchanged" "$(sum "$b/Command.img")" "$broken"
check "and keeps the good one" "$(sum "$b/Command-previous.img")" "$good"
check "Home.img byte-identical throughout" "$(sum "$b/Home.img")" "$home"
check "no loop devices left" "$(losetup -nO BACK-FILE | grep -c "^$t/")" 0

if ((${#fail[@]})); then printf 'FAIL failed-update: %s\n' "${fail[*]}"; exit 1; fi
echo "PASS failed-update: $n checks on throwaway images$note"
