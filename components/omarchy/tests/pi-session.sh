#!/usr/bin/env bash
# Run as the Pi seat user. Read-only media mounts are private to this process.
set -euo pipefail
if (( $# != 2 )); then echo "usage: $0 verified-omarchy.sfs component-directory" >&2; exit 2; fi
uid=$(id -u); username=$(id -un); [[ $uid != 0 ]]
sfs=$(realpath "$1"); comp=$(realpath "$2")
expected=0108987473efb03c6d684da1b54575c085038a7ea33819af207c2d5e9ac83813
printf '%s  %s\n' "$expected" "$sfs" | sha256sum -c -
flock -w 300 /tmp/pi1.lock sudo -n unshare --mount --propagation private /bin/bash -se -- "$sfs" "$comp" "$uid" "$username" <<'INNER'
set -eu
media=$1; comp=$2; uid=$3; username=$4
mounts=$(mktemp -d /var/tmp/command-omarchy-pi.XXXXXX); chmod 755 "$mounts"
mkdir -p "$mounts"/{media,root}
trap 'umount -l "$mounts/root" 2>/dev/null || :; umount -l "$mounts/media" 2>/dev/null || :; rmdir "$mounts"/{root,media} "$mounts"' EXIT
mount -o loop,ro,nosuid,nodev -t squashfs "$media" "$mounts/media"
mount -o loop,ro,nosuid,nodev,rescue=nologreplay,subvol=omarchy-root -t btrfs "$mounts/media/omarchy-root.img" "$mounts/root"
runuser -u "$username" -- env XDG_RUNTIME_DIR="/run/user/$uid" COMMAND_OMARCHY_ROOT="$mounts/root" COMMAND_OMARCHY_LIB="$comp/files" COMMAND_OMARCHY_PROFILE="$comp/../profile" bash -se -- "$comp" <<'USER'
set -euo pipefail
comp=$1
"$comp/files/command-omarchy-session" --run python3 - < "$comp/tests/vulkan-device.py" | tee "$comp/receipts/pi-vulkan.json"
timeout -k 4 75 "$comp/files/command-omarchy-session" --run dbus-run-session -- bash -s < "$comp/tests/nested-session.sh" 2>&1 | tee "$comp/receipts/pi-nested.log"
USER
INNER
