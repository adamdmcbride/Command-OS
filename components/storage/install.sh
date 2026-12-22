#!/bin/bash
# Install the system-change lock and pacman's check into a mounted Command OS root, or into / on a
# running Command OS.
set -euo pipefail
(( $# == 1 )) || { echo "use: $0 command-os-root" >&2; exit 2; }
root=$(realpath "$1"); here=$(cd "$(dirname "$0")" && pwd)
grep -Eq '^ID="?steamos"?$' "$root/usr/lib/os-release" || { echo "$root is not a Command OS root" >&2; exit 1; }
install -D -m 0755 "$here/system-lock" "$root/usr/local/lib/command-os/system-lock"
install -D -m 0644 "$here/00-command-os-system-lock.hook" "$root/etc/pacman.d/hooks/00-command-os-system-lock.hook"
echo "installed the system-change lock in $root"
