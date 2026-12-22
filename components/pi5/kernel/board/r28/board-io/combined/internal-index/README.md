# Pi 5 r28 with built-in startup indexes

This is a private alternative to [the split archive](../split-initrd/README.md).
It uses one unchanged external startup file. No boot selector or installation
step is included. The kernel, module tree and release are distinct from
boardup1, even though both use the same three patches.

Linux unpacks its [built-in filesystem before the external archive](https://docs.kernel.org/filesystems/ramfs-rootfs-initramfs.html#external-initramfs-images).
The r28 external archive supplies the original init, disk, udev and recovery
paths. The generated internal list retains the default /dev, /dev/console
and /root, adds the three parent directories, the new release directory
and 14 module index files. The two releases use different directories.
Do not enable INITRAMFS_FORCE. The full signed modules must still be present
on the real root under the new release name.

## Inputs and checks

Use the [combined build](../README.md) and [validated split inputs](../split-initrd/README.md).
The generator accepts only the reviewed raw supplement after the digest
check. It changes one version byte in modules.builtin.modinfo, preserving
the other bytes and all file ownership and modes. Compare the result
against the compiled modules.builtin and modules.builtin.modinfo. Verify
the original archive is the expected c7a7b545 image again before use.

The independent Rust checker implements the required patch and merged
config checks discussed in the [Armada review](../../../../../../../../reports/design/armada-command-os-2026-12-20.md).
It replays the exact three pinned patches in memory, validates the result
against the patched filesystem, and checks the whole new config against
the boardup1 config with only the reviewed changes. The four pre-existing
line adjustments in USERPTR are -17 and -17 in v3d_drv.c and -3 and -12 in
v3d_drv.h. The checker compares actual context at these positions. Patch
success alone would allow other offsets.

## Reproduce on an isolated ARM64 Linux builder

Use a plain r28 tree without old .rej files. Follow the repository build and storage rules. Use a new writable directory
for W and absolute paths. K is the pristine r28 Linux tree. D is this source
directory. J is the checked boardup1 inputs folder, containing base.sha,
gpu.sha, userptr.patch, board.patch, joint.patch, command_io.rs and
ready/config and old.mode. S is the pinned r28 package. RAW is the validated uncompressed
supplement made by the split test. Use Clang 19, G++ 14 and Rust 1.85.1.
Allow enough private memory for the source copy, build, modules and link.
Keep all generated files outside the repository.

```bash
set -euo pipefail
(cd "$D"; sha256sum -c SHA256SUMS)
cd "$W"
umask 022
echo "b8d9001607a6d7ffd2b65102521c64f1e2d12fab3b2e7b1c298c189ecbcdc11f  $RAW" | sha256sum -c -
(cd "$S";echo 'cfba644e8a2de14b8861f0c96d9af69f8148b69a542ea22b24f600de3602d1ca  SHA256SUMS'|sha256sum -c -;sha256sum -c SHA256SUMS)
(cd "$K";sha256sum -c "$J/base.sha" "$J/gpu.sha")
export KBUILD_BUILD_USER=command KBUILD_BUILD_HOST=pi5-arm64 KBUILD_BUILD_TIMESTAMP='Sun Dec 20 00:00:00 UTC 2026'
test ! -e linux && test ! -e out || exit 1
cp -a "$K" linux
mkdir out
for f in userptr board joint; do patch -d linux --batch --forward --fuzz=0 -p1 <"$J/$f.patch"; done
test ! -e linux/lib/command_io.rs
cp "$J/command_io.rs" linux/lib/
cd out
rustc --edition=2021 -Dwarnings -O "$D/provenance.rs" -o verify
rustc --edition=2021 -Dwarnings -O "$D/inner.rs" -o create
cat ../linux/usr/default_cpio_list >board.list
./create "$RAW" >>board.list
sed 's/-r28-boardup1"/-r28-boardup2"/;s|CONFIG_INITRAMFS_SOURCE=""|CONFIG_INITRAMFS_SOURCE="board.list"|' "$J/ready/config" >.config
../linux/scripts/config --file .config -d INITRAMFS_COMPRESSION_GZIP -e INITRAMFS_COMPRESSION_NONE -d INITRAMFS_FORCE
args=(-s -C "$W/linux" O="$W/out" ARCH=arm64 LLVM=-19 KCFLAGS=-mtune=cortex-a76)
make "${args[@]}" olddefconfig
./verify "$J" "$K" "$W/linux" .config
make "${args[@]}" -j8 W=1 drivers/gpu/drm/v3d/ drivers/usb/host/xhci-ring.o
make "${args[@]}" -j8 Image.gz dtbs modules
bash ../linux/scripts/extract-ikconfig arch/arm64/boot/Image.gz >embedded.config
cmp embedded.config .config
./verify "$J" "$K" "$W/linux" embedded.config
cmp usr/initramfs_inc_data usr/initramfs_data.cpio
cmp modules.builtin embedded/modules.builtin
cmp modules.builtin.modinfo embedded/modules.builtin.modinfo
make "${args[@]}" -j8 INSTALL_MOD_PATH="$W/stage" INSTALL_MOD_STRIP=1 modules_install
tag=$(cat include/config/kernel.release)
P=$W/payload
mkdir "$P"
cp .config "$P/config"
cp arch/arm64/boot/Image.gz "$P/kernel8.img"
cp include/config/kernel.release "$P/release"
cp usr/initramfs_inc_data "$P/early.cpio"
cp board.list modules.builtin modules.builtin.modinfo arch/arm64/boot/dts/broadcom/bcm2712{,-d}-rpi-5-b.dtb "$P/"
for f in source build; do
  p="$W/stage/lib/modules/$tag/$f"
  if test -L "$p"; then unlink "$p"; fi
done
depmod -b "$W/stage" "$tag"
tar --sort=name --mtime=@0 --owner=0 --group=0 -C "$W/stage/lib/modules" -cf - "$tag" | zstd -T2 -5 -q -o "$P/modules.tar.zst"
(cd "$P"; sha256sum * >files.sha)
cd "$W/linux"
cmp lib/command_io.rs "$J/command_io.rs"
rm lib/command_io.rs
for f in joint board userptr; do patch -R --batch --fuzz=0 -p1 <"$J/$f.patch"; done
sha256sum -c "$J/base.sha" "$J/gpu.sha"
```

The build signs modules with its own generated identity. Do not distribute
signing inputs or mix binaries across builds. Preserve each build's hashes
and test each kernel with its own module set. The raw compiled device
trees are for comparison only. Applying the existing HVS direct-display
adjustment to disposable copies must reproduce both pinned r28 device
trees already on the volume. Do not replace either one.

## Stock, candidate and rollback rehearsal

Use a new private temporary directory T on the ARM64 builder, with no
mounts inside it. Set A to a new receipt directory outside it. Keep K, S,
D, J, RAW and P from above. The installed stock tree's sorted file mode
inventory is J/old.mode. Use QEMU TCG, no networking and disposable
virtio images only. This uses the r28 carrier script and stock external
archive in every boot. The test init is confined to the synthetic root.
The additional disk helper is from the split test. A wrong release
must stop before accepting any startup or root results.

```bash
set -euo pipefail
umask 022
cd "$T"
mkdir "$A"
(cd "$P"; sha256sum --quiet -c files.sha)
tag=$(cat "$P/release")
base=$(cat "$S/release")
test "$tag" = "$base-boardup2"
test "$base" = '7.4.0-rc6-command-pi5-r28'
gzip -t "$P/kernel8.img"
test "$(stat -c %s "$P/kernel8.img")" -lt 28000000
for tree in bcm2712-rpi-5-b.dtb bcm2712-d-rpi-5-b.dtb;do
 cp "$P/$tree" tmp.dtb
 hvs="$(fdtget tmp.dtb /__symbols__ hvs)"
 test "$hvs" = /hvs@107c580000
 test "$(fdtget tmp.dtb "$hvs" iommus)" = "$(fdtget tmp.dtb /axi/iommu@1000005200 phandle)"
 fdtput -d tmp.dtb "$hvs" iommus
 cmp tmp.dtb "$S/$tree"
done
echo DTB_PASS
cp "$D/inner.rs" ./inner.rs
rustc --edition=2021 -Dwarnings -O inner.rs -o create
cp "$RAW" entries
echo 'b8d9001607a6d7ffd2b65102521c64f1e2d12fab3b2e7b1c298c189ecbcdc11f  entries'|sha256sum -c -
cat "$K/usr/default_cpio_list" >record
./create entries >>record
cmp record "$P/board.list"
cmp embedded/modules.builtin "$P/modules.builtin"
cmp embedded/modules.builtin.modinfo "$P/modules.builtin.modinfo"
mkdir early
(cd early;cpio --quiet -id 'usr/lib/modules/*' <"$P/early.cpio";find usr -type f|LC_ALL=C sort |xargs sha256sum) >added.sha
test "$(wc -l <added.sha)" = 14
diff -r embedded "early/usr/lib/modules/$tag"
echo IDENTITY_PASS
mkdir -p root/{etc,dev,sys,proc,run,tmp,usr/{bin,sbin,lib/modules}} carrier/var/lib/command-os/dual-boot/logs
ln -s usr/lib root/lib
ln -s usr/sbin root/sbin
ln -s usr/bin root/bin
touch root/etc/fstab root/synthetic-root
rustc -O --edition=2021 -Dwarnings "$D/../split-initrd/disk.rs" -o disk
g++ -std=c++17 -O2 -static -Wall -Wextra -Werror "$D/switch.cpp" -o root/usr/sbin/init
if ./root/usr/sbin/init early;then exit 99;else test $? -eq 64;fi
for exe in /usr/sbin/modprobe /usr/bin/sha256sum; do
 cp -L "$exe" "root$exe"
 for so in $(ldd "$exe"|awk '$1~/^\//{print $1} $3~/^\//{print $3}'); do
  mkdir -p "root$(dirname "$so")"
  cp -L "$so" "root$so"
 done
done
for src in "$S" "$P";do
 tar --zstd -xf "$src/modules.tar.zst" -C root/usr/lib/modules
 rel=$(cat "$src/release")
 (
 cd root/usr/lib/modules/"$rel"
 test -z "$(find . ! -type f ! -type d -print -quit)"
 find . -printf '%P %y %m\n'|LC_ALL=C sort |cmp - "$J/old.mode"
 find . -type f -name '*.ko' | LC_ALL=C sort >"$A/$rel.ko"
 test "$(wc -l <"$A/$rel.ko")" = 123
 while read -r m;do
  test "$(modinfo -F vermagic "$m"|cut -d' ' -f1)" = "$rel"
  test -n "$(modinfo -F signer "$m")"
 done <"$A/$rel.ko"
 find . -type f|LC_ALL=C sort|xargs sha256sum >"$A/$rel.sha"
 test "$(wc -l <"$A/$rel.sha")" = 137
 )
done
cmp "$A/$tag.ko" "$A/$base.ko"
(cd root/usr/lib/modules;find . -type f |LC_ALL=C sort|xargs sha256sum) >root/modules.sha
test "$(wc -l <root/modules.sha)" = 274
echo BOTH_TREES_PASS
mkdir stock
(cd stock;gzip -dc "$S/initrd.gz" |cpio -id --no-absolute-filenames 'usr/lib/modules/*' 'scripts/local-top/command-disk' 'usr/sbin/command-losetup' 'usr/lib/udev/hwdb.bin' 'usr/lib/aarch64-linux-gnu/libcrypto.so.3' 'usr/lib/udev/rules.d/60-persistent-storage.rules' 'usr/bin/udevadm';find usr scripts -type f |LC_ALL=C sort|xargs sha256sum) >root/stock.sha
test "$(wc -l <root/stock.sha)" = 20
cp added.sha root/
cp root/*.sha "$A/"
mke2fs -q -t ext4 -F -b 4096 -d root fixture.ext4 24576
./disk inner
mv Command.img carrier/var/lib/command-os/dual-boot/
rm fixture.ext4
mke2fs -q -t ext4 -F -b 4096 -d carrier fixture.ext4 40960
./disk outer
sha256sum carrier.img >before.sha
boot(){
 local log=$A/$1.console
 local image=$2
 local expected=$3
 local count=$4
 local pid i
 mkfifo "$1.fifo"
 exec 3<>"$1.fifo"
 timeout --kill-after=3s 120s qemu-system-aarch64 -machine virt,gic-version=2 -cpu cortex-a76 -accel tcg,thread=multi -smp 2 -m 1536 -nodefaults -nographic -serial stdio -monitor none -no-reboot -nic none -kernel "$image" -initrd "$S/initrd.gz" -drive if=none,id=outer,format=raw,snapshot=on,file="$T/carrier.img" -device virtio-blk-pci,drive=outer -append "console=ttyAMA0 rdinit=/init command.carrier=6a352280-01 command.synthetic=internal2 command.expect=$expected root=PARTUUID=434d4435-02 rootfstype=ext4 ro break=bottom" <&3 >"$log" 2>&1 &
 pid=$!
 for i in $(seq 1 90); do
    if grep -Fq '(initramfs)' "$log"; then break;fi
    kill -0 "$pid" 2>/dev/null || break
    sleep 1
 done
 printf '/root/sbin/init early && exit || echo REFUSED_$?; poweroff -f\n' >&3
 wait "$pid" || { tail -12 "$log";return 1; }
 exec 3>&-
 tail -17 "$log"
 grep -q 'reboot: Power down' "$log"
 if grep -iE 'warning:|Oops:|BUG:|Kernel panic|Call trace:|verification failed|Unknown symbol|invalid module format|initramfs unpacking failed|LOAD_FAIL|SYNTHETIC_ROOT_FAIL' "$log";then return 1;fi
 grep -Fq 'Verified embedded Command partition /dev/loop0p2' "$log"
 if [ "$count" = 0 ];then
   if grep -E 'EARLY_INDEX_PASS|ROOT_FILES_PASS|SYNTHETIC_ROOT_PASS' "$log";then return 1;fi
   grep -q '^REFUSED_64' "$log"
 else
   grep -Fq "EARLY_INDEX_PASS $expected $count" "$log"
   grep -Fq "ROOT_FILES_PASS $expected 274" "$log"
   test "$(grep -c '^ROOT_LOAD ' "$log")" = 11
   grep -q '^SYNTHETIC_ROOT_PASS' "$log"
 fi
 sha256sum -c before.sha
 echo "BOOT_PASS $1"
}
boot before "$S/kernel8.img" "$base" 20
boot trial "$P/kernel8.img" "$tag" 34
boot after "$S/kernel8.img" "$base" 20
boot wrong "$S/kernel8.img" "$tag" 0
(cd "$P";sha256sum --quiet -c files.sha)
echo HANDOFF_PASS
```

## Patch and configuration regression checks

Use a separate empty directory and the same paths above. This independent
pass can also use an existing P without the full kernel build.

```bash
set -euo pipefail
(cd "$P"; sha256sum --quiet -c files.sha)
bash "$K/scripts/extract-ikconfig" "$P/kernel8.img" >embedded.config
cmp embedded.config "$P/config"
rustc -O -Dwarnings --edition=2021 "$D/provenance.rs" -o verify
mkdir pins pins/ready
cp "$J"/{base.sha,gpu.sha,board.patch,userptr.patch,joint.patch} pins/
cp "$J/ready/config" pins/ready/
cat pins/{base,gpu}.sha | while read -r digest file;do
 mkdir -p "work/$(dirname "$file")"
 cp "$K/$file" "work/$file"
done
for p in userptr board joint; do
 patch -d work -p1 --forward --batch --fuzz=0 <"pins/$p.patch"
done
cp "$J/command_io.rs" work/lib/
gate(){ ./verify pins "$K" work embedded.config; }
gate
(cd work;find . -type f ! -name '*.orig' -print0|LC_ALL=C sort -z|xargs -0 sha256sum) >applied.sha
ulimit -c 0
n=0
reject(){ if gate >bad 2>&1;then echo "FAIL accepted $1";exit 45;fi;grep -q 'panicked at' bad;n=$((n+1)); }
for p in userptr board joint;do
 mv "pins/$p.patch" orig
 reject "$p-missing"
 head -n -8 orig >"pins/$p.patch"
 reject "$p-truncated"
 mv orig "pins/$p.patch"
done
while read -r sum file;do
 cp "work/$file" copy
 printf '\n' >>"work/$file";reject "$file"
 mv copy "work/$file"
done <applied.sha
touch work/lib/Makefile.rej
reject leftover
rm work/lib/Makefile.rej
for k in COMMAND_PI_IO HZ_1000 MODULE_SIG USB_XHCI_HCD EXT4_FS MACB DRM_V3D INITRAMFS_COMPRESSION_NONE RD_GZIP;do
 sed "s/^CONFIG_$k=y$/# CONFIG_$k is not set/" "$P/config" >embedded.config
 reject "$k"
done
cp "$P/config" embedded.config
echo 'CONFIG_INITRAMFS_FORCE=y' >>embedded.config
reject force
cp "$P/config" embedded.config
gate
test "$n" = 33
echo "GATE_PASS rejected=$n"
for p in joint board userptr;do patch -d work --batch -p1 -R --fuzz=0 <"pins/$p.patch";done
(cd work;sha256sum --quiet -c ../pins/base.sha ../pins/gpu.sha)
echo RESTORE_PASS
```

## Measured on the M5

The 7.4.0-rc6-command-pi5-r28-boardup2 image is 27,414,987 bytes.
At 2,048 bytes per allocation unit that consumes 27,416,576 bytes.
Against the earlier reported free space of 32,458,752 bytes the difference
is 5,042,176 bytes before filesystem growth, temporary files and reserve.
Keep the original kernels, DTBs, recovery data and startup archive intact.
The signed module tree belongs on the Command root. None of the separate
USB optimizations are compiled into this candidate.

| Item | SHA-256 |
| --- | --- |
| Kernel | `fabf730374b8610a6c1e64712644e3e21124386a852655f0a12f10c45032f884` |
| Matching modules | `fe80de068ec5296a34d726b9503c56cce34382e454e429dc20ea010854e19d48` |
| Config | `43ee362e8c7b51ce9de8d4bfbb1f50cc6763fcfc7310a71cbcc189b6f077ee99` |
| Existing external archive | `c7a7b54594c0e9ff4b00da7b53bc4884ee74aa2dc19bb12a0d0fae6841070a40` |

All 32 required hunks matched. The checker compared 16 paths, including
unchanged controls, all 8,731 config lines extracted from the kernel and
17 required flags. It refused 33 altered inputs. The build and the
independent replay both reversed cleanly. The builder lacked rustfmt.
There were six parameter name warnings in unaligned_atomic.c and two
unused symbol warnings in vrterminal.c. No new warnings appeared in
the focused V3D and xHCI builds.

In the first stock rehearsal BusyBox refused the test helper's GNU
checksum option. The corrected helper uses -c in early userspace.
The repeat reached the stock root, candidate root and stock root again.
Each boot matched all 274 files across the two releases and loaded 11
modules. The startup checks covered 20 stock files, plus 14 built-in
indexes only for boardup2. A wrong release returned 64. The snapshot
carrier hash held throughout. Both kernels reported the same kAFS
registration failure and missing regulatory.db under QEMU.

The guest is a virtual ARM64 board. The Pi firmware, selector, watchdog,
real media, wireless, display and physical recovery remain separate tests.
Require current verified backups, enough headroom for **all** simultaneous
writes, an independently tested recovery route and a reviewed operator
plan before any hardware trial. A one-time kernel choice cannot undo
a file change or guarantee recovery before userspace starts.

## Bounded comparison

The optional Rust client measures two-thread round trips and linear
and strided reads of a 16 MiB allocation. It takes no paths and sets no
system policy. Use a separate supervisor with a finite timeout. Check
the machine, kernel, CPU policy, throttling, temperature, available memory,
desktop workload, client identity and exit status independently. Save stdout
by itself. Reject stderr or any monitoring gaps. Do not install this client
in the startup archive.

```bash
rustc --edition=2021 -Dwarnings -O -C target-cpu=cortex-a76 -C strip=symbols "$D/bounded.rs" -o bounded
rustc --edition=2021 -Dwarnings -O "$D/paired.rs" -o compare
timeout 15 ./bounded --bounded >one
timeout 15 ./bounded --bounded >two
./compare one two
```

The example exercises the reader on one machine and one kernel. Its
ratios describe run-to-run variation. For a physical comparison collect
equal controlled runs on both releases with the same binary. Keep the
first run separate from repeats and bracket the candidate with stock
runs. Report the median of the six matched second/first timing ratios
and the count of lower values per metric. A negative percentage means
less elapsed time. The reader checks transcript order, counts, bounds
and exact memory sums. It cannot identify the kernel or establish if
the desktop was idle. Repeated samples within a boot share system state.

Two M5 functional runs of the ARM64 client `5882bc02` completed 12,288
exchanges and 201,326,592 bytes of reads each. Each pass summed to
2,199,022,206,976. A missing argument stopped before work. Storage,
network, USB and GPU throughput require separate physical workloads.

## Independent verification of this exact build

The private M5 evidence is in
`~/Developer/command-build/pi-kernel-r27/inner.RalXrNeu`.
Use payload.sha in ready, required.sha in the original pkg-r28
and modules.sha at the root of the two extracted module trees. The
module list covers both 137-file sets. It permits checking the stock
side independently even when the trial is absent. These hashes apply
only to the recorded build. Recreated builds can have different signing
identities. Reject mismatched sets instead of mixing releases.

```bash
set -euo pipefail
(cd "$D"; sha256sum -c SHA256SUMS)
(cd "$I/ready"; sha256sum -c "$D/payload.sha")
(cd "$S"; sha256sum -c "$D/required.sha")
cmp "$I/stage2.receipt/modules.sha" "$D/modules.sha"
test "$(wc -l <"$D/modules.sha")" = 274
mkdir offline-pair
for p in "$S" "$I/ready"; do
  tar --zstd -xf "$p/modules.tar.zst" -C offline-pair
done
(
  cd offline-pair
  test -z "$(find . ! -type f ! -type d -print -quit)"
  find . -type f | LC_ALL=C sort | xargs sha256sum | cmp - "$D/modules.sha"
  sha256sum --quiet -c "$D/modules.sha"
)
```

Verify the module metadata and file modes separately as in the rehearsal.
Do not extract a test archive into any system directory.

The second extraction matched the full 274-file manifest. The paired
reader rejected 126 malformed records and a duplicate run. The M5
verified.sha manifest covers 94 files, including the first failed
rehearsal, and has SHA-256
`78aefa42da5c9905cc67d471c39b6793b24eb0688f950d44566b707c6d5cb0f1`.
