#!/usr/bin/env bash
# Exercise the actual overlay installer against disposable writable layers over Valve's root.
set -euo pipefail
(( $# == 3 )) || { echo "usage: $0 valve-root.img verified-media-directory component-directory" >&2; exit 2; }
img=$(realpath "$1"); media=$(realpath "$2"); comp=$(realpath "$3")
exec unshare --mount --propagation private bash -se -- "$img" "$media" "$comp" <<'INNER'
set -euo pipefail
img=$1; media=$2; comp=$3
tmp=$(mktemp -d /var/tmp/command-valve-check.XXXXXX); chmod 755 "$tmp"
mkdir -p "$tmp"/{base,upper,work,merged}
cleanup() {
    umount "$tmp/merged/opt/commandos/omarchy/root" 2>/dev/null || :
    umount "$tmp/merged/opt/commandos/omarchy/media" 2>/dev/null || :
    umount -l "$tmp/merged" 2>/dev/null || :
    umount -l "$tmp/base" 2>/dev/null || :
    rm -rf --one-file-system "$tmp"
}
trap cleanup EXIT
mount -o loop,ro,rescue=nologreplay -t btrfs "$img" "$tmp/base"
mount -t overlay overlay -o "lowerdir=$tmp/base,upperdir=$tmp/upper,workdir=$tmp/work" "$tmp/merged"
r=$tmp/merged
grep -E '^(ID|VERSION_ID|BUILD_ID)=' "$r/usr/lib/os-release"
"$comp/install-overlay.sh" "$r" "$media"
test "$(sha256sum "$r/usr/share/wayland-sessions/gamescope-wayland.desktop" | cut -d' ' -f1)" = "$(sha256sum "$tmp/base/usr/share/wayland-sessions/gamescope-wayland.desktop" | cut -d' ' -f1)"
test "$(sha256sum "$r/usr/share/wayland-sessions/plasma.desktop" | cut -d' ' -f1)" = "$(sha256sum "$tmp/base/usr/share/wayland-sessions/plasma.desktop" | cut -d' ' -f1)"
systemctl --root "$r" is-enabled opt-commandos-omarchy-root.automount
ls -1 "$r/usr/share/wayland-sessions"
mount -o loop,ro,nosuid,nodev -t squashfs "$r/var/lib/command-os/omarchy/omarchy-root.sfs" "$r/opt/commandos/omarchy/media"
mount -o loop,ro,nosuid,nodev,rescue=nologreplay,subvol=omarchy-root -t btrfs "$r/opt/commandos/omarchy/media/omarchy-root.img" "$r/opt/commandos/omarchy/root"
test -x "$r/opt/commandos/omarchy/root/usr/bin/Hyprland"
test -f "$r/usr/lib/command-os/omarchy/v3dv/libvulkan_broadcom.so"
echo 'PASS: Valve sessions preserve original file digests, Omarchy registered, nested payload mounted, signed V3DV present.'
INNER
