#!/usr/bin/env bash
# Execute the installed Valve launcher and actual Omarchy binaries from an offline image.
set -euo pipefail
(( $# == 1 )) || { echo "usage: $0 mounted-valve-root" >&2; exit 2; }
r=$(realpath "$1"); [[ $r != / && -x $r/usr/bin/command-omarchy-session ]]
exec unshare --mount --propagation private bash -se -- "$r" <<'INNER'
set -euo pipefail
r=$1
systemctl --root "$r" is-enabled opt-commandos-omarchy-root.automount
mount -t squashfs -o loop,ro,nosuid,nodev "$r/var/lib/command-os/omarchy/omarchy-root.sfs" "$r/opt/commandos/omarchy/media"
mount -t btrfs -o loop,ro,nosuid,nodev,rescue=nologreplay,subvol=omarchy-root "$r/opt/commandos/omarchy/media/omarchy-root.img" "$r/opt/commandos/omarchy/root"
for dir in dev sys proc; do mount --rbind "/$dir" "$r/$dir"; mount --make-rslave "$r/$dir"; done
mount -t tmpfs tmpfs "$r/tmp"
mount -t tmpfs tmpfs "$r/run"
mount -t tmpfs tmpfs "$r/home"
entry=$(awk -F: '$1=="deck"{print; exit}' "$r/etc/passwd")
[[ -n $entry ]] || entry=$(awk -F: '$3>=1000 && $3<65534 && $6 ~ /^\/home\// {print; exit}' "$r/etc/passwd")
[[ -n $entry ]] || { echo 'Valve target requires a login user' >&2; exit 1; }
IFS=: read -r user _ uid gid _ home _ <<< "$entry"
install -d -m 700 -o "$uid" -g "$gid" "$r/run/user/$uid" "$r$home"
# Linux rejects unprivileged user namespaces from a chroot. Give the image a real
# namespace root, as it would have after boot, then drop to the SteamOS account.
cd "$r"
pivot_root . .
umount -l .
cd /
setpriv --reuid="$uid" --regid="$gid" --clear-groups /usr/bin/env HOME="$home" USER="$user" LOGNAME="$user" XDG_RUNTIME_DIR="/run/user/$uid" \
    PATH="/usr/local/bin:/usr/bin:/bin" /usr/bin/command-omarchy-session --run /bin/bash -ec '
        test -s "$HOME/.local/state/omarchy/current/theme.name"
        cat "$HOME/.local/state/omarchy/current/theme.name"
        pacman -Q omarchy hyprland quickshell mesa bubblewrap
        quickshell --version
        test -r "$VK_DRIVER_FILES" && test -r /mnt/command-omarchy/v3dv/libvulkan_broadcom.so
        Hyprland --verify-config --config /mnt/command-omarchy/omarchy-session.lua
        test -r "$HOME/.config/hypr/hyprland.lua"
    '
echo 'PASS: Omarchy executes through the installed SteamOS launcher and parses the full desktop configuration.'
INNER
