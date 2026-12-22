#!/usr/bin/env bash
# Install the desktop switch and Gaming Mode on a running Command OS or a mounted root (first argument).
set -euo pipefail
root=${1:-/}
src=$(cd "$(dirname "$0")" && pwd)
bin=$src/../../../overlay/usr/local/bin
build=$(mktemp -d)
trap 'rm -r -- "$build"' EXIT
"${CXX:-g++}" -std=c++20 -static -O2 -s "$src/desktop-ready.cpp" -o "$build/ready"
test "$(od -An -tu2 -j18 -N2 "$build/ready" | tr -d ' ')" = 183
install -Dm755 "$build/ready" "$root/usr/local/lib/command-os/command-desktop-ready"
install -Dm755 "$src/switch-desktop" "$root/usr/local/lib/command-os/switch-desktop"
install -Dm755 "$src/command-gaming-session" "$root/usr/local/lib/command-os/command-gaming-session"
install -Dm755 "$bin/command-play" "$root/usr/local/bin/command-play"
# Steam's "Switch to Desktop", KDE's Big Picture entry and the Command game use Gaming Mode.
for f in command-os-session command-os-pi-game; do install -Dm755 "$bin/$f" "$root/usr/local/bin/$f"; done
install -Dm755 "$bin/../lib/command-os/session-helpers/steamos-session-select" \
    "$root/usr/local/lib/command-os/session-helpers/steamos-session-select"
install -Dm644 "$src/command-desktop-switch@.service" "$root/etc/systemd/system/command-desktop-switch@.service"
for f in command-desktop-switch@{kde,omarchy}.service.d/40-target.conf; do
    install -Dm644 "$src/$f" "$root/etc/systemd/system/$f"
done
install -Dm644 "$src/command-gaming@.service" "$root/etc/systemd/system/command-gaming@.service"
install -Dm644 "$src/getty@tty2.service.d/90-command-gaming.conf" \
    "$root/etc/systemd/system/getty@tty2.service.d/90-command-gaming.conf"
install -Dm644 "$src/60-command-desktop-switch.rules" "$root/etc/polkit-1/rules.d/60-command-desktop-switch.rules"
[[ $root != / ]] || systemctl daemon-reload
