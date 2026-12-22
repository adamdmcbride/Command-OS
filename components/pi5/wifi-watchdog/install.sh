#!/bin/bash
# Install the WiFi watchdog into a Command OS root and enable it.
# ROOT is an image being built, or / on a running Command OS (then it also starts).
set -euo pipefail
root=${1:?root}
[[ -d $root/etc/systemd/system ]] || exit 1
native=${2:-}
# Optional ARM64 binary is for private image staging only.
if [[ -n $native ]]; then
    [[ ! $root -ef / && -f $native && -x $native ]] || exit 1
fi
if [[ $root == / ]]; then
    grep -Eq '^ID="?steamos"?$' /usr/lib/os-release || { echo 'Not Command OS.' >&2; exit 1; }
    root=
fi
here=$(cd "$(dirname "$0")" && pwd)
install -Dm755 "$here/command-wifi-watchdog" "$root/usr/local/lib/command-os/command-wifi-watchdog"
install -Dm644 "$here/command-wifi-watchdog.service" "$root/etc/systemd/system/command-wifi-watchdog.service"
if [[ -n $native ]]; then
    install -Dm755 "$native" "$root/usr/local/lib/command-os/wifi-watch"
    sed -i 's|^ExecStart=/usr/local/lib/command-os/command-wifi-watchdog$|ExecStart=/usr/local/lib/command-os/wifi-watch|' "$root/etc/systemd/system/command-wifi-watchdog.service"
fi
install -d "$root/etc/systemd/system/multi-user.target.wants"
ln -sfn ../command-wifi-watchdog.service "$root/etc/systemd/system/multi-user.target.wants/command-wifi-watchdog.service"
if [[ -z $root ]]; then
    systemctl daemon-reload
    systemctl restart command-wifi-watchdog.service
fi
