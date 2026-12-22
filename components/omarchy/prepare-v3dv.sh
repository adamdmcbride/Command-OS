#!/usr/bin/env bash
# Prepare the Pi Vulkan driver matching the Mesa in Omarchy's release.
set -euo pipefail
if (( $# != 3 )); then echo "usage: $0 downloaded-arm-package mounted-omarchy-root output-directory" >&2; exit 2; fi
pkg=$(realpath "$1"); root=$(realpath "$2"); dest=$3
src=$(cd "$(dirname "$0")" && pwd)
expected=f4e5ba7ccb04fa257fdec6fe76a5c80510947580f8585f8b21b8fd67f17b6fa4
printf '%s  %s\n' "$expected" "$pkg" | sha256sum -c -
gpgv=(gpgv)
gpg=(gpg)
if ! command -v gpgv >/dev/null; then
    gpg=("$root/usr/lib/ld-linux-aarch64.so.1" --library-path "$root/usr/lib" "$root/usr/bin/gpg")
    gpgv=("$root/usr/lib/ld-linux-aarch64.so.1" --library-path "$root/usr/lib" "$root/usr/bin/gpgv")
fi
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
"${gpg[@]}" --no-options --batch --homedir "$tmp" --dearmor < "$root/usr/share/pacman/keyrings/archlinuxarm.gpg" > "$tmp/arm-keyring.gpg"
"${gpgv[@]}" --homedir "$tmp" --keyring "$tmp/arm-keyring.gpg" "$src/sources/vulkan-broadcom.pkg.sig" "$pkg"
mkdir -p "$dest"
tar -xOf "$pkg" usr/lib/libvulkan_broadcom.so > "$dest/libvulkan_broadcom.so"
tar -xOf "$pkg" usr/share/licenses/vulkan-broadcom/license.rst > "$dest/license.rst"
tar -xOf "$pkg" usr/share/vulkan/icd.d/broadcom_icd.json | sed 's@"libvulkan_broadcom.so"@"/mnt/command-omarchy/v3dv/libvulkan_broadcom.so"@' > "$dest/broadcom_icd.json"
chmod 644 "$dest/"{libvulkan_broadcom.so,license.rst,broadcom_icd.json}
