#!/bin/bash
# Install public CPU translation and the Arch Linux ARM GameMode package into a generic offline root.
set -euo pipefail
(( $# == 2 )) || { echo "usage: $0 mounted-generic-root public-package-directory" >&2; exit 2; }
root=$(realpath -e "$1"); assets=$(realpath -e "$2"); here=$(cd "$(dirname "$0")" && pwd)
[[ $root != / && -f $root/usr/lib/os-release && $(id -u) == 0 ]]
grep -Eq '^ID="?steamos"?$' "$root/usr/lib/os-release"
[[ -x $root/usr/share/guestos/fex-mesa/usr/bin/bash ]]
fex=fex-emu-armv8.0_2612-1~n_arm64.deb; gamemode=gamemode-1.8.2-3-aarch64.pkg.tar.xz
(cd "$assets" && sha256sum -c "$here/packages.sha256")
work=$(mktemp -d "$root/tmp/.command-compat.XXXXXX"); trap 'rm -rf "$work"' EXIT
dpkg-deb -x "$assets/$fex" "$work/fex"
prefix=$root/opt/command-os/fex
install -d "$prefix/bin" "$prefix/share/licenses"
for file in FEX FEXServer; do
    install -m755 "$work/fex/usr/bin/$file" "$prefix/bin/$file"
done
install -m644 "$work/fex/usr/share/doc/fex-emu-armv8.0/copyright" "$prefix/share/licenses/copyright"
install -Dm755 "$here/command-os-run-x86" "$root/usr/local/bin/command-os-run-x86"
install -Dm755 "$here/command-os-install-public-proton" "$root/usr/local/bin/command-os-install-public-proton"
for alias in FEX FEXInterpreter FEXBash; do
    entry="$root/usr/local/bin/$alias"
    if [[ -e $entry || -L $entry ]]; then [[ -L $entry && $(readlink "$entry") == command-os-run-x86 ]]; fi
    ln -sfn command-os-run-x86 "$entry"
done
if [[ $(chroot "$root" /usr/bin/pacman -Q gamemode 2>/dev/null || true) != "gamemode 1.8.2-3" ]]; then
    install -m644 "$assets/$gamemode" "$work/$gamemode"
    chmod 755 "$work"
    # Give pacman and its hooks a local process view without exposing the build host's user bus.
    unshare --mount --propagation private bash -euc '
        root=$1
        mount -t proc -o nosuid,nodev,noexec proc "$root/proc"
        mount -t tmpfs -o mode=755 tmpfs "$root/run"
        mount -t tmpfs -o mode=755,nosuid tmpfs "$root/dev"
        for node in null zero random urandom; do
            touch "$root/dev/$node"
            mount --bind "/dev/$node" "$root/dev/$node"
        done
        exec chroot "$root" /usr/bin/pacman -U --noconfirm "$2"
    ' _ "$root" "/tmp/${work##*/}/$gamemode"
fi
chroot "$root" /usr/bin/pacman -Qk gamemode
test -s "$root/usr/share/licenses/gamemode/LICENSE.txt"
