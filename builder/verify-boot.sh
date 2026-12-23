#!/bin/bash
# Read back boot identity from the running system. Useful on Pi and in the ARM VM.
set -euo pipefail
if [[ -c /dev/console && -w /dev/console ]]; then exec > >(tee /dev/console) 2>&1; fi
. /etc/os-release
test "$ID" = steamos
test "$COMMAND_VARIANT_ID" = pi5
test "$(findmnt -nro PARTUUID /)" = 434d4435-02
test "$(findmnt -nro PARTUUID /boot/firmware)" = 434d4435-01
test -x /usr/lib/steam/steam
test -x /usr/bin/command-omarchy-session
test -x /usr/local/bin/command-os-session
test "$(getent passwd 1000 | cut -d: -f1)" = steamos
packages=$(pacman -Qq | wc -l)
test "$packages" -ge 978
test -r /boot/firmware/bcm2712-rpi-5-b.dtb
test -r /boot/firmware/kernel8.img
test -s /var/lib/command-os/omarchy/omarchy-root.sfs
printf 'COMMAND-OS-BOOT-CHECK PASS build=%s packages=%s kernel=%s\n' "$BUILD_ID" "$packages" "$(uname -r)"
