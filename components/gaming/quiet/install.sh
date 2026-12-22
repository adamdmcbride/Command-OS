#!/usr/bin/env bash
# Install command-game-quiet on a running Command OS or a mounted root (second argument).
# usage: install.sh /path/to/built/command-game-quiet [root]
set -euo pipefail
binary=${1:?usage: install.sh /path/to/command-game-quiet [root]}
root=${2:-/}
src=$(cd "$(dirname "$0")" && pwd)
install -Dm755 "$binary" "$root/usr/local/bin/command-game-quiet"
install -Dm644 "$src/61-command-game-quiet.rules" "$root/etc/polkit-1/rules.d/61-command-game-quiet.rules"
