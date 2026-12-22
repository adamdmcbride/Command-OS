#!/usr/bin/env bash
# Run inside the closure under dbus-run-session. All output lives in the isolated profile.
set -euo pipefail
work=$(mktemp -d "$HOME/omarchy-smoke.XXXXXX")
echo "output=$work"
uid=$(id -u)
export XDG_RUNTIME_DIR=$(mktemp -d "/run/user/$uid/t.XXXX")
swpid= hyprpid= footpid=
finish() {
    find "$XDG_RUNTIME_DIR/hypr" -name hyprland.log -exec cp {} "$work/hyprland-detail.log" \; 2>/dev/null || :
    if [[ -n $footpid ]]; then kill "$footpid" 2>/dev/null || :; fi
    if [[ -n $hyprpid ]]; then kill "$hyprpid" 2>/dev/null || :; fi
    if [[ -n $swpid ]]; then kill "$swpid" 2>/dev/null || :; fi
    sleep 0.2
    rm -rf "$XDG_RUNTIME_DIR"
}
trap finish EXIT
export XDG_CURRENT_DESKTOP=Hyprland
if [[ -e /dev/dri/renderD128 ]]; then
    export WLR_RENDERER=gles2 WLR_RENDER_DRM_DEVICE=/dev/dri/renderD128
else
    export WLR_RENDERER=pixman LIBGL_ALWAYS_SOFTWARE=1 QT_QUICK_BACKEND=software
fi
cat > "$work/sway.conf" <<'EOF'
output HEADLESS-1 mode 1280x720
seat seat0 hide_cursor 10
EOF
labwc=/mnt/command-omarchy/labwc/usr/bin/labwc
if [[ -x $labwc ]]; then
    mkdir -p "$work/labwc"
    touch "$work/labwc/autostart"
    env LD_LIBRARY_PATH=/mnt/command-omarchy/labwc/usr/lib WLR_BACKENDS=headless WLR_HEADLESS_OUTPUTS=1 WLR_LIBINPUT_NO_DEVICES=1 "$labwc" -C "$work/labwc" >"$work/parent.log" 2>&1 &
else
    env WLR_BACKENDS=headless WLR_HEADLESS_OUTPUTS=1 WLR_LIBINPUT_NO_DEVICES=1 sway -c "$work/sway.conf" >"$work/parent.log" 2>&1 &
fi
swpid=$!
for i in {1..60}; do
    parent=$(find "$XDG_RUNTIME_DIR" -type s -name 'wayland-*' -print -quit)
    [[ -n $parent ]] && break
    kill -0 "$swpid" 2>/dev/null || { tail -20 "$work/parent.log"; exit 1; }
    sleep 0.2
done
[[ -S $parent ]]
export WAYLAND_DISPLAY=${parent##*/}
env AQ_TRACE=1 start-hyprland -- --config /mnt/command-omarchy/omarchy-session.lua >"$work/hyprland.log" 2>&1 &
hyprpid=$!
for i in {1..100}; do
    socket=$(find "$XDG_RUNTIME_DIR" -name .socket.sock -type s -print -quit)
    if [[ -n $socket ]]; then
        sig=$(basename "$(dirname "$socket")")
        if hyprctl -i "$sig" -j monitors >"$work/monitors.json" 2>/dev/null && jq -e 'length>0' "$work/monitors.json" >/dev/null 2>&1; then break; fi
    fi
    kill -0 "$hyprpid" 2>/dev/null || { cat "$work/hyprland.log" | tail -30; exit 1; }
    sleep 0.2
done
jq -e 'length>0' "$work/monitors.json"
export HYPRLAND_INSTANCE_SIGNATURE=$sig
hyprctl -j instances > "$work/instances.json"
child=$(find "$XDG_RUNTIME_DIR" -mindepth 1 -maxdepth 1 -type s -name 'wayland-*' ! -name "$WAYLAND_DISPLAY" -printf '%f\n' | head -1)
[[ -S "$XDG_RUNTIME_DIR/$child" ]]
export WAYLAND_DISPLAY=$child
foot -a command-smoke --title 'Command OS session smoke' -e sleep 90 >"$work/foot.log" 2>&1 &
footpid=$!
for i in {1..180}; do
    hyprctl -j clients >"$work/clients.json"
    hyprctl -j layers >"$work/layers.json"
    if jq -e 'any(.[];.class=="command-smoke")' "$work/clients.json" >/dev/null && grep -iq 'omarchy-bar' "$work/layers.json"; then break; fi
    sleep 0.2
done
jq -e 'any(.[];.class=="command-smoke")' "$work/clients.json"
grep -iq 'omarchy-bar' "$work/layers.json"
# The shell publishes the bar before its introductory cover finishes fading.
# Wait for the rendered workspace. The logo cover has just a handful of colors.
for i in {1..24}; do
    grim "$work/desktop-with-terminal.png"
    if [[ $(magick identify -format '%k' "$work/desktop-with-terminal.png") -gt 128 ]]; then break; fi
    sleep 1
done
kill "$footpid"
wait "$footpid" || :
footpid=
sleep 1
grim "$work/desktop.png"
[[ -s $work/desktop.png ]]
colors=$(magick identify -format '%k' "$work/desktop.png")
echo "desktop colors=$colors"
[[ $colors -gt 128 ]]
echo "PASS nested output, native application, Omarchy shell layers, desktop capture"
