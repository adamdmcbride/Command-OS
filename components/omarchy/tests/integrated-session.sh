#!/usr/bin/env bash
# Run as the normal seat user in a SteamOS image with the immutable Omarchy release mounted.
set -euo pipefail
work=$(mktemp -d "${XDG_RUNTIME_DIR:?}/omarchy-test.XXXXXX")
server=
cleanup() {
    if [[ -n $server ]]; then kill "$server" 2>/dev/null || :; fi
    rm -rf -- "$work"
}
trap cleanup EXIT
export HOME=$work/host XDG_RUNTIME_DIR=$work/runtime COMMAND_OMARCHY_PROFILE=$work/profile
unset XDG_DATA_HOME XDG_CONFIG_HOME XDG_STATE_HOME XDG_CACHE_HOME XAUTHORITY
mkdir -m700 "$HOME" "$XDG_RUNTIME_DIR" "$XDG_RUNTIME_DIR/command-os"
capsule=/usr/bin/command-omarchy-session
mkdir -p "$HOME"/{Documents,"Local Downloads",Games,Pictures,.steam,.config}
printf '%s\n' 'XDG_DOWNLOAD_DIR="$HOME/Local Downloads"' > "$HOME/.config/user-dirs.dirs"
printf 'host draft\n' > "$HOME/Documents/shared"
QT_PLUGIN_PATH=/steam/stale QML2_IMPORT_PATH=/steam/stale QT_IM_MODULE=steam STEAM_RUNTIME=/steam/stale \
    "$capsule" --run /usr/bin/bash -ec '[[ ! -v QT_PLUGIN_PATH && ! -v QML2_IMPORT_PATH && ! -v QT_IM_MODULE && ! -v STEAM_RUNTIME ]]'
mkdir -p "$COMMAND_OMARCHY_PROFILE/home/Documents"
printf 'old desktop draft\n' > "$COMMAND_OMARCHY_PROFILE/home/Documents/shared"
python3 - "$XDG_RUNTIME_DIR" <<'PY' &
import json
import socket
import sys
from pathlib import Path
root = Path(sys.argv[1])
with socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET) as server:
    server.bind(str(root / "command-os/session.sock"))
    server.listen()
    with (root / "received.jsonl").open("w", buffering=1) as out:
        while True:
            conn, _ = server.accept()
            with conn:
                request = json.loads(conn.recv(4096))
                print(json.dumps(request), file=out)
                conn.sendall(b"{}")
PY
server=$!
for ((i=0; i<50; i++)); do [[ -S $XDG_RUNTIME_DIR/command-os/session.sock ]] && break; sleep .1; done
[[ -S $XDG_RUNTIME_DIR/command-os/session.sock ]]
# Model Steam's first, atomic installation while a desktop process is alive.
"$capsule" --run bash -eu -c '
    [[ $(cat "$HOME/Documents/shared") == "host draft" ]]
    [[ $(cat /mnt/omarchy-previous/Documents/shared) == "old desktop draft" ]]
    echo from-desktop > "$HOME/Pictures/writeback"
    echo from-desktop > "$HOME/Games/writeback"
    echo from-desktop > "$HOME/Downloads/writeback"
    echo from-desktop > "$HOME/.steam/writeback"
    touch "$XDG_RUNTIME_DIR/desktop-running"
    for ((i=0; i<150; i++)); do [[ -f $HOME/.steam/steam/steamapps/shared ]] && break; sleep .1; done
    [[ $(cat "$HOME/.steam/steam/steamapps/shared") == steam-library ]]
    [[ $(cat "$HOME/.local/share/Steam/steamapps/shared") == steam-library ]]
    [[ -s /mnt/command-host/steam.png ]]
    for id in command-os-steam command-os-return-to-gaming; do
        entry=$(python3 -c "from gi.repository import GioUnix; import sys; print(GioUnix.DesktopAppInfo.new(sys.argv[1]).get_filename())" "$id.desktop")
        [[ $entry == /mnt/command-omarchy/share/applications/* ]]
        desktop-file-validate "$entry"
        gio launch "$entry"
    done
    Hyprland --verify-config --config /mnt/command-omarchy/omarchy-session.lua | grep -F "config ok"
    [[ $(stat -c "%a %u" /tmp/.X11-unix) == "700 $(id -u)" ]]
    python3 -c "import os,socket; s=[socket.socket(socket.AF_UNIX) for i in range(2)]; s[0].bind(os.environ[\"XDG_RUNTIME_DIR\"]+\"/wayland-test\"); s[1].bind(\"/tmp/.X11-unix/X76\"); s[0].close(); s[1].close()"
    DISPLAY=:76 WAYLAND_DISPLAY=wayland-test HYPRLAND_INSTANCE_SIGNATURE=test /mnt/command-omarchy/command-omarchy-ready
' &
desktop=$!
for ((i=0; i<100; i++)); do [[ -f $XDG_RUNTIME_DIR/desktop-running ]] && break; sleep .1; done
[[ -f $XDG_RUNTIME_DIR/desktop-running ]]
mkdir -p "$HOME/.local/share/.staging/steamapps"
echo steam-library > "$HOME/.local/share/.staging/steamapps/shared"
mv -T "$HOME/.local/share/.staging" "$HOME/.local/share/Steam"
# The actual Frame wrapper writes this link with the seat's canonical home.
ln -s "/home/$(id -un)/.local/share/Steam" "$HOME/.steam/steam"
wait "$desktop"
for path in Pictures/writeback Games/writeback "Local Downloads/writeback" .steam/writeback; do
    [[ $(cat "$HOME/$path") == from-desktop ]]
done
[[ -S $XDG_RUNTIME_DIR/command-omarchy/X11-unix/X76 ]]
python3 - "$XDG_RUNTIME_DIR/received.jsonl" <<'PY'
import json
import sys
rows = [json.loads(line) for line in open(sys.argv[1])]
assert sorted((r["action"], r["mode"]) for r in rows if r["action"] == "switch") == [("switch", "gaming"), ("switch", "steam")]
ready, = [r for r in rows if r["action"] == "ready"]
assert (ready["DISPLAY"], ready["WAYLAND_DISPLAY"], ready["HYPRLAND_INSTANCE_SIGNATURE"]) == (":76", "wayland-test", "test")
print("PASS both actual desktop entries delivered the expected Steam requests and the display-ready message")
PY
chmod 750 "$XDG_RUNTIME_DIR/command-omarchy"
if "$capsule" --run true; then echo 'A nonprivate bridge was accepted' >&2; exit 1; fi
echo 'PASS live shared Steam installation, bidirectional files, prior profile, private sockets and permission rejection'
