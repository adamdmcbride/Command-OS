#!/usr/bin/env bash
# Replace only the small desktop integration files on a mounted SteamOS root.
set -euo pipefail
(( $# == 1 )) || { echo "usage: $0 mounted-steamos-root" >&2; exit 2; }
root=$(realpath -e "$1")
src=$(cd "$(dirname "$0")/files" && pwd)
[[ $root != / && -f $root/usr/lib/os-release ]] || exit 1
grep -Eq '^ID="?steamos"?$' "$root/usr/lib/os-release" || exit 1
[[ -s $root/var/lib/command-os/omarchy/omarchy-root.sfs ]] || {
    echo 'Install the verified Omarchy capsule first.' >&2; exit 1;
}
lib=$root/usr/lib/command-os/omarchy
for executable in command-omarchy-ready uwsm-app systemd-run; do
    install -Dm755 "$src/$executable" "$lib/$executable"
done
install -Dm644 "$src/omarchy-session.lua" "$lib/omarchy-session.lua"
for entry in "$src"/share/applications/*.desktop; do
    install -Dm644 "$entry" "$lib/share/applications/${entry##*/}"
done
install -Dm644 "$src/command-omarchy.desktop" "$root/usr/share/wayland-sessions/command-omarchy.desktop"
install -Dm755 "$src/command-omarchy-session" "$root/usr/bin/command-omarchy-session"
# The KDE Plasma <-> Omarchy switch used by Command Modes.
sessions=$(cd "$(dirname "$0")/../gaming/pi5/sessions" && pwd)
bash "$sessions/switch/install.sh" "$root"
# Where the image has the KDE console desktop, give it Xwayland (Steam is an X11 app)
# and keep KDE from opening Omarchy as a window at login.
etc=$root/etc/systemd/system
if [[ -f $etc/command-kde-console.service ]]; then
    install -Dm644 "$sessions/command-kde-console.service" "$etc/command-kde-console.service"
    modes=$(cd "$(dirname "$0")/../gaming/modes/on-demand" && pwd)
    # command-kde-run: the one way scripts put a window on the live KDE screen
    install -Dm755 "$sessions/kde-run/command-kde-run" "$root/usr/local/bin/command-kde-run"
    install -Dm755 "$sessions/kde-run/command-kde-shell" "$root/usr/local/lib/command-os/command-kde-shell"
    for unit in command-kde-inner.path command-kde-inner.service; do
        install -Dm644 "$modes/$unit.d/60-command-modes.conf" "$etc/$unit.d/60-command-modes.conf"
    done
fi
