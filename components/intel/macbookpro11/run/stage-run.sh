#!/usr/bin/env bash
# Assemble the MacBookPro11,1 /run tree for the next Command.efi.
#
#   stage-run.sh OUT [CXX]
#
# OUT becomes the command-run/ folder to put at /command-run in the boot file's initramfs.
# early.cpp copies it into /run before systemd starts, so systemd loads its units and drop-ins
# as runtime configuration and nothing is written to the Mac's disk. CXX (for example
# x86_64-linux-gnu-g++ in the Linux builder) builds static x86-64 programs. Without it
# they are left out and their units do nothing (their conditions fail).
#
# The scripts are the Pi's own (components/gaming, components/pi5); only this folder's tree/,
# switch.env and the user name in the polkit rules are the Mac's. A MANIFEST with the SHA-256
# of every file is written last.
set -euo pipefail
out=${1:?usage: stage-run.sh OUT [CXX]}
cxx=${2:-}
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../../../.." && pwd)
gaming=$repo/components/gaming
switch=$gaming/pi5/sessions/switch
overlay=$gaming/overlay/usr/local
[[ ! -e $out ]] || { echo "stage-run.sh: $out already exists" >&2; exit 1; }
mkdir -p "$out"
out=$(cd "$out" && pwd)
lib=$out/command-os/lib bin=$out/command-os/bin units=$out/systemd/system

cp -R "$here/tree/." "$out/"
install -d "$lib/session-helpers" "$bin" "$units/getty@tty2.service.d" "$out/polkit-1/rules.d"
# The shared desktop switch and Gaming Mode, with the Mac's settings beside them
install -m755 "$switch/switch-desktop" "$switch/command-gaming-session" "$lib/"
install -m644 "$here/switch.env" "$lib/switch.env"
install -m755 "$overlay/lib/command-os/session-helpers/steamos-session-select" "$lib/session-helpers/"
install -m755 "$overlay/bin/command-play" "$bin/"
install -m644 "$switch/command-desktop-switch@.service" "$switch/command-gaming@.service" "$units/"
install -m644 "$switch/getty@tty2.service.d/90-command-gaming.conf" "$units/getty@tty2.service.d/"
# One fan tool and one WiFi watchdog for both machines
install -m755 "$repo/components/pi5/fan/command-fan-max" "$bin/"
# command-kde-run and command-kde-shell, the session program that writes KDE's settings for it
install -m755 "$gaming/pi5/sessions/kde-run/command-kde-run" "$bin/"
install -m755 "$gaming/pi5/sessions/kde-run/command-kde-shell" "$lib/"
install -m755 "$repo/components/pi5/wifi-watchdog/command-wifi-watchdog" "$lib/"
install -m644 "$repo/components/pi5/wifi-watchdog/command-wifi-watchdog.service" "$units/"
install -d "$units/multi-user.target.wants" "$units/local-fs.target.wants"
ln -s ../command-wifi-watchdog.service "$units/multi-user.target.wants/command-wifi-watchdog.service"
ln -s '../usr-local-bin-command\x2dos\x2dsession.mount' \
    "$units/local-fs.target.wants/usr-local-bin-command\\x2dos\\x2dsession.mount"
# polkit: the same rules for the desk account deck instead of steamos
for rule in "$switch/60-command-desktop-switch.rules" "$gaming/quiet/61-command-game-quiet.rules"; do
    [[ $(grep -c 'subject.user == "steamos"' "$rule") == 1 ]] || { echo "stage-run.sh: $rule changed" >&2; exit 1; }
    sed 's/subject.user == "steamos"/subject.user == "deck"/' "$rule" >"$out/polkit-1/rules.d/${rule##*/}"
done

if [[ -n $cxx ]]; then
    flags=(-std=c++20 -O2 -Wall -Wextra -Werror -static -s)
    "$cxx" "${flags[@]}" "$gaming/quiet/command-game-quiet.cpp" -o "$bin/command-game-quiet"
    "$cxx" "${flags[@]}" "$gaming/runtime/steam-check.cpp" -o "$bin/command-steam-check"
    "$cxx" "${flags[@]}" "$switch/desktop-ready.cpp" -o "$lib/command-desktop-ready"
    "$cxx" "${flags[@]}" "$repo/components/intel/src/session.cpp" -o "$bin/command-os-session"
else
    echo "stage-run.sh: no CXX: desktop-ready, command-game-quiet, command-steam-check and command-os-session not built" >&2
fi

chmod -R u=rwX,go=rX "$out"
(cd "$out" && find . -type f ! -name MANIFEST | LC_ALL=C sort | while IFS= read -r f; do
    if command -v sha256sum >/dev/null; then sha256sum "$f"; else shasum -a 256 "$f"; fi
done) >"$out/MANIFEST"
chmod 644 "$out/MANIFEST"
echo "stage-run.sh: $(grep -c . "$out/MANIFEST") files in $out"
