#!/usr/bin/env bash
# Run in a private Pi test directory. All packages are unpacked there, outside the image.
set -euo pipefail
(( $# == 1 )) || { echo "usage: $0 isolated-component-directory" >&2; exit 2; }
c=$(realpath "$1"); dir="$c/files/labwc"; cache="$c/../cache"
mkdir -p "$dir" "$cache"
verify() {
    local name=$1 sum=$2
    if [[ ! -r $cache/$name ]]; then
        curl --fail --location "https://arm-stable-mirror.omarchy.org/aarch64/extra/$name" -o "$cache/$name"
    fi
    printf '%s  %s\n' "$sum" "$cache/$name" | sha256sum -c -
    tar -xf "$cache/$name" -C "$dir" usr/
}
verify labwc-0.20.3-2-aarch64.pkg.tar.xz 7a5405d7cec0a13881f35050aa5046564976c83e290fa10a717be0c2e2d56d61
verify libsfdo-0.1.4-1-aarch64.pkg.tar.xz d25a60b40c03ad73542ac5a6c8d48a3a893f2a562df0fc7aeec008d914a8b3c5
