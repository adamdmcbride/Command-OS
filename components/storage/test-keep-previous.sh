#!/bin/bash
# Checks keep-previous on small throwaway disk images (Linux, as root). Never touches a real image, the
# real card boot folder or tryboot.txt. Prints one line: PASS or FAIL and why.
set -u
export LC_ALL=C
here=$(cd "$(dirname "$0")" && pwd)
t=$(mktemp -d) loop=
cleanup() {
    mountpoint -q "$t/m" && umount "$t/m"
    [[ -n $loop ]] && losetup -d "$loop"
    local l; for l in $(losetup -nO NAME,BACK-FILE | awk -v t="$t/" 'index($2, t) == 1 {print $1}'); do losetup -d "$l"; done
    rm -rf "$t"
}
trap cleanup EXIT
b=$t/base card=$t/card
mkdir -p "$b" "$card/command-a" "$card/command-b" "$t/m"
export COMMAND_OS_DUAL_BOOT=$b COMMAND_OS_CARD_BOOT=$card COMMAND_OS_TRYBOOT=$card/tryboot.txt COMMAND_OS_KEEP_FREE_GIB=0
printf '[all]\nos_prefix=command-a/\n' > "$card/tryboot.txt"
echo "arm_64bit=1" > "$card/config.txt"; echo "console=tty1" > "$card/cmdline.txt"
head -c 4M /dev/urandom > "$b/Home.img"
fail=() n=0
check() { n=$((n + 1)); [[ $2 == "$3" ]] || fail+=("$1: got '$2' want '$3'"); }
quiet() { "$@" >/dev/null 2>&1; }
kp() { "$here/keep-previous" "$@" > "$t/out" 2>&1; }
said() { grep -qF -- "$1" "$t/out" && echo yes || { sed 's/^/  keep-previous said: /' "$t/out" >&2; echo no; }; }
sum() { sha256sum "$1" | cut -d' ' -f1; }
fixed() { echo "$(sum "$b/Home.img") $(sum "$card/tryboot.txt") $(sum "$card/config.txt") $(sum "$card/cmdline.txt")"; }
# Both images, their inodes and their boot records, as one line.
state() {
    local f; for f in Command.img Command-previous.img; do
        printf '%s %s %s | ' "$(sum "$b/$f")" "$(stat -c %i "$b/$f")" "$(tr '\n' ' ' < "$b/$f.boot" 2>/dev/null)"
    done; ls "$b" | tr '\n' ' '
}
open_root() { loop=$(losetup --find --show --partscan "$b/Command.img"); udevadm settle 2>/dev/null; mount "${loop}p2" "$t/m"; }
close_root() { umount "$t/m"; losetup -d "$loop"; loop=; }

# A two-partition image laid out like Command.img: boot FAT, then the ext4 root.
truncate -s 64M "$b/Command.img"
printf 'label: dos\n,16M,c\n,,83\n' | quiet sfdisk "$b/Command.img"
loop=$(losetup --find --show --partscan "$b/Command.img"); udevadm settle 2>/dev/null
quiet mkfs.vfat "${loop}p1"; quiet mkfs.ext4 -q "${loop}p2"
mount "${loop}p2" "$t/m"
mkdir -p "$t/m/usr/lib" "$t/m/etc" "$t/m/home"
echo ID=steamos > "$t/m/usr/lib/os-release"
echo "PARTUUID=434d4435-02 / ext4 defaults 0 1" > "$t/m/etc/fstab"
echo 1 > "$t/m/etc/command-version"
close_root
before=$(fixed)

kp check; check "check runs" $? 0
check "check sees no previous" "$(said 'Command-previous.img: absent')" yes
kp save; check "save refused before the home split" $? 1
check "says why: not split" "$(said 'run split-home apply first')" yes
open_root
echo "/run/command-carrier/x/Home.img /home ext4 loop,nofail 0 0" >> "$t/m/etc/fstab"
mkdir -p "$t/m/home.before-split/steamos"
close_root
kp save; check "save refused with /home.before-split inside" $? 1
check "says why: old home inside" "$(said '/home.before-split is still inside')" yes
open_root; rm -rf "$t/m/home.before-split"; close_root
COMMAND_OS_KEEP_FREE_GIB=100000 kp save; check "save refused without room" $? 1
check "says why: space" "$(said 'not enough space')" yes
COMMAND_OS_TRYBOOT=$t/none kp save; check "save refused with no boot folder known" $? 1
check "says why: no boot folder" "$(said 'keep-previous set-boot FOLDER')" yes
[[ -e $b/Command-previous.img || -e $b/Command-previous.img.saving ]]; check "refusals left no copy" $? 1

kp save; check "save" $? 0
check "save says done" "$(said 'done: Command-previous.img is a checked copy')" yes
cmp -s "$b/Command.img" "$b/Command-previous.img"; check "copy is byte-identical" $? 0
(( $(du -k "$b/Command-previous.img" | cut -f1) < 32 * 1024 )); check "copy stays sparse" $? 0
check "previous boot folder recorded" "$(sed -n 1p "$b/Command-previous.img.boot")" os_prefix=command-a/
check "current boot folder recorded" "$(sed -n 1p "$b/Command.img.boot")" os_prefix=command-a/
kp save; check "second save refused without --replace" $? 1

# The "update": the current system changes and gets a new kernel folder.
open_root; echo 2 > "$t/m/etc/command-version"; close_root
kp set-boot command-missing; check "set-boot refuses a missing folder" $? 1
kp set-boot command-b/; check "set-boot" $? 0
kp check
check "check shows the current folder" "$(said 'Command.img: 0 GB used; command-os split; boot folder: command-b/')" yes
check "check shows the previous folder" "$(said 'Command-previous.img: 0 GB used; command-os split; boot folder: command-a/')" yes

orig=$(state) cur=$(sum "$b/Command.img") prev=$(sum "$b/Command-previous.img")
kp swap; check "swap" $? 0
check "previous system is current" "$(sum "$b/Command.img")" "$prev"
check "updated system is kept" "$(sum "$b/Command-previous.img")" "$cur"
check "boot folders follow" "$(sed -n 1p "$b/Command.img.boot") $(sed -n 1p "$b/Command-previous.img.boot")" "os_prefix=command-a/ os_prefix=command-b/"
check "tryboot already right" "$(said 'tryboot.txt already has os_prefix=command-a/')" yes
swapped=$(state)
kp swap; check "second swap" $? 0
check "second swap prints the line to use" "$(said 'needs this line in tryboot.txt (now os_prefix=command-a/): os_prefix=command-b/')" yes
check "two swaps restore everything" "$(state)" "$orig"

# Swaps cut short at each step; running swap again must finish exactly the one swap.
mv "$b/Command.img" "$b/Command.img.swapping"
kp check; check "check sees a cut-short swap" "$(said 'a swap was cut short')" yes
kp save --replace; check "save refused during a cut-short swap" $? 1
kp swap; check "finish after the first rename" "$(said 'finished an interrupted swap')$(state)" "yes$swapped"
mv "$b/Command.img" "$b/Command.img.swapping"; mv "$b/Command-previous.img" "$b/Command.img"
kp swap; check "finish after the second rename" "$(state)" "$orig"
mv "$b/Command.img" "$b/Command.img.swapping"; mv "$b/Command-previous.img" "$b/Command.img"; mv "$b/Command.img.swapping" "$b/Command-previous.img"
kp swap; check "finish the records only" "$(said 'finished an interrupted swap')$(state)" "yes$swapped"
mv "$b/Command.img" "$b/Command.img.swapping"; mv "$b/Command-previous.img" "$b/Command.img"; mv "$b/Command.img.swapping" "$b/Command-previous.img"
mv "$b/Command.img.boot" "$b/Command.img.swapping.boot"
kp swap; check "finish halfway through the records" "$(state)" "$orig"
kp swap; check "ordinary swap after the repairs" "$(state)" "$swapped"
kp swap; check "and back" "$(state)" "$orig"

losetup --find --partscan "$b/Command.img"
kp save --replace; check "save refuses an image in use" $? 1
kp swap; check "swap refuses an image in use" $? 1
kp check; check "check says in use" "$(said 'Command.img: 0 GB used; in use')" yes
check "nothing changed while in use" "$(state)" "$orig"
losetup -d "$(losetup -j "$b/Command.img" | cut -d: -f1)"

kp save --replace; check "save --replace" $? 0
cmp -s "$b/Command.img" "$b/Command-previous.img"; check "replaced copy is byte-identical" $? 0
check "replaced copy keeps the current folder" "$(sed -n 1p "$b/Command-previous.img.boot")" os_prefix=command-b/
check "Home.img, tryboot.txt, config.txt and cmdline.txt untouched" "$(fixed)" "$before"
check "no temporary files left" "$(ls "$b" | tr '\n' ' ')" "Command-previous.img Command-previous.img.boot Command.img Command.img.boot Home.img "
check "no loop devices left" "$(losetup -nO BACK-FILE | grep -c "^$t/")" 0

if ((${#fail[@]})); then printf 'FAIL keep-previous: %s\n' "${fail[*]}"; exit 1; fi
echo "PASS keep-previous: $n checks on throwaway images"
