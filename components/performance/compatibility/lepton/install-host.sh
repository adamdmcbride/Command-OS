#!/usr/bin/env bash
# Install the Command-built host package into an offline SteamOS ARM root.
set -euo pipefail
root=$(realpath "${1:?mounted offline Command root}")
archive=$(realpath "${2:?Lepton host archive from build-host.sh}")
expected=${3:?provide the SHA-256 printed by the build}
[[ $(id -u) = 0 && $root != / && $expected =~ ^[0-9a-f]{64}$ ]]
grep -Fxq 'COMMAND_VARIANT_ID=pi5' "$root/etc/os-release"
printf '%s  %s\n' "$expected" "$archive" | sha256sum -c -
parent="$root/opt/command-os"
mkdir -p "$parent"
exec 9>"$parent/.lepton-install.lock"; flock -x 9
tmp=$(mktemp -d "$parent/.lepton-host.XXXXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
tar --zstd -xf "$archive" --no-same-owner -C "$tmp"
(cd "$tmp" && sha256sum -c SHA256SUMS >/dev/null)
[[ $(<"$tmp/SOURCE-COMMIT") = 273ad7d11f67f30205f2e5274775fe17a0cc7d9f ]]
dir=lepton-host-${expected:0:16}
if [[ -e $parent/$dir ]]; then
    diff -qr "$tmp" "$parent/$dir"
else
    chmod 0755 "$tmp"
    mv -T "$tmp" "$parent/$dir"
fi
link="$parent/lepton-host"
if [[ -e $link || -L $link ]]; then
    [[ -L $link && $(readlink "$link") =~ ^lepton-host-[0-9a-f]{16}$ ]]
fi
stage=$(mktemp -d "$parent/.lepton-link.XXXXXXXX")
trap 'rm -rf -- "$tmp" "$stage"' EXIT
ln -s "$dir" "$stage/next"
mv -Tf "$stage/next" "$link"
echo "Lepton host tools installed at /opt/command-os/lepton-host"
