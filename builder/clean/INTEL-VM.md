# Intel NVMe boot and fallback rehearsal

## Full Intel root filesystems

Choose `intel-recovery` in the [image workflow](../../.github/workflows/images.yml)
to build the complete Intel image with Arch multilib and run the
[unprivileged recovery test](intel-recovery.cpp). The test uses two copies
of the same build with different root UUIDs. It boots the original kernel,
initramfs and EFI loader, substituting a test PID 1 on the disposable copies.
The guest verifies its root device, OS identity, desktop files and access
to a shared test home. The host checks both saves after fallback and
recomputes the hash of the original disk. No network, real device, user
home, Steam credentials or host boot entries are used.

To run separately on a Linux x86-64 builder, use an absolute path to a
completed image and a scratch filesystem with 44 GiB free. Install QEMU
x86, OVMF 4M, mtools, e2fsprogs, util-linux and static C++ libraries.
Run as an ordinary user from the repository root.

```bash
g++ -std=c++20 -O2 -Wall -Wextra -Werror -static -s builder/clean/intel-boot-test.cpp -o "$work/test-init"
g++ -std=c++20 -O2 -Wall -Wextra -Werror builder/clean/intel-recovery.cpp -o "$work/recovery"
"$work/recovery" "$image" "$work/test-init" /usr/share/OVMF "$work/boot-test"
```

This covers a rejected boot and fallback between two full filesystems.
It does not exercise a systemd desktop, different kernel generations,
lost media or the installed Mac boot manager.

The [public SteamOS 3.9.10 run](https://github.com/adamdmcbride/Command-OS/actions/runs/51892445890)
passed all three boots. Firmware returned to the baseline root after
consuming the trial entry. UID 1000 retained read and write access to
both 4 KiB files. The original disk passed its final checksum.

| Test file | Created during | SHA-256 at creation and after fallback |
| --- | --- | --- |
| `save.bin` | Baseline | `b940886a4f8d237bc3d4a33618b2957d3e44018ac89cb0336f566346e272630b` |
| `recent.bin` | Rejected trial | `45153183a985fe6e954800fa4334a00d0576d9cae748f2524cbc4b3bdc489a16` |

## Minimal fixture roots

This test uses the public SteamOS root, the builder's production `initramfs`,
`partition` and `firmware` functions, and two small test roots. It runs the
vendor kernel, mkinitcpio, OVMF and systemd-boot under x86-64 QEMU. The
fixture adds one trial entry after a successful baseline boot. Its PID 1
records a rejection and powers off without blessing the entry. On the next
power-on, systemd-boot must choose the original entry without operator help.
The original root is on NVMe. The candidate uses its own ext4 device and
UUID. A third ext4 disk holds the user home across all boots. On the first
boot, UID 1000 creates a random save. On the candidate, the same UID checks
access to that file and creates a second save. Both must remain accessible
after fallback with the same hashes. Root-specific marker files, device
numbers and kernel arguments establish the switch in each direction.

Use a trusted checkout in a disposable Linux builder. Follow the
[build instructions](README.md) through `fetch intel` to populate
`$work/cache/intel/root.img`. Run from the checkout root with an absolute
`work` path, no commas, a private workspace, Btrfs and ext4 loop mounts,
and about 6 GiB free RAM. Besides the standard builder tools, install
QEMU x86 system emulation with TCG, OVMF, GNU cpio, zstd, util-linux,
mtools and static C++ libraries. Supply a matching pair of non-Secure
Boot OVMF 4M files. Adjust their path and names below for the host.
On ARM64 use `cxx=x86_64-linux-gnu-g++` with its static target libraries.
The host disk helper always uses the native compiler.

Use a normal user with sudo for the private mount namespace. QEMU runs as
the original user with no NIC. The source stays read-only. All VM writes,
including the sparse GPT disk and NVRAM, are in a temporary RAM filesystem
that disappears when the namespace exits. No host firmware is updated.

```bash
set -euo pipefail
vm=$(mktemp -d "$work/intel-vm.XXXXXXXX")
mkdir "$vm/ram"
cxx=${cxx:-g++}
flags=(-std=c++20 -O2 -Wall -Wextra -Werror)
"$cxx" "${flags[@]}" -static -s builder/clean/intel-boot-test.cpp -o "$vm/init"
g++ "${flags[@]}" builder/clean/intel-boot-disk.cpp -o "$vm/disk"
sudo unshare --mount --propagation private bash -s -- "$work/cache/intel/root.img" "$vm" /usr/share/OVMF <<'VM'
set -euo pipefail
img=$1
vm=$2
ovmf=$3
[[ $SUDO_UID -gt 0 && $img = /* && -f $img && ! -L $img && $img != *,* ]]
[[ $vm = /* && $vm != *,* && $ovmf = /* && $ovmf != *,* ]]
[[ $(sha256sum <"$img" | cut -c1-64) = bef2ee825c04bcad71f6b50feb9c7e663baf66f9bfce20350d7314102f3db92f ]]
cd "$vm"
mount -t tmpfs -o size=2100m,mode=755 tmpfs ram
cd ram
w=$PWD
mkdir inputs rd vendor
v=$w/vendor
mount -o loop,ro,nodev,nosuid,noexec,rescue=nologreplay,subvolid=5 "$img" "$v"
install -m 0755 ../init rd/init
touch rd/intel-fixture
zstd -dc "$v"/usr/lib/modules/*/kernel/fs/overlayfs/overlay.ko.zst >rd/overlay.ko
(cd rd; find . -print0 | cpio -o -0 --quiet -H newc --owner=0:0) >boot.cpio
install -m 0644 "$v/boot/vmlinuz-linux-neptune-72" inputs/linux
install -m 0644 "$v/usr/lib/systemd/boot/efi/systemd-bootx64.efi" inputs/bootx64.efi
cp rd/init inputs/init
umount "$v"
install -d -m 0700 -o "$SUDO_UID" -g "$SUDO_GID" scratch
usercmd(){
  setpriv --reuid="$SUDO_UID" --regid="$SUDO_GID" --clear-groups --no-new-privs -- \
    env -i HOME="$w/scratch" TMPDIR="$w/scratch" PATH=/usr/sbin:/usr/bin:/bin "$@"
}
usercmd truncate -s 192M scratch/output
usercmd mkfs.ext4 -q -F scratch/output
qemu=(qemu-system-x86_64 -nodefaults -no-user-config -M q35 -accel tcg -cpu max
      -smp 2 -nic none -display none -monitor none -serial stdio -no-reboot -device virtio-rng-pci)
usercmd timeout -k 6 900 "${qemu[@]}" -m 2600 -kernel inputs/linux -initrd boot.cpio \
  -append "console=ttyS0,115200 command.test=intel-build panic=2" \
  -drive if=none,id=source,file="$img",format=raw,readonly=on -device virtio-blk-pci,drive=source \
  -drive if=none,id=result,file=scratch/output,format=raw \
  -device virtio-blk-pci,drive=result,serial=COMMANDTESTBOOT </dev/null | tee build.log
grep -q COMMAND_INTEL_INITRAMFS_OK build.log
mount -o loop,ro,noload,nodev,nosuid,noexec scratch/output "$v"
install -m 0644 "$v"/command-initramfs.img inputs/command-initramfs.img
umount "$v"
usercmd cp "$ovmf/OVMF_VARS_4M.fd" scratch/nvram.fd
usercmd ../disk inputs scratch/layout
boot(){
  local label=$1
  usercmd timeout -k 4 135 "${qemu[@]}" -m 1850 -device VGA \
    -drive if=pflash,unit=0,format=raw,readonly=on,file="$ovmf/OVMF_CODE_4M.fd" \
    -drive if=pflash,unit=1,format=raw,file=scratch/nvram.fd \
    -drive if=none,id=disk,format=raw,file=scratch/layout/test.img -device nvme,drive=disk,serial=COMMANDTESTBOOT \
    -drive if=none,id=trial,format=raw,file=scratch/layout/trial.img -device virtio-blk-pci,drive=trial,serial=COMMANDTESTNEXT \
    -drive if=none,id=home,format=raw,file=scratch/layout/home.img -device virtio-blk-pci,drive=home,serial=COMMANDTESTHOME \
    </dev/null >"$label.log" 2>&1
  if [[ $label = trial ]]; then
    mount -o loop,ro,noload,noexec,nosuid,nodev scratch/layout/trial.img "$v"
    test -f "$v/trial-only" && test ! -e "$v/boot-ok" || exit 1
  else
    mount -o loop,ro,noload,noexec,nosuid,nodev,offset=272629760,sizelimit=21474836480 scratch/layout/test.img "$v"
    test ! -e "$v/trial-only"
    test ! -e "$v/trial-rejected"
  fi
  mount -o loop,ro,noload,noexec,nosuid,nodev scratch/layout/home.img "$v/home"
}
detach(){
  umount "$v/home"
  umount "$v"
}
esp=scratch/layout/test.img@@4194304
boot baseline
grep -F "root=UUID=$(cat scratch/layout/uuid) " "$v/boot-ok"
save=$v/home/deck/Games/save.bin
test "$(stat -c %u:%g:%s "$save")" = 1000:1000:4096
original=$(sha256sum "$save")
echo "BASELINE $original"
recent=$v/home/deck/Games/recent.bin
test ! -e "$recent"
detach
usercmd mcopy -o -i "$esp" scratch/layout/loader.conf ::/loader/loader.conf
usercmd mcopy -i "$esp" scratch/layout/command-trial+1.conf ::/loader/entries/
boot trial
usercmd mdir -b -i "$esp" ::/loader/entries/
grep -F "root=UUID=$(cat scratch/layout/trial-uuid) " "$v/trial-rejected" | grep -F 'command.test=reject'
test "$(stat -c %u:%g:%s "$recent")" = 1000:1000:4096
second=$(sha256sum "$recent")
echo "TRIAL $second"
test ! -e "$v/restore-ok"
test "$original" = "$(sha256sum "$save")"
detach
usercmd mdir -b -i "$esp" ::/loader/entries/ |grep -F 'command-trial+0-1.conf'
boot rollback
cmp "$v/boot-ok" "$v/restore-ok"
test "$original" = "$(sha256sum "$save")"
test "$second" = "$(sha256sum "$recent")"
echo "RESTORED $original"
echo "RESTORED $second"
detach
echo INTEL_NVME_FALLBACK_OK
VM
```

## Results on 21 December 2026

Two initial single-root runs at `19e04fc3` on an ARM64 Linux host reached
`INTEL_NVME_FALLBACK_OK`.
Each generated the initramfs inside SteamOS 3.9.8 and booted Neptune
7.2.15 three times through the same virtual NVMe disk. Both trials
consumed their single attempt. The recovered entry matched the baseline
command line and the 4096-byte save retained its digest and user access.

| Root UUID | Save SHA-256 before trial and after recovery |
| --- | --- |
| `2ed79faf-bfbe-4c9c-af71-b871505a679f` | `1224865cc8d1f6d8b5b4500749abdafa990a8c0e7e128b5ef001aab1924258b2` |
| `cb9f6efc-08d9-4be2-9db8-831d8c7af931` | `99b100b74ab01007eb3304291647b195f130dac5843bf983cf7a1071e2acbe3f` |

The separate-root run above also reached `INTEL_NVME_FALLBACK_OK`.
It booted `fd4f2954-416a-4784-8b2d-35d2abf06850`, selected
`c46da20a-011f-491b-a6a1-ce2799a45a31` once and returned to the first
UUID. The firmware partition contained `command-trial+0-1.conf` after
the rejected boot. Both user saves matched after recovery.

| Created on | SHA-256 at creation and after recovery |
| --- | --- |
| Original root | `fb32160bbc623f599f81e34929b498bd79a302cbf08755ad62e5a7363964b55f` |
| Trial root | `fb252bbd1ff64aa13793b43ae612184b1d01730d99aab49ee654277611cdc8b4` |

The separate-root rehearsal still shares a kernel and initramfs. It
tests boot selection after a controlled rejection. It does not repair
corrupted media, exercise a full desktop image or qualify physical Mac
firmware, HSW14 or an installed boot manager. The fixture's extra entry,
test init and additional volumes are absent from production images.
