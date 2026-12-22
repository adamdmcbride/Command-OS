#!/usr/bin/env bash
# Off-Pi tests for the desktop switch, Gaming Mode and command-play.
# systemctl, chvt, loginctl, gamescope, Steam and the game are stubs on PATH
# (tests/stubs). Needs Linux, a C++20 compiler, bash 4.4+ and perl.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
src=$(cd "$here/.." && pwd)
overlay=$(cd "$src/../../../overlay/usr/local" && pwd)
stubs=$here/stubs
pass=0 fail=0
work=$(cd "$(mktemp -d "${TMPDIR:-/tmp}/gaming-mode-tests.XXXXXX")" && pwd -P)
trap 'teardown; kill $(jobs -p) 2>/dev/null; rm -rf "$work"' EXIT
export COMMAND_GAMING_READY=$work/check FAKE_GAMESCOPE_SERVER=$work/compositor
"${HOSTCXX:-c++}" -std=c++20 -Wall -Wextra -Werror "$src/desktop-ready.cpp" -o "$COMMAND_GAMING_READY" || exit 1
"${HOSTCXX:-c++}" -std=c++20 -Wall -Wextra -Werror "$here/compositor.cpp" -o "$FAKE_GAMESCOPE_SERVER" || exit 1

n=0
teardown() {
    # Stop everything the last fake machine started.
    [[ -n ${FAKE:-} && -d $FAKE ]] || return 0
    local p
    for p in $(cat "$FAKE/procs" "$FAKE"/pids/* "$FAKE/kwin.pid" "$FAKE/window.pid" 2>/dev/null); do
        kill -KILL "$p" 2>/dev/null
    done
    wait 2>/dev/null
}
setup() {
    # A fresh fake machine: /run, /sys, systemd's unit table, and a KDE desktop.
    teardown
    n=$((n + 1))
    export FAKE=$work/m$n
    setup_body
}
setup_body() {
    export COMMAND_DESKTOP_READY=/usr/bin/true
    export COMMAND_SWITCH_RUN=$FAKE/run COMMAND_SWITCH_SYS=$FAKE/sys
    export COMMAND_SWITCH_SELF=$src/switch-desktop SWITCH=$src/switch-desktop
    export SESSION=$src/command-gaming-session
    export COMMAND_GAMING_TIMEOUT=3 COMMAND_SWITCH_POLL=0.05 COMMAND_PLAY_POLL=0.05
    export COMMAND_GAMESCOPE=$stubs/gamescope COMMAND_OS_GRAPHICS=$stubs/graphics
    export COMMAND_STEAM=$stubs/steam COMMAND_GAMING_BASE=$FAKE/base
    export COMMAND_GAMING_CARD=$FAKE/dev/card2 COMMAND_GAMING_PATH=$stubs:$PATH
    export COMMAND_PLAY_DIR=$FAKE/user/command-play COMMAND_PLAY_APPS=$FAKE/apps
    export COMMAND_GAME_QUIET=$FAKE/none HOME=$FAKE/home
    export PATH=$stubs:$PATH
    unset COMMAND_GAMING_SESSION GAMESCOPE_WAYLAND_DISPLAY COMMAND_PLAY FAKE_GAMESCOPE SteamAppId
    mkdir -p "$FAKE"/{run,units,pids,installed,base,dev,user,home} "$FAKE/sys/class/tty/tty0" \
        "$FAKE/sys/class/drm/card2-HDMI-A-2"
    chmod 700 "$FAKE/user"
    : >"$FAKE/dev/card2"
    echo enabled >"$FAKE/sys/class/drm/card2-HDMI-A-2/enabled"
    echo tty1 >"$FAKE/sys/class/tty/tty0/active"
    : >"$FAKE/calls"
    : >"$FAKE/queue"
    : >"$FAKE/installed/command-desktop-switch@.service"
    systemctl start "${FAKE_KDE_UNIT:-command-kde-console.service}"
    sleep 1000 &
    echo $! >"$FAKE/window.pid" # a KDE window with unsaved work
    kwin=$(<"$FAKE/kwin.pid")
    : >"$FAKE/calls"
}

ok() { echo "PASS $1"; pass=$((pass + 1)); }
bad() {
    echo "FAIL $1: $2"
    fail=$((fail + 1))
    { grep -E "^(game|quiet)" "$FAKE/calls"; cat "$FAKE/switch.log" "$FAKE/session.log" "$FAKE/play.log"; } 2>/dev/null |
        sed 's/^/    /' | tail -15
}
check() { # check NAME CONDITION...
    local name=$1
    shift
    if eval "$@"; then ok "$name"; else bad "$name" "$*"; fi
}
vt() { local t; read -r t <"$FAKE/sys/class/tty/tty0/active"; echo "${t#tty}"; }
unit() { systemctl is-active "$1" 2>/dev/null; }
kde_alive() {
    [[ $(unit "${FAKE_KDE_UNIT:-command-kde-console.service}") == active && $(<"$FAKE/kwin.pid") == "$kwin" ]] &&
        kill -0 "$kwin" 2>/dev/null && kill -0 "$(<"$FAKE/window.pid")" 2>/dev/null
}
# Run the returns that units queued (OnSuccess/OnFailure=command-desktop-switch@back).
drain() {
    local i
    for ((i = 0; i < 100; i++)); do
        [[ -n $(compgen -G "$FAKE/pids/command-gaming@*") ]] || break
        sleep 0.05
    done
    while [[ -s $FAKE/queue ]]; do
        : >"$FAKE/queue"
        closefds "$SWITCH" back >>"$FAKE/switch.log" 2>&1
    done
}
switch() { closefds "$SWITCH" "$@" >>"$FAKE/switch.log" 2>&1; }
quit_steam() { : >"$FAKE/steam-quit"; drain; }

# A systemd start can fail, or succeed without a usable compositor.
setup
export COMMAND_DESKTOP_READY=$FAKE/missing
check "missing readiness check leaves Plasma in place" \
    '! switch omarchy && kde_alive && ! grep -q "^stop " "$FAKE/calls"'
setup
: >"$FAKE/refuse-command-omarchy-console.service"
check "failed Omarchy start restores Plasma" \
    '! switch omarchy && [[ $(unit command-kde-console.service) == active && $(vt) == 1 ]]'
setup
switch omarchy
export COMMAND_DESKTOP_READY=/usr/bin/false
check "failed Plasma readiness restores Omarchy" \
    '! switch kde && [[ $(unit command-kde-console.service) == inactive && $(unit command-omarchy-console.service) == active ]]'
unset COMMAND_DESKTOP_READY

# --- each switch direction ---------------------------------------------------
setup
switch gaming
check "kde to gaming: tty2 in front, Steam Big Picture on Gamescope DRM" \
    '[[ $(vt) == 2 && $(unit command-gaming@steam.service) == active ]] &&
     grep -q "gamescope --backend drm -O HDMI-A-2,HDMI-A-1 -w 1280 -h 720 -R $FAKE/run/command-gaming/display[.][[:alnum:]]* -e" "$FAKE/calls" &&
     grep -q "steam -gamepadui COMMAND_GAMING_SESSION=1" "$FAKE/calls" &&
     grep -q -- "-- /usr/bin/env PATH=/usr/local/lib/command-os/session-helpers:" "$FAKE/calls"'
check "kde to gaming: KDE kept running underneath (same kwin, window open)" kde_alive
check "kde to gaming: the safety guard was armed and disarmed" \
    'grep -q "systemd-run.*--unit=command-gaming-guard.*guard" "$FAKE/calls" &&
     [[ -e $COMMAND_SWITCH_RUN/command-gaming-switch/confirmed ]]'
# Steam's "Switch to Desktop": the overlay helper asks for back.
sed "s#/usr/bin/systemctl#$stubs/systemctl#" "$overlay/lib/command-os/session-helpers/steamos-session-select" \
    >"$FAKE/session-select"
COMMAND_GAMING_SESSION=1 sh "$FAKE/session-select" plasma
for ((i = 0; i < 100; i++)); do [[ $(vt) == 1 ]] && break; sleep 0.05; done
drain
check "gaming to kde via Steam's Switch to Desktop" \
    '[[ $(vt) == 1 && $(unit command-gaming@steam.service) != active ]] && kde_alive &&
     [[ ! -e $COMMAND_SWITCH_RUN/command-gaming-switch/from ]]'
check "Return to Gaming Mode from inside Gaming Mode does nothing" \
    'COMMAND_GAMING_SESSION=1 sh "$FAKE/session-select" gamescope'

setup
switch gaming
quit_steam
check "quitting Steam returns to KDE (OnSuccess)" '[[ $(vt) == 1 ]] && kde_alive'

# Only revert Steam's known change to a native ARM client's channel.
for change in steamdeck_stable user_choice link intel; do
    setup
    mkdir -p "$HOME/.steam" "$HOME/custom"/{package,steamrtarm64}
    ln -s "$HOME/custom" "$HOME/.steam/steam"
    [[ $change == intel ]] || ln -s /usr/bin/true "$HOME/custom/steamrtarm64/steam"
    beta=$HOME/custom/package/beta
    printf 'arm-channel\n' >"$beta"
    cp "$beta" "$FAKE/before"
    switch gaming
    case $change in
        link) echo steamdeck_stable >"$FAKE/other"; ln -sf "$FAKE/other" "$beta" ;;
        user_choice) echo user_choice >"$beta" ;;
        *) echo steamdeck_stable >"$beta" ;;
    esac
    quit_steam
    case $change in
        steamdeck_stable) check "restore exact ARM channel bytes through the Steam link" 'cmp "$FAKE/before" "$beta"' ;;
        link) check "leave replaced channel links untouched" '[[ -L $beta && $(<"$FAKE/other") == steamdeck_stable ]]' ;;
        user_choice) check "preserve user channel changes" '[[ $(<"$beta") == user_choice ]]' ;;
        intel) check "leave the Intel client channel alone" '[[ $(<"$beta") == steamdeck_stable ]]' ;;
    esac
done

setup
switch gaming
switch kde
drain
check "gaming to kde from the switcher" \
    '[[ $(vt) == 1 && $(unit command-gaming@steam.service) != active ]] && kde_alive &&
     grep -qx "shutdown display=:9 wayland=gamescope-1" "$FAKE/calls"'

setup
switch omarchy
switch gaming
check "omarchy to gaming" '[[ $(vt) == 2 && $(unit command-omarchy-console.service) == active ]]'
quit_steam
check "gaming returns to omarchy, the desktop it came from" \
    '[[ $(vt) == 1 && $(unit command-omarchy-console.service) == active && $(unit command-kde-console.service) != active ]]'

setup
switch gaming
switch omarchy
drain
check "gaming to omarchy from the switcher" \
    '[[ $(vt) == 1 && $(unit command-omarchy-console.service) == active && $(unit command-gaming@steam.service) != active ]]'

setup
switch gaming
chvt 1 # Ctrl+Alt+F1 while Gaming Mode keeps running
switch gaming
check "asking for Gaming Mode again brings the open one back" \
    '[[ $(vt) == 2 && $(grep -c "^gamescope " "$FAKE/calls") == 1 ]]'
chvt 1
echo disabled >"$FAKE/sys/class/drm/card2-HDMI-A-2/enabled"
check "an unlit resumed VT returns to KDE without closing Steam" \
    '! COMMAND_GAMING_TIMEOUT=1 switch gaming && [[ $(vt) == 1 && $(unit command-gaming@steam.service) == active ]] && kde_alive'
quit_steam

setup
: >"$FAKE/desktop-steam"
switch gaming
check "a Steam client open on the desktop is closed first" \
    '[[ $(vt) == 2 && ! -e $FAKE/desktop-steam ]]'

setup
systemctl start command-gaming@steam.service
check "the gaming unit does not start outside the switch (condition)" \
    '[[ $(unit command-gaming@steam.service) != active && $(vt) == 1 ]]'

# --- failure fallback, timeout, crash, interruption -----------------------------
setup
FAKE_GAMESCOPE=fail switch gaming
rc=$?
drain
check "gamescope fails to start: switch fails and KDE is back" \
    '[[ $rc != 0 && $(vt) == 1 && $(unit command-gaming@steam.service) != active ]] && kde_alive &&
     [[ ! -e $COMMAND_SWITCH_RUN/command-gaming-switch/from ]]'

for fault in partial malformed absent wrong-peer; do
    setup
    COMMAND_GAMING_TIMEOUT=1 FAKE_GAMESCOPE=$fault switch gaming
    rc=$?
    drain
    check "Gaming Mode rejects $fault display notification" \
        '[[ $rc != 0 && $(vt) == 1 && ! -e $COMMAND_SWITCH_RUN/command-gaming-switch/confirmed ]] && kde_alive'
done
setup
COMMAND_GAMING_TIMEOUT=1 FAKE_SESSION_UID=1001 switch gaming
rc=$?
drain
check "another account on tty2 cannot confirm Gaming Mode" '[[ $rc != 0 && $(vt) == 1 ]] && kde_alive'
setup
COMMAND_GAMING_TIMEOUT=1 FAKE_SESSION_ACTIVE=no switch gaming
rc=$?
drain
check "an inactive logind session cannot confirm Gaming Mode" '[[ $rc != 0 && $(vt) == 1 ]] && kde_alive'

setup
start=$SECONDS
FAKE_GAMESCOPE=noready switch gaming
rc=$?
drain
check "screen not confirmed within the timeout: KDE is back" \
    '[[ $rc != 0 && $(vt) == 1 && $(unit command-gaming@steam.service) != active ]] && kde_alive &&
     (( SECONDS - start >= 3 && SECONDS - start < 20 ))'

setup
switch gaming
kill -KILL "$(<"$FAKE/gamescope.pid")"
drain
check "Gaming Mode crashes: OnFailure returns to KDE" \
    '[[ $(vt) == 1 ]] && kde_alive && grep -q "command-gaming@steam.service rc=[1-9]" "$FAKE/queue.all"'

setup
switch gaming
systemctl stop command-kde-console.service # KDE did not survive the VT switch
quit_steam
check "a desktop that died under Gaming Mode is started again" \
    '[[ $(vt) == 1 && $(unit command-kde-console.service) == active ]]'

setup
FAKE_GAMESCOPE=noready closefds "$SWITCH" gaming >>"$FAKE/switch.log" 2>&1 &
sw=$!
sleep 0.6
kill -TERM "$sw"
wait "$sw"
drain
check "interrupted switch (SIGTERM): KDE is back" \
    '[[ $(vt) == 1 && $(unit command-gaming@steam.service) != active ]] && kde_alive'

setup
FAKE_GAMESCOPE=noready closefds "$SWITCH" gaming >>"$FAKE/switch.log" 2>&1 &
sw=$!
sleep 0.6
kill -KILL "$sw"
wait "$sw" 2>/dev/null
check "killed switch leaves the guard armed" \
    '[[ $(vt) == 2 && -e $COMMAND_SWITCH_RUN/command-gaming-switch/from ]]'
switch guard # the timer fires
drain
check "the guard timer puts KDE back after a killed switch" \
    '[[ $(vt) == 1 && $(unit command-gaming@steam.service) != active ]] && kde_alive'

setup
switch gaming
switch guard
check "the guard leaves a confirmed Gaming Mode alone" '[[ $(vt) == 2 ]]'

# --- command-play -------------------------------------------------------------
play() { closefds "$overlay/bin/command-play" "$@" 2>>"$FAKE/play.log"; }
G=$stubs/game

setup
mkdir -p "$FAKE/home/dir"
(cd "$FAKE/home/dir" && KEEP_ME=yes play -- "$G" one 7 0.3)
rc=$?
drain
check "command-play: a full-screen game runs in Gaming Mode with only the game" \
    'grep -q "game one nested=1 display=:9 cwd=$FAKE/home/dir keep=yes" "$FAKE/calls" &&
     grep -q "gamescope --backend drm .*--expose-wayland" "$FAKE/calls" &&
     ! grep -q "steam -gamepadui" "$FAKE/calls"'
check "command-play: the game's exit status comes back and so does KDE" \
    '[[ $rc == 7 && $(vt) == 1 ]] && kde_alive && [[ ! -e $COMMAND_PLAY_DIR/current ]]'

setup
play -- "$G" quick 0 0
rc=$?
drain
check "command-play: a game that ends at once still returns cleanly" \
    '[[ $rc == 0 && $(vt) == 1 && $(grep -c "game quick" "$FAKE/calls") == 1 ]] && kde_alive'

windowed_case() { # NAME, then how to ask
    local name=$1
    shift
    setup
    "$@"
    check "command-play windowed ($name): runs on the desktop, no switch" \
        'grep -q "game w nested=0" "$FAKE/calls" && ! grep -q "command-desktop-switch@play" "$FAKE/calls" && [[ $(vt) == 1 ]]'
}
windowed_case flag play --windowed -- "$G" w 0
windowed_case env env COMMAND_PLAY=windowed "$overlay/bin/command-play" -- "$G" w 0
windowed_case "apps file" eval 'echo "windowed game" >"$COMMAND_PLAY_APPS"; play -- "$G" w 0'
windowed_case "steam appid" eval 'echo "windowed steam:440" >"$COMMAND_PLAY_APPS"; SteamAppId=440 play -- "$G" w 0'
windowed_case "desktop key" eval 'printf "[Desktop Entry]\nX-Command-Fullscreen=false\n" >"$FAKE/w.desktop"; play --desktop "$FAKE/w.desktop" -- "$G" w 0'

setup
echo "windowed game" >"$COMMAND_PLAY_APPS"
play --fullscreen -- "$G" f 0
drain
check "command-play: --fullscreen beats the apps file" 'grep -q "game f nested=1" "$FAKE/calls"'

setup
rm "$FAKE/installed/command-desktop-switch@.service"
play -- "$G" w 0
check "command-play: without Gaming Mode installed the game runs on the desktop" \
    'grep -q "game w nested=0" "$FAKE/calls"'

setup
COMMAND_GAMING_SESSION=1 play -- "$G" n 0
check "nested: a game started inside Gaming Mode does not switch again" \
    'grep -q "game n nested=1" "$FAKE/calls" && ! grep -q "systemctl" "$FAKE/calls"'
setup
GAMESCOPE_WAYLAND_DISPLAY=gamescope-0 play -- "$G" n 0
check "nested: any Gamescope child counts as inside" '! grep -q "systemctl" "$FAKE/calls"'
setup
switch gaming
# A game launched from Steam Big Picture, with "command-play -- %command%".
COMMAND_GAMING_SESSION=1 play -- "$G" n 0
check "nested: from Steam in Gaming Mode the game just runs there" \
    '[[ $(vt) == 2 && $(grep -c "^gamescope " "$FAKE/calls") == 1 ]]'

setup
play -- "$G" first 0 2 &
first=$!
for ((i = 0; i < 100; i++)); do [[ -e $COMMAND_SWITCH_RUN/command-gaming-switch/confirmed ]] && break; sleep 0.05; done
play -- "$G" second 0 0
second=$?
switch gaming
busy=$?
wait "$first"
first=$?
check "opening Steam cannot claim an existing standalone game as Big Picture" '[[ $busy == 75 ]]'
drain
check "two games at once: the second is refused while the first owns Gaming Mode" \
    '[[ $second == 75 && $first == 0 && $(vt) == 1 ]] && ! grep -q "game second" "$FAKE/calls" && kde_alive'

setup
switch gaming
play -- "$G" s 0
rc=$?
check "command-play while Steam Gaming Mode is open is refused (75)" '[[ $rc == 75 && $(vt) == 2 ]] && ! grep -q "game s" "$FAKE/calls"'

setup
FAKE_GAMESCOPE=fail play -- "$G" fb 3
rc=$?
drain
check "command-play: Gaming Mode fails, KDE is back and the game runs on the desktop" \
    '[[ $rc == 3 && $(vt) == 1 ]] && kde_alive && grep -q "game fb nested=0" "$FAKE/calls"'

setup
closefds "$overlay/bin/command-play" -- "$G" long 0 30 2>>"$FAKE/play.log" &
p=$! # command-play itself (closefds execs it)
for ((i = 0; i < 100; i++)); do [[ -e $COMMAND_SWITCH_RUN/command-gaming-switch/confirmed ]] && break; sleep 0.05; done
kill -TERM "$p"
wait "$p"
for ((i = 0; i < 200; i++)); do [[ $(vt) == 1 ]] && break; sleep 0.05; done
drain
check "command-play interrupted (Steam stops the game): the game ends and KDE is back" \
    '[[ $(vt) == 1 && $(unit command-gaming@play.service) != active ]] && kde_alive'

setup
export COMMAND_GAME_QUIET=$stubs/command-game-quiet
play --windowed -- "$G" q1 0
play -- "$G" q2 0
drain
check "quiet mode wraps the game, on the desktop and in Gaming Mode" \
    'grep -q "quiet run $G" "$FAKE/calls" && [[ $(grep -c "^quiet run" "$FAKE/calls") == 2 ]] &&
     grep -q "game q2 nested=1" "$FAKE/calls"'
export COMMAND_GAME_QUIET=$FAKE/none

# --- the Command game launcher hands itself to command-play ----------------------
setup
mkdir -p "$FAKE/bin"
sed "s#^PLAY=.*#PLAY=\"$overlay/bin/command-play\"#" "$overlay/bin/command-os-pi-game" >"$FAKE/bin/pi-game"
out=$(COMMAND_PLAY=windowed python3 - "$FAKE/bin/pi-game" <<'EOF'
import runpy, sys, os
# Load only the helpers; record what full_screen() would execute.
g = runpy.run_path(sys.argv[1], run_name="probe")
calls = []
os.execv = lambda path, argv: calls.append(argv)
class A: headless = False; windowed = False; runtime = "/r"; client = ["--", "/usr/bin/true"]
g["full_screen"](A)
print(calls[0][:4], calls[0][-4:])
A.windowed = True; calls.clear(); g["full_screen"](A); print(len(calls))
os.environ["COMMAND_GAMING_SESSION"] = "1"; A.windowed = False; g["full_screen"](A); print(len(calls))
EOF
)
check "command-os-pi-game goes through command-play, once" \
    '[[ $out == *"--name"*"command-game"*"--windowed"* && $(echo "$out" | tail -2 | tr -d "\n") == 00 ]]'

# --- the same scripts with another machine's switch.env (the MacBook) ----------------
# components/intel/macbookpro11/run/switch.env, with its paths moved into the fake machine.
mac_env=$src/../../../../intel/macbookpro11/run/switch.env
if [[ -r $mac_env ]]; then
    setup_mac() {
        teardown
        n=$((n + 1))
        export FAKE=$work/m$n FAKE_KDE_UNIT=command-seat.service
        setup_body
        sed -e "s#/run/command-os/#$FAKE/installed-run/#g" -e "s#/dev/dri/card0#$FAKE/dev/card0#" \
            -e "s#/usr/bin/gamescope#$stubs/gamescope#" "$mac_env" >"$FAKE/mac.env"
        export COMMAND_SWITCH_SETTINGS=$FAKE/mac.env
        # The Mac's own values come from its switch.env, not from the Pi values the tests set.
        unset COMMAND_GAMESCOPE COMMAND_GAMING_CARD COMMAND_OS_GRAPHICS
        mkdir -p "$FAKE/installed-run/bin" "$FAKE/installed-run/lib/session-helpers" "$FAKE/sys/class/drm/card0-eDP-1"
        printf '%s\n' '#!/usr/bin/env bash' '{ echo "graphics=$0"; env; } >"$FAKE/session.env"' \
            '[[ $1 == -- ]] && shift' 'exec "$@"' >"$FAKE/installed-run/bin/command-os-graphics"
        chmod +x "$FAKE/installed-run/bin/command-os-graphics"
        install -m755 "$src/../../../../pi5/fan/command-fan-max" "$FAKE/installed-run/bin/"
        export COMMAND_FAN_REQUEST=$FAKE/request
        : >"$COMMAND_FAN_REQUEST"
        echo active >"$FAKE/units/command-cooling.service"
        rm -rf "$FAKE/sys/class/drm/card2-HDMI-A-2"
        echo enabled >"$FAKE/sys/class/drm/card0-eDP-1/enabled"
        : >"$FAKE/dev/card0"
    }
    setup_mac
    switch gaming
    check "mac: kde to Steam on eDP-1 at 800p30 under a cooling request" \
        '[[ $(vt) == 2 && $(unit command-gaming@steam.service) == active ]] &&
         grep -q "^gamescope --backend drm -O eDP-1 -w 1280 -h 800 -R $FAKE/run/command-gaming/display[.][[:alnum:]]* -r 30 -e" "$FAKE/calls" &&
         ! /usr/bin/flock -n "$COMMAND_FAN_REQUEST" true &&
         grep -q "steam -gamepadui COMMAND_GAMING_SESSION=1" "$FAKE/calls" && kde_alive'
    check "mac: no Pi-only V3D variable, the Mac's graphics wrapper and session helpers" \
        '! grep -Eq "^(V3D_DEBUG|GAMESCOPE_SCRIPT_PATH)=" "$FAKE/session.env" && grep -q "^graphics=$FAKE/installed-run/bin/command-os-graphics" "$FAKE/session.env" &&
         grep -q -- "PATH=$FAKE/installed-run/lib/session-helpers:" "$FAKE/calls"'
    quit_steam
    check "mac: quitting Steam returns to KDE and releases cooling" \
        '[[ $(vt) == 1 ]] && kde_alive && /usr/bin/flock -n "$COMMAND_FAN_REQUEST" true'
    play -- "$G" native 0 0.4
    drain
    check "mac: standalone game retains native resolution" \
        'grep -q "^gamescope --backend drm -O eDP-1 -w 2560 -h 1600 .* --expose-wayland" "$FAKE/calls" && kde_alive'
    switch omarchy
    check "mac: kde to omarchy stops command-seat, starts command-omarchy-console, no inner unit" \
        '[[ $(unit command-omarchy-console.service) == active && $(unit command-seat.service) != active ]] &&
         ! grep -q "stop command-kde-inner" "$FAKE/calls"'
    switch kde
    check "mac: omarchy to kde starts command-seat again" \
        '[[ $(unit command-seat.service) == active && $(unit command-omarchy-console.service) != active ]]'
    export COMMAND_DESKTOP_READY=/usr/bin/false
    check "mac: failed Omarchy readiness restores command-seat" \
        '! switch omarchy && [[ $(unit command-seat.service) == active && $(unit command-omarchy-console.service) == inactive ]]'
    unset COMMAND_DESKTOP_READY
    setup_mac
    echo inactive >"$FAKE/units/command-cooling.service"
    check "mac: refuse gaming without cooling and restore KDE" \
        '! switch gaming && [[ $(vt) == 1 ]] && kde_alive && ! grep -q "^gamescope " "$FAKE/calls"'
    setup_mac
    echo disabled >"$FAKE/sys/class/drm/card0-eDP-1/enabled"
    switch gaming
    check "mac: an unlit eDP panel is not confirmed and returns to KDE" '[[ $(vt) == 1 ]] && kde_alive'
    unset FAKE_KDE_UNIT COMMAND_SWITCH_SETTINGS
else
    bad "mac switch.env" "missing $mac_env"
fi

teardown
for mode in ready noready; do
    dir="$work/nested-$mode"
    mkdir -m700 "$dir"
    rc=0
    delay=1 expected=0
    if [[ $mode == noready ]]; then delay=60 expected=124; fi
    XDG_RUNTIME_DIR="$dir" timeout --preserve-status 36 "$COMMAND_GAMING_READY" supervise \
        "$FAKE_GAMESCOPE_SERVER" "$mode" /usr/bin/sleep "$delay" || rc=$?
    if [[ $rc == "$expected" ]] && ! compgen -G "$dir/display.*" >/dev/null; then
        ok "nested Gamescope $mode"
    else
        bad "nested Gamescope $mode" "status $rc expected $expected, or stale report"
    fi
done
echo "gaming-mode tests: $pass passed, $fail failed"
((fail == 0))
