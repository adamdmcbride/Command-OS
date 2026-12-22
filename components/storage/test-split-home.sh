#!/bin/bash
# Checks split-home on a small throwaway disk image (Linux, as root). Never touches a real image.
# Prints one line: PASS or FAIL and why.
set -u
here=$(cd "$(dirname "$0")" && pwd)
t=$(mktemp -d) loop=
cleanup() { mountpoint -q "$t/m" && umount "$t/m"; [[ -n $loop ]] && losetup -d "$loop"; rm -rf "$t"; }
trap cleanup EXIT
export COMMAND_OS_DUAL_BOOT=$t COMMAND_OS_CARRIER_PATH=/run/command-carrier/test/Home.img COMMAND_OS_HOME_EXTRA_GIB=0 COMMAND_OS_KEEP_FREE_GIB=1
fail=()
check() { [[ $2 == "$3" ]] || fail+=("$1: got '$2' want '$3'"); }
quiet() { "$@" >/dev/null 2>&1; }

# A two-partition image laid out like Command.img: boot FAT, then the ext4 root holding /home.
truncate -s 160M "$t/Command.img"
printf 'label: dos\n,16M,c\n,,83\n' | quiet sfdisk "$t/Command.img"
loop=$(losetup --find --show --partscan "$t/Command.img"); udevadm settle 2>/dev/null
quiet mkfs.vfat "${loop}p1"; quiet mkfs.ext4 -q "${loop}p2"
mkdir "$t/m"; mount "${loop}p2" "$t/m"
mkdir -p "$t/m/usr/lib" "$t/m/etc/systemd/system" "$t/m/home/steamos/Games" "$t/m/home/.steamos/offload/var/log"
echo ID=steamos > "$t/m/usr/lib/os-release"
echo "PARTUUID=434d4435-02 / ext4 defaults 0 1" > "$t/m/etc/fstab"
ln -s /dev/null "$t/m/etc/systemd/system/home.mount"   # Command OS masks SteamOS's own home.mount
echo save > "$t/m/home/steamos/Games/save.dat"
ln "$t/m/home/steamos/Games/save.dat" "$t/m/home/steamos/Games/hard.dat"
ln -s Games/save.dat "$t/m/home/steamos/link"
truncate -s 50M "$t/m/home/steamos/sparse.bin"
dd if=/dev/zero of="$t/m/home/swapfile" bs=1M count=8 status=none; chmod 600 "$t/m/home/swapfile"; mkswap -q "$t/m/home/swapfile"
setfattr -n user.command -v kept "$t/m/home/steamos/Games/save.dat" 2>/dev/null
chown -R 1000:1000 "$t/m/home/steamos"; chmod 700 "$t/m/home/steamos"
umount "$t/m"; losetup -d "$loop"; loop=

quiet "$here/split-home" check; check "check runs" $? 0
"$here/split-home" apply > "$t/out" 2>&1; check "apply" $? 0; grep -q "^done: " "$t/out" || sed "s/^/  apply said: /" "$t/out" >&2
grep -q '^done: ' "$t/out"; check "apply says done" $? 0
"$here/split-home" apply >/dev/null 2>&1; check "second apply refused" $? 1

loop=$(losetup --find --show --partscan "$t/Command.img"); udevadm settle 2>/dev/null
mount -o ro "${loop}p2" "$t/m"
u=$t/m/etc/systemd/system/home.mount
[[ -f $u && ! -L $u ]]; check "home.mount replaces the mask" $? 0
check "home.mount mounts Home.img" "$(sed -n 's/^What=//p' "$u")" /run/command-carrier/test/Home.img
grep -q nofail "$u"; check "a failed mount stops the boot (no nofail)" $? 1
check "local-fs.target requires it" "$(readlink "$t/m/etc/systemd/system/local-fs.target.requires/home.mount")" ../home.mount
grep -q " /home " "$t/m/etc/fstab"; check "no fstab line" $? 1
check "old copy kept aside" "$(cat "$t/m/home.before-split/steamos/Games/save.dat")" save
check "empty home says why" "$(ls "$t/m/home")" HOME-IMAGE-NOT-MOUNTED
umount "$t/m"; losetup -d "$loop"; loop=

mount -o loop "$t/Home.img" "$t/m"
check "file copied" "$(cat "$t/m/steamos/Games/save.dat")" save
(( $(du -k "$t/m/swapfile" | cut -f1) >= 8192 )); check "swap file written solid" $? 0
check "hard link kept" "$(stat -c %h "$t/m/steamos/Games/save.dat")" 2
check "symlink kept" "$(readlink "$t/m/steamos/link")" Games/save.dat
check "owner kept" "$(stat -c %u:%g "$t/m/steamos/Games/save.dat")" 1000:1000
check "mode kept" "$(stat -c %a "$t/m/steamos")" 700
(( $(du -k "$t/m/steamos/sparse.bin" | cut -f1) < 1024 )); check "sparse stays sparse" $? 0
getfattr -n user.command --only-values "$t/m/steamos/Games/save.dat" > "$t/x" 2>/dev/null && check "xattr kept" "$(cat "$t/x")" kept
echo "after the split" > "$t/m/steamos/Games/new.dat"; rm "$t/m/steamos/link"
umount "$t/m"

"$here/split-home" undo > "$t/out" 2>&1; check "undo" $? 0; grep -q "^undone: " "$t/out" || sed "s/^/  undo said: /" "$t/out" >&2
loop=$(losetup --find --show --partscan "$t/Command.img"); udevadm settle 2>/dev/null
mount -o ro "${loop}p2" "$t/m"
grep -q " /home ext4 " "$t/m/etc/fstab"; check "fstab line removed" $? 1
check "mask back after undo" "$(readlink "$t/m/etc/systemd/system/home.mount")" /dev/null
[[ -e $t/m/etc/systemd/system/local-fs.target.requires/home.mount ]]; check "requirement removed after undo" $? 1
check "work done after the split kept" "$(cat "$t/m/home/steamos/Games/new.dat" 2>&1)" "after the split"
[[ -L $t/m/home/steamos/link ]]; check "deletion after the split kept" $? 1
[[ -e $t/m/home.before-split ]]; check "no copy left aside" $? 1
umount "$t/m"; losetup -d "$loop"; loop=
[[ -f $t/Home.img ]]; check "Home.img kept after undo" $? 0

# Repair: a split made the old way (fstab line, mask left) after a boot wrote a fresh home under it.
"$here/split-home" apply >/dev/null 2>&1; check "apply refuses while Home.img exists" $? 1
loop=$(losetup --find --show --partscan "$t/Command.img"); udevadm settle 2>/dev/null
mount "${loop}p2" "$t/m"
mv "$t/m/home" "$t/m/home.before-split"; mkdir -p "$t/m/home/steamos"; echo fresh > "$t/m/home/steamos/made-by-boot"
echo note > "$t/m/home/HOME-IMAGE-NOT-MOUNTED"
echo "/run/command-carrier/test/Home.img /home ext4 loop,nosuid,nodev,noatime,nofail,x-systemd.requires-mounts-for=/run/command-carrier 0 0" >> "$t/m/etc/fstab"
umount "$t/m"; losetup -d "$loop"; loop=
"$here/split-home" check 2>&1 | grep -q "already split: legacy"; check "check sees the fstab split" $? 0
"$here/split-home" repair > "$t/out" 2>&1; check "repair" $? 0; grep -q "^repaired: " "$t/out" || sed "s/^/  repair said: /" "$t/out" >&2
loop=$(losetup --find --show --partscan "$t/Command.img"); udevadm settle 2>/dev/null
mount -o ro "${loop}p2" "$t/m"
grep -q " /home " "$t/m/etc/fstab"; check "repair removed the fstab line" $? 1
[[ -f $u && ! -L $u ]]; check "repair wrote home.mount" $? 0
check "repair kept the boot's files aside" "$(cat "$t/m"/home.failed-boot-*/steamos/made-by-boot 2>&1)" fresh
check "home is empty again" "$(ls "$t/m/home")" HOME-IMAGE-NOT-MOUNTED
check "old copy untouched by repair" "$(cat "$t/m/home.before-split/steamos/Games/save.dat")" save
umount "$t/m"; losetup -d "$loop"; loop=
"$here/split-home" repair >/dev/null 2>&1; check "second repair refused" $? 1

losetup --find --partscan "$t/Command.img"
"$here/split-home" check >/dev/null 2>&1; check "refuses an image in use" $? 1
losetup -d "$(losetup -j "$t/Command.img" | cut -d: -f1)"

if ((${#fail[@]})); then printf 'FAIL split-home: %s\n' "${fail[*]}"; exit 1; fi
echo "PASS split-home: $(grep -c '^\(check\|\[\[\|grep\|(( \|getfattr\|quiet "\$here\|"\$here\)' "$0") checks on a throwaway image"
