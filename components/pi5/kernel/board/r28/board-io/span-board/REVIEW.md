# Reversible trial slot review

The boardup3 kernel and firmware selector are separate. This tool has no
reboot, mount, selector edit, automatic retry or delete operation. The only
boot-volume write target is the existing Command BUP2.IMG. A change there
is **not atomic**. Raspberry Pi OS must remain the independently bootable
default. Do not attempt a tryboot with an unverified slot. All physical steps
belong to the assigned Pi operator under separate review.

## Preparation and peak space

Use the ARM64 build from M5 pi-kernel-r27/rehearse3.8SqIAyXq.
Verify verified.sha (7805443f53a875a9db0d5893cb8095fbfe5b1a93284f037e4bab278b718c06f3),
then its entries. swap1.cpp is slot.cpp in this source package. swap1.bin
is d20d1191b48839bd10ec50de0330d240861352396d3a05aff80322df46ea4c62.
It uses libcrypto.so.3, libstdc++, libgcc_s and libc. Require a root-only
executable location, known loader dependencies and matching boot identity.
The FIXTURE build is for synthetic tests only.

Require a normal Raspberry Pi OS boot (tryboot flag zero), stable power,
no second operator, no pending reboot, no writes to the protected original
paths, a healthy boot volume and sufficient headroom. Bind to the new boot
UUID. Revalidate backup and selector digests before every change. Retain
both original boardup2 images on M3 and M5 independently of the Pi.

* /run/boardup3 and /root/command-boardup3 must be private root-owned
  directories mode 0700, on separate filesystems. Put the independently
  verified old image in /run/boardup3/boardup2.img. The new kernel8.img,
  411-row modules.sha and extracted modules/<boardup3 release> also go in
  /run/boardup3. Preserve directory mode 0755 and regular file mode 0644.
  Verify the package first. Reserve at least 128 MiB in /run before staging
  and sufficient RAM for both staging and hashing (allow 256 MiB extra).
* The carrier must have over 2 GiB plus 32 MiB at every check. Allow
  another 32 MiB before backup for the 27,414,987-byte verified recovery
  copy. The Command filesystem must have over 2 GiB plus 16 MiB. Reserve
  a further 16 MiB before modules. Both ext4 checks require 1,024 spare
  inodes. Verify free blocks after syncing and remounting.
* The existing image uses 27,416,576 allocated bytes. The replacement
  needs 27,414,528 at 2,048 bytes per cluster. No second FAT copy is made.
  Reserve at least 4 MiB plus one cluster throughout. Require another
  cluster before restore for its postflight check. Re-read FAT capacity.

## Operator contract

Each invocation takes a phase, the observed boot UUID and the approved
SHA-256 of the **current** BUP2.IMG. No phase requests a boot. The first
five require an isolated mount namespace, locked descriptors 7 and 8 for
Command.img and Home.img, and the same validated offset loop at /mnt as
boardup2. The Command image is offline. Only modules requires it writable.
Check the mount and lock lifecycle independently between phases.

| Phase | Current slot | Effect |
|---|---|---|
| preflight | boardup2 | Verify stock, both module releases, new package and empty recovery path |
| backup | boardup2 | Save the verified slot to /root/command-boardup3/boardup2.img mode 0600 |
| modules | boardup2 | Populate a new partial directory and publish only after verification |
| kernel | boardup2 | Verify installed modules and copies, write the existing slot, sync, read back, shorten, sync and check |
| verify | boardup3 | Recheck the trial release and preserved inputs after reopening |
| restore | boardup3 | Restore the old slot from verified copies even without Command.img |
| verify-old | boardup2 | Check restored kernel, backups, original boot and selectors |
| repair | independently reviewed mixed bytes | Restore only when length and every byte are attributable to the two pinned releases |

On any error stop and retain evidence. A partial backup or unpublished
module directory blocks progression. Never remove an unknown object.
For an interrupted kernel write, start in Pi OS. Validate the filesystem
and capture the actual slot length and digest independently. An exact old
slot needs verify-old, an exact new slot permits restore. Only repair
accepts an intermediate digest after review. It needs the new kernel too.
For unrelated content, metadata damage, a missing file or failed recovery
checks, hold for independent recovery. Verify-old after restore or repair.
Retain the separate module trees. A successful return to Pi OS is not
evidence that a new kernel works.

The M5 ARM64 fixture ran in temporary RAM. It checked the real kernel,
hash lists, module contents, synthetic selectors and a detached-root
restore, including short writes and interrupted copy, readback, sync,
truncation, alias, disk and identity failures. Host device, volume type
and independent storage identities still require separate physical checks.
No power-cut test or physical USB comparison is claimed.
