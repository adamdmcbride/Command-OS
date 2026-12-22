# Boot the generic Pi filesystem in QEMU

This check starts the completed image's systemd in a disposable ARM64 VM.
It checks the firmware filesystem, both Omarchy mounts, Hyprland, Plasma,
Steam, Gamescope, the session controller and the firewall. It reports the
state of the first-user service and checks both Gaming Mode units. It supplies
no password, network interface, GPU or controller. The test kernel is
Debian's ARM64 cloud kernel because the Pi firmware kernel cannot drive
the virtual disk. Physical hardware still needs a separate test.

Use an ARM64 Debian 13 builder booted with `6.12.122+deb13-cloud-arm64`
or a compatible kernel with the same drivers available as XZ modules.
Use an unmodified Debian kernel and matching module tree. The test makes
those modules available in the VM's temporary `/run` for the duration of the boot.
Keep the [builder shell](README.md) open. Set `image` to the completed
regular file. QEMU uses a temporary writable snapshot and an inherited
read-only descriptor. Run this as a regular user with sudo access.

```bash
set -euo pipefail
sudo apt-get install -y --no-install-recommends qemu-system-arm cpio
image="$work/output/command.img"
vm=$(mktemp -d "$work/boot.XXXXXXXX")
mkdir -p "$vm/rd"/{dev,sys,proc,root}
g++ -std=c++20 -O2 -Wall -Wextra -Werror -static -s builder/clean/vm-init.cpp -o "$vm/rd/init"
(
  cd "$vm/rd"
  cp -a "/lib/modules/$(uname -r)" vm-drivers
  for m in virtio_blk loop squashfs btrfs autofs4 virtio_rng vfat nls_cp437 nls_iso8859-1
  do
    modprobe --show-depends "$m"
  done | awk '$1=="insmod" && !seen[$2]++{print $2}' | while read -r file; do
    module=$(basename "$file" .xz)
    xz -dc "$file" > "$module"
    echo "/$module"
  done >vm-modules
  find . -print0 | cpio --quiet -o -0 -H newc --owner=0:0 > ../test.cpio
)
kernel=/boot/vmlinuz-$(uname -r)
test -r "$kernel"
sudo sh -ec '
  test -f "$1" && test ! -L "$1"
  exec 5<"$1"
  shift
  exec /usr/bin/setpriv --reuid="$SUDO_UID" --regid="$SUDO_GID" --clear-groups --no-new-privs -- "$@"
' sh "$image" /usr/bin/timeout -k 6 180 /usr/bin/qemu-system-aarch64 \
  -no-user-config -nodefaults -M virt,gic-version=3 -cpu max -smp 2 -m 1500 \
  -accel tcg -nic none -display none -monitor none -serial stdio -no-reboot \
  -device virtio-rng-pci -kernel "$kernel" -initrd "$vm/test.cpio" \
  -append 'console=ttyAMA0,115200 command.image-test=1 systemd.wants=command-vm-check.service systemd.show_status=1 systemd.log_target=console systemd.log_level=info systemd.default_timeout_start_sec=30s systemd.default_timeout_stop_sec=8s command.kde=1 command.omarchy=1 panic=3' \
  -add-fd fd=5,set=1 -drive if=none,id=test,file=/dev/fdset/1,format=raw,snapshot=on \
  -device virtio-blk-pci,drive=test > "$vm/serial.log" 2>&1
grep -F COMMAND_VM_MOUNTS_OK "$vm/serial.log"
grep -E 'COMMAND_VM_UNIT|Id=command-|LoadState=|ActiveState=|Power down' "$vm/serial.log"
```

Check the serial log for failed jobs. The success marker requires the
mounted files, active services and nine loaded systemd instances.
The VM checks both desktops and the KDE, Omarchy, Gaming Mode, Play and
Back switch targets. It requires both Gaming Mode instances to be inactive,
configured on tty2 and directed to the Back service on either success or
failure. It checks the packaged Gamescope, session and switch executables.
These checks do not start a game or move the foreground console. The test
service also powers off on failure, so a clean shutdown alone proves
nothing about the result. A running first-user setup and two
loaded, inactive Gaming Mode instances are expected. The VM powers off
automatically after the check. This interrupts first-user setup at the password
prompt. A SIGTERM on that unit during shutdown is expected. Do not run the test init as the host init.

## Boot failure and user data

The following disposable test needs qemu-img, qemu-io, e2fsprogs and
a trusted locally built Pi disk. Use the same shell and initramfs as
above. The original disk is read-only. A separate 96 MiB filesystem
holds the factory desktop home and a new 4 KiB random save. Mount it
at /home/steamos because SteamOS masks home.mount. The broken boot
uses a QCOW2 layer with a damaged systemd header. Check the physical
block against the actual ELF file before changing the layer.

Run in an isolated mount namespace. QEMU runs as the invoking user.
All four boots must power down. The operator selects the previous
image for the last boot. This exercises OS recovery after a failed
exec. Firmware boot counts, automatic slot selection, physical storage
loss and migration between releases need separate tests.

```bash
sudo unshare --mount --propagation private bash -s -- "$image" "$vm" <<'RECOVERY'
set -euo pipefail
disk=$1
vm=$2
test "$SUDO_UID" -gt 0
test -f "$disk" && test ! -L "$disk"
test -f "$vm/test.cpio"
test "$(stat -c %s "$disk")" = 21747466240
t=$(mktemp -d /var/tmp/recovery.XXXXXXXX)
trap 'rmdir "$t"' EXIT
mount -t tmpfs -o size=650m,mode=0700 tmpfs "$t"
trap 'cd / && umount -R "$t" && rmdir "$t"' EXIT
cd "$t"
mkdir original
touch base.raw
mount -o bind,ro "$disk" base.raw
mount -t ext4 -o loop,ro,noload,nodev,nosuid,offset=272629760,sizelimit=21474836480 base.raw original
dev=$(findmnt -n -o SOURCE --target original)
block=$(debugfs -R 'bmap /usr/lib/systemd/systemd 0' "$dev" 2>/dev/null)
[[ $block =~ ^[1-9][0-9]*$ ]]
offset=$((272629760+4096*block))
cmp -n 512 original/usr/lib/systemd/systemd base.raw 0 "$offset"
for bin in test setpriv mountpoint dd sha256sum;do test -x "original/usr/bin/$bin";done
mkfs.ext4 -q -d original/home/steamos -E root_owner=1000:1000 -F Home.img 96M
umount original
cp "$vm/test.cpio" .
chown "$SUDO_UID:$SUDO_GID" "$t" Home.img
setpriv --reuid="$SUDO_UID" --regid="$SUDO_GID" --clear-groups --no-new-privs -- env -i PATH=/usr/sbin:/usr/bin:/bin HOME="$t" TMPDIR="$t" offset="$offset" bash -seu <<'VM_RUN'
set -o pipefail
qemu-img create -f qcow2 -b base.raw -F raw bad.qcow2
qemu-io -f qcow2 -c "write -P 0 $offset 512" bad.qcow2
qemu-io -r -f qcow2 -c "read -P 0 $offset 512" bad.qcow2
run_trial(){
  local phase=$1 root=$2 fmt=$3 protection=$4 log="$1.log"
  local args="command.recovery=$phase"
  if [[ $phase == masked ]];then args="systemd.mask=command-desktop-switch@back.service";fi
  timeout -k 6 180 qemu-system-aarch64 -no-user-config -nodefaults -M virt,gic-version=3 -cpu max -smp 2 -m 1500 -accel tcg -nic none -display none -monitor none -serial stdio -no-reboot \
    -device virtio-rng-pci -kernel /boot/vmlinuz-$(uname -r) -initrd test.cpio \
    -append "console=ttyAMA0,115200 command.image-test=1 $args systemd.wants=command-vm-check.service systemd.show_status=1 systemd.log_target=console systemd.log_level=info systemd.default_timeout_start_sec=30s systemd.default_timeout_stop_sec=8s command.kde=1 command.omarchy=1 panic=3" \
    -drive if=none,id=test,file="$root",format="$fmt",snapshot=on -device virtio-blk-pci,drive=test \
    -drive if=none,id=home,file=Home.img,format=raw,readonly="$protection" -device virtio-blk-pci,drive=home,serial=COMMANDTESTHOME </dev/null > "$log" 2>&1 || { tail -6 "$log";exit 1; }
  grep -E 'COMMAND_VM|Power down|Kernel panic|command-vm-save|Failed to (mount|start)' "$log"|tail -12
  grep -q 'Power down' "$log"
  case $phase in
    broken) grep -q 'COMMAND_VM_REJECTED_INVALID_INIT' "$log" ;;
    masked) grep -qF 'COMMAND_VM_UNIT command-desktop-switch@back.service FAIL' "$log" ;;
    seed|restore)
      test "$(grep -c 'COMMAND_VM_UNIT .* OK' "$log")" = 9
      grep -q 'COMMAND_VM_MOUNTS_OK' "$log"
      return ;;
    *) exit 1 ;;
  esac
  if grep -q 'COMMAND_VM_MOUNTS_OK' "$log";then exit 1;fi
}
run_trial seed base.raw raw off
before=$(sha256sum Home.img)
run_trial broken bad.qcow2 qcow2 on
test "$before" = "$(sha256sum Home.img)"
run_trial masked base.raw raw on
test "$before" = "$(sha256sum Home.img)"
run_trial restore base.raw raw off
/usr/sbin/e2fsck -fn Home.img
get_save(){ grep -Eo '[0-9a-f]{64}  /home/steamos/command-vm-save' "$1.log"; }
a=$(get_save seed)
b=$(get_save restore)
test -n "$a" && test "$a" = "$b" || exit 1
echo "RECOVERED $b"

VM_RUN
RECOVERY
```

The restored desktop account must own and read the original save and
have an executable factory launcher. The entire home volume must match
across both failure tests. The second masks the Back service for one boot
using the VM kernel command line. It must fail the unit check without a
mount success marker, even though systemd can load both Gaming Mode
instances. The final offline filesystem check
and matching save digest are required for the RECOVERED line.
