#!/bin/sh
set -eu
out=${1:?private artifacts directory}
mkdir -p "$out"
here=$(cd "$(dirname "$0")" && pwd)
fex=fex-emu-armv8.0_2612-1~n_arm64.deb
gm=gamemode-1.8.2-3-aarch64.pkg.tar.xz
curl -fL --retry 2 "https://ppa.launchpadcontent.net/fex-emu/fex/ubuntu/pool/main/f/fex-emu-armv8.0/$fex" -o "$out/$fex"
curl -fL --retry 2 "https://arm-stable-mirror.omarchy.org/aarch64/extra/$gm" -o "$out/$gm"
(cd "$out" && sha256sum -c "$here/packages.sha256")
