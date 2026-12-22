# Side-by-side boardup1 boot model

**Offline only.** This is a way to test the exact [boardup1](../README.md)
kernel without removing existing boot files. Neither the boot defaults nor
the installed drivers read this directory. Keep the complete original
package. The model requires the exact existing r28 archive, in the exact
order below.

## What fits

| Item | Bytes newly allocated before rounding |
| --- | ---: |
| Existing r28 initrd.gz on the boot FAT | 0 |
| Unchanged boardup1 kernel8.img | 27,280,030 |
| Additional compressed module indexes | 134,460 |
| Total | 27,414,490 |
| Remaining from the recorded 32,458,752 free bytes | 5,044,262 |

The original full pair would have required 39,988,379 bytes. The estimate
above excludes allocation rounding, directory and selector space, and any
temporary copies. Check free space again for a real plan. The separate
module tree belongs on the Command root filesystem. Preserve the current
module tree and verify the candidate's 137 files, 123 release and signature
markers and package identity there. The supplement contains no loadable
modules. Do not deploy the test root, disk images, probe or concatenated file.

[Raspberry Pi firmware documentation](https://www.raspberrypi.com/documentation/computers/config_txt.html#initramfs)
describes comma-separated startup archives on newer firmware.
[Linux's initramfs format](https://www.kernel.org/doc/html/latest/driver-api/early-userspace/buffer-format.html)
permits multiple gzip members containing newc archives. This test models
the combined byte stream handed to Linux. It does not exercise Pi firmware.
Verify the actual bootloader supports both files, the effective paths after
os_prefix, the 80-character line budget, existing DTBs and matching command
line. Missing or ignored second file is a boot risk.

## Required inputs

All digests are SHA-256. Require trusted copies before processing. The Rust
parser compares structure and bytes. It cannot authenticate the inputs.

| Input or output | SHA-256 |
| --- | --- |
| Stock r28 package manifest | `cfba644e8a2de14b8861f0c96d9af69f8148b69a542ea22b24f600de3602d1ca` |
| Stock initrd.gz | `c7a7b54594c0e9ff4b00da7b53bc4884ee74aa2dc19bb12a0d0fae6841070a40` |
| Ready package manifest | `323e65af41d705ca92440c6c89fdbccc018d1600d77d4e606e5d4a585d2332a9` |
| Ready kernel8.img | `a32aba7e7c83819e5f499ad78da151ac5b68f4533c101c7bc097febc48dea895` |
| Ready initrd.gz | `a79730a1e557f2f83a16f86100582aa7f9343ab5e028f79e8e7006652398949c` |
| Ready modules.tar.zst | `ce2c9e8a0e142c484ab7555b86833202ce1cfc1227dc43eaf33cd4fa68aa8034` |
| Raw supplement | `b8d9001607a6d7ffd2b65102521c64f1e2d12fab3b2e7b1c298c189ecbcdc11f` |
| Supplement compressed with GNU gzip | `15058ce613fb473ff051ca0ee6f710a7d14a4efc2ed3f845a1b1713ef4a9df10` |
| Stock gzip followed by supplement gzip | `2d476c9037f4d77e1e2def301ae07afa91f6c859aad0e9db67b28c6db0a6522c` |

Use a fresh empty working directory on the M5 ARM64 Linux builder with
absolute paths S (pkg-r28), P (ready) and D (this source directory).
Use Rust 1.85.1, GNU gzip, GNU cpio, G++ 14, e2fsprogs and QEMU system
emulation. Follow the shared build lock and quiet period before running.

```bash
set -euo pipefail
(cd "$D"; sha256sum -c SHA256SUMS)
(cd "$S"; echo 'cfba644e8a2de14b8861f0c96d9af69f8148b69a542ea22b24f600de3602d1ca  SHA256SUMS' | sha256sum -c -; sha256sum -c SHA256SUMS)
(cd "$P"; echo '323e65af41d705ca92440c6c89fdbccc018d1600d77d4e606e5d4a585d2332a9  SHA256SUMS' | sha256sum -c -; sha256sum -c SHA256SUMS)
gzip -dc "$S/initrd.gz" >stock
gzip -dc "$P/initrd.gz" >ready
rustc -Dwarnings --edition=2021 -O "$D/pair.rs" -o pair
./pair stock ready >indexes
rustc -Dwarnings --edition=2021 --test -O "$D/pair.rs" -o check
./check --show-output >check.log 2>&1
grep NEGATIVE_PASS check.log
gzip -n -9 <indexes >second.gz
echo '15058ce613fb473ff051ca0ee6f710a7d14a4efc2ed3f845a1b1713ef4a9df10  second.gz' | sha256sum -c -
cat "$S/initrd.gz" second.gz >combined
echo '2d476c9037f4d77e1e2def301ae07afa91f6c859aad0e9db67b28c6db0a6522c  combined' | sha256sum -c -
gzip -dc combined | cmp - <(cat stock indexes)
```

## Verification limits

The first parser refused the 265-name BusyBox hardlink group. The revised
version checks the whole membership, link counts and the single data-bearing
entry. It checks common contents, modes, ownership, link counts and device
numbers, while ignoring archive inode numbers, containing device IDs and
timestamps. The kernel disables CONFIG_INITRAMFS_PRESERVE_MTIME. All 427
common entries matched. The new directory and 14 index files come directly
from ready. The assembled tree contains all 442 required entries and keeps
the old 15 r28 entries. No udev, watchdog, storage or USB files were removed.

An earlier check allowed an altered owner on an added entry. The checker
now requires each index to match its counterpart under the original
release, including owner and mode. The only payload difference permitted
is the exact boardup1 suffix in the batman_adv version field inside
modules.builtin.modinfo. The regression test changes modes, owners, data,
release paths and hardlink membership one at a time. It also passes a
truncated image, swaps the two inputs and tries using the base twice.

The first QEMU series reached the premount prompt and tested 11 modules with
an appended module archive. A separate rehearsal used the actual carrier
hook and QEMU virtio, a synthetic outer ext4 partition and a nested
Command.img. It checked the root partition identity and ran the filesystem
check, verified 20 early hashes and tested built-in driver lookups. After
switching root, the test PID 1 verified 137 module files, loaded 11 modules
including uas, and powered off. Omitting the second archive left the
boardup1 directory absent in the control. QEMU reported a missing wireless
regulatory database as in the original diskless smoke test. No wireless,
desktop, firmware, physical media or GPU behavior is inferred.

Before physical review, independently preserve and rehearse restoring the
original boot selectors, verify default startup and an independent recovery
path for failures before userspace, and review the actual root module
placement. The later userspace timer cannot recover an early startup stall.
No boot changes, cleanup or operator dispatch are part of this test.

## Rehearse the synthetic root switch

Continue in the new working directory. These commands create only file-backed
virtual disks. Use the test init only on QEMU virt with no network. The root
probe must never be installed on a real system. The outer disk is opened
in snapshot mode.

```bash
export PATH=/usr/sbin:/sbin:$PATH
command -v mke2fs
T=$PWD
rustc --edition=2021 -O -Dwarnings "$D/disk.rs" -o disk
mkdir -p root/{etc,dev,sys,proc,run,tmp,usr/{bin,sbin,lib/modules}} carrier/var/lib/command-os/dual-boot/logs
ln -s usr/lib root/lib
ln -s usr/sbin root/sbin
ln -s usr/bin root/bin
touch root/etc/fstab root/synthetic-root
g++ -std=c++17 -O2 -static -Wall -Wextra -Werror "$D/probe.cpp" -o root/usr/sbin/init
for exe in /usr/sbin/modprobe /usr/bin/sha256sum; do
 cp -L "$exe" "root$exe"
 for so in $(ldd "$exe"|awk '$1~/^\//{print $1} $3~/^\//{print $3}'); do
  mkdir -p "root$(dirname "$so")"
  cp -L "$so" "root$so"
 done
done
tar --zstd -xf "$P/modules.tar.zst" -C root/usr/lib/modules
rel=$(cat "$P/release")
(cd "root/usr/lib/modules/$rel";sha256sum --quiet -c "$D/modules.sha";find . -type f |LC_ALL=C sort |xargs sha256sum) >root/modules.sha
test "$(wc -l <root/modules.sha)" = 137
mkdir early
(cd early;gzip -dc "$P/initrd.gz" |cpio -id --no-absolute-filenames 'usr/lib/modules/*' 'scripts/local-top/command-disk' 'usr/sbin/command-losetup' 'usr/lib/udev/hwdb.bin' 'usr/lib/aarch64-linux-gnu/libcrypto.so.3' 'usr/lib/udev/rules.d/60-persistent-storage.rules' 'usr/bin/udevadm';find usr scripts -type f |LC_ALL=C sort|xargs sha256sum) >root/early.sha
test "$(wc -l <root/early.sha)" = 20
cp root/early.sha "./carrier.early"
mke2fs -q -t ext4 -F -b 4096 -d root fixture.ext4 24576
./disk inner
mv Command.img carrier/var/lib/command-os/dual-boot/
rm fixture.ext4
mke2fs -q -t ext4 -F -b 4096 -d carrier fixture.ext4 40960
./disk outer
cmp combined <(cat "$S/initrd.gz" second.gz)
echo '2d476c9037f4d77e1e2def301ae07afa91f6c859aad0e9db67b28c6db0a6522c  combined'|sha256sum -c -
boot(){
 local log=./carrier-$1.console
 local init=$2
 local point=$3
 local pid i
 mkfifo "$1.fifo"
 exec 3<>"$1.fifo"
 timeout --kill-after=3s 120s qemu-system-aarch64 -machine virt,gic-version=2 -cpu cortex-a76 -accel tcg,thread=multi -smp 2 -m 1536 -nodefaults -nographic -serial stdio -monitor none -no-reboot -nic none -kernel "$P/kernel8.img" -initrd "$init" -drive if=none,id=outer,format=raw,snapshot=on,file="$T/carrier.img" -device virtio-blk-pci,drive=outer -append "console=ttyAMA0 rdinit=/init command.carrier=6a352280-01 command.synthetic=bootpair1 root=PARTUUID=434d4435-02 rootfstype=ext4 ro break=$point" <&3 >"$log" 2>&1 &
 pid=$!
 for i in $(seq 1 90); do
    if grep -Fq '(initramfs)' "$log"; then break;fi
    kill -0 "$pid" 2>/dev/null || break
    sleep 1
 done
 if [ "$point" = bottom ]; then
    printf '/root/sbin/init early && exit\npoweroff -f\n' >&3
 else
    printf 'test ! -d /lib/modules/$(uname -r) && echo ABSENT_$(uname -m)\npoweroff -f\n' >&3
 fi
 wait "$pid" || { tail -12 "$log";return 1; }
 exec 3>&-
 tail -17 "$log"
 grep -q 'reboot: Power down' "$log"
 if grep -iE 'warning:|Oops:|BUG:|Kernel panic|Call trace:|verification failed|Unknown symbol|invalid module format|initramfs unpacking failed' "$log";then return 1;fi
 if [ "$point" = bottom ];then
  grep -q '^EARLY_INDEX_PASS' "$log"
  grep -q '^ROOT_FILES_PASS 137' "$log"
  grep -q 'Verified embedded Command partition /dev/loop' "$log"
  test "$(grep -c '^ROOT_LOAD ' "$log")" = 11
  grep -q '^SYNTHETIC_ROOT_PASS' "$log"
 else
  grep -q '^ABSENT_aarch64' "$log"
 fi
 echo "BOOT_PASS $1"
}
boot missing "$S/initrd.gz" premount
boot joined combined bottom
```
