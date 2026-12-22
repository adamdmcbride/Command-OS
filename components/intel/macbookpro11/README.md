# Command OS on MacBookPro11,1

The internal build uses Linux 7.4-rc7, Mesa 26.3.2, Intel i915 and the OpenSSH policy from the Intel VM. The Intel VM image itself expects a VirtIO root. Only a filesystem image prepared for the Mac belongs in the Linux partition. Writing the VM disk to the internal SSD would destroy the other systems.

## Boot and recovery

Select **Command OS** in the existing internal OpenCore picker. It appears as a tool. Use the arrow keys and Return. Leave the existing macOS default in place. The embedded kernel and initramfs are in EFI/OC/Tools/Command.efi. A normal reboot permits selecting Tahoe again. The other macOS installation is named hi. The original Microsoft and fallback boot loaders remain at their usual locations. This design needs neither a Linux MBR nor a new firmware default.

If an entry needs to be removed, remove only the Command OS item from Misc → Tools in the current configuration, validate with the matching ocvalidate and confirm the remaining entries are unchanged. Remove only Command.efi from Tools after reverting the entry. Keep recovery copies private. Do not restore an old partition table after APFS changes, or blindly restore an entire EFI partition.

## First connection

Keep USB Ethernet connected to a DHCP network. The guest uses NetworkManager and Avahi, with systemd-resolved multicast publication disabled to avoid a name conflict. SSH starts independently of the compositor, requires the provisioned public key, and disallows root and password logins. SSH host keys are generated at first boot. Verify the Ed25519 fingerprint at the local console with `ssh-keygen -lf /etc/ssh/ssh_host_ed25519_key.pub` before trusting it from another machine. Connect to your own configured hostname on the same network. A fresh installation generates a new identity.

The desktop starts a local deck session automatically, so anyone at the keyboard has desktop access. The public zone allows SSH, mDNS and DHCPv6 client traffic. The BCM4360 module matches 14e4:43a0. No wireless password is included. The SSH and Wi-Fi tests are separate.

## Build and verification

* Use a new ext4 UUID for the root, store it in /root-uuid in the initramfs, include an empty /discover-root flag and compile ../src/early.cpp as static x86-64 C++20. Do not reuse the VM UUID. The internal fstab has a single UUID-based ext4 root with defaults,x-systemd.growfs. The Linux root grows to its own partition on boot. There is no EFI mount in fstab.
* Supply the command line from command.conf.in with the actual UUID in place of @ROOT@. For internal boot, create a unified kernel image with systemd ukify for x64 using the x64 stub, kernel, initramfs, OS metadata and command line. The standalone loader configuration is for separate test media. In the OVMF OpenCore test, EFI variable access panicked during early kernel setup. The internal kernel uses efi=noruntime. This limits firmware functions from Command OS. The VM required OpenCore keyboard support for its emulated keyboard. Keep the Mac's existing keyboard configuration.
* Install the seat service in /etc/systemd/system, SSH settings as in the Intel VM, wired profile mode 0600 in /etc/NetworkManager/system-connections, public zone in /etc/firewalld/zones, SSH announcement in /etc/avahi/services, multicast override in /etc/systemd/resolved.conf.d, kdump override in /etc/systemd/system/kdumpst-init.service.d and udisks rule in /etc/udev/rules.d. Enable Avahi publishing and address publication. Use a unique hostname. The udisks rule discourages desktop automounting of other systems. It is not a disk access control.
* Compile the read-only deployment verifier with `clang++ -std=c++20 -Wall -Wextra -Werror check-map.cpp -lz -o check-map`. Provide the first 34 and last 33 sectors before and after partitioning. It checks this machine's specific 512-byte sector layout, checksums, partition boundaries and unchanged EFI and Windows entries. It cannot verify filesystem contents or prove that a particular system boots.
* On physical hardware verify the wired address, host identity, SSH reboot persistence, desktop, input, sound, brightness and suspend separately. An emulated desktop with llvmpipe does not qualify the Iris GPU. Use the Intel graphics probe on hardware.

## Desktops, Gaming Mode, fan and WiFi from the boot file

The next Command.efi carries a `/run` tree that makes KDE Plasma the seat's default desktop (Omarchy stays one switch away), adds Gaming Mode on tty2, quiet mode, the shared fan tool and the `wl` WiFi watchdog. Nothing is written to the disk. See [run/README.md](run/README.md).
