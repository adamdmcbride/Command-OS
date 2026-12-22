# HSW14 desktop trial for MacBookPro11,1

Offline only. The installed HSW14 trial uses a separate kernel module pack.
This variant retains that exact input and the original cooling service. It adds
a second, optional flat file under the ext4 root. No EFI installation, boot
selection or module replacement is part of this build.

| Input or output | SHA-256 | Bytes |
| --- | --- | ---: |
| Input HSW14.efi | `edb96f93e8d4e7e7e78ac5c2e5cef713bb35ebf16cac5adb5c011ee5931df94a` | 17,662,464 |
| Existing hsw14.pack | `43ca124d5ccb0d6e38a41c9f1e51157a13e61d60ce1c87079167536f7366d26d` | 14,625,565 |
| Staged MANIFEST | `f570ab3cee1ae35360b60f6036b53082fd875dd558b544b674cf634eef70d22a` | 42 records |
| Desktop file | `1de21c407da925409e91d13b9b4d80cbffa1b1a27db507e5537076e7763f70fe` | 6,937,508 |
| New XZ stream | `bb81dedc8639484ec02dc8408c0cb9a0c917dc1bad0292e2daa17fca206e2057` | 689,336 |
| Trial Seat.efi | `32ff7770256ff458ec1550c779f3713dbfd070415c2063a50e7a4dfcb3a54d1c` | 17,662,464 |

## Build in private Linux scratch space

Start with the [complete desktop tree](../README.md#tests). The original HSW14
builder supplies `early-live.cpp`, `layout.inc`, `unpack.hpp` and `HSW14.efi`
in BASE. The packer checks these inputs. SDK points to an extracted x86-64
libmd development package (1.1.0-2+b1 in this run). OUT is private scratch.
Use a new output directory for each attempt.

```sh
set -eo pipefail
rustc --edition 2021 -D warnings -O components/intel/macbookpro11/run/hsw14/pack.rs -o "$OUT/pack"
"$OUT/pack" "$BASE" "$OUT/boot/command-run" "$OUT/seat"
cd "$OUT/seat"
x86_64-linux-gnu-objcopy -O binary --only-section=.initrd "$BASE/HSW14.efi" old.xz
echo "e00982bd5d41ca6a0e10398f09d1fa7feed6a96cf17a85320f4b24d23a17d2a1  old.xz" | sha256sum -c -
mkdir image
(cd image && xz -dc ../old.xz | cpio -idm --no-absolute-filenames)
x86_64-linux-gnu-g++ -Os -std=c++20 -ffunction-sections -fdata-sections -Wl,--gc-sections -s -static -fno-rtti -fno-exceptions -I "$SDK/usr/include" early.cpp "$SDK/usr/lib/x86_64-linux-gnu/libmd.a" -o init
touch -r image/init init
install -p -m755 init image/init
(cd image && find . -print0 | LC_ALL=C sort -z | cpio --null -o --format=newc --owner=0:0 --reproducible | xz -C crc32 --x86 --lzma2=preset=9e >../desktop.xz)
"$OUT/pack" --assemble "$BASE/HSW14.efi" desktop.xz Seat.efi
sha256sum Seat.efi desktop.xz desktop-*.pack
```

The UKI supplies paths, lengths, modes, link targets and the payload digest.
The packer preserves every byte outside the original unsigned image's final
initrd section. XZ permits the remaining zero padding. Compression, compiler
versions and cpio metadata can affect new output hashes. Recheck each build.

At boot, only after the module pack and cooling succeed, the loader opens
`/home/deck/.local/share/command-os/boot/desktop-<SHA256>.pack` on the
same filesystem. It requires a single regular file owned by UID 1000 without
group or other write permissions. Mode 0600 is suitable. No links or nested
mounts are accepted. The loader checks the exact bytes in memory before writing
to the cooling service's tmpfs. A missing or mismatched pack leaves the existing
seat intact. An error creating files removes entries created by this loader.

## Verification on 20 December

The builder reproduced the image and payload and rejected 11 cases covering
changed source, links, executable mode, manifest, image identity, output reuse
and malformed, damaged or oversized compression. The kernel, command line and
OS release extracted from both images matched byte for byte.

Two isolated x86-64 OVMF boots used the complete UKI, a synthetic NVMe ext4
partition and a small PID 1 verifier. It checked all 46 entries including the
manifest and three links, the aggregate bytes, cooling files and read-only
module mount. Corrupting the first two desktop bytes produced zero entries.
The module mount and cooling files remained present in both runs. These
checks stop before systemd.

Separate offline boots used the real SteamOS 3.9.8 VM, its own initramfs,
temporary systemd units, virtio graphics and software rendering. The private
GBM path failed before KDE started. Stock KWin and Plasma then started,
Hyprland took over tty1, and switching back started a fresh Plasma. One
slow attempt reached the previous 35-second limit and automatically
restored KDE. The checker now permits 60 seconds. The first run of the
final tree was interrupted during the switch. A clean run with 2304 MiB
reported Plasma PID 851, verified Hyprland PID 1483, verified the returning
KDE session with Plasma PID 1970 and powered off normally. Its serial log
SHA-256 is `c9ecd00a4fb1a84ec51939145a5b1c200d96f1bb417663c0933d9048b0cce5ac`.

The next VM boot ran both switch requests as `deck` with
`systemctl --no-ask-password` and polkit 127. Plasma PID 851 gave way to
Hyprland PID 1481 and then Plasma PID 1993. Both verification messages
appeared, and the VM powered off. The serial log SHA-256 is
`4c7a86307f3d6e5065b4901a4359a53daca646754a49e5de085c1a4d321fa1fb`.
The software graphics VM logged a Vulkan initialization failure. This
test covers the desktop service requests and compositor sockets only.
Physical i915 with this tree, menu clicks, gamepad input and dedicated
Gaming Mode still need testing.

For physical review retain the original HSW14 image, module pack and known
working fallback. A boot of the unmodified image ignores the desktop pack.
On 20 December the Mac coordinator confirmed the original HSW14 boot
`8dca6742` with Hyprland and cooling active. That kernel has outstanding
firewall and Bluetooth configuration issues. Keep this variant offline.
Review a corrected kernel and its module pack before rebasing the loader
and repeating both boot tests.
