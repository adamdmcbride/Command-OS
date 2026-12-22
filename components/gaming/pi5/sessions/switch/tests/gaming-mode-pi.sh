#!/usr/bin/env bash
# On the Pi, as steamos, with KDE Plasma on the screen and Gaming Mode installed
# (pi5/sessions/switch/install.sh). It switches to Gaming Mode and back three
# times, checking that KDE survived each time (same kwin_wayland PID, a test
# window still open), then runs a short command-play game and checks the
# return. Every step times out at 60 s, and KDE is always put back.
# Prints one line: GAMING_MODE_PI PASS ... or GAMING_MODE_PI FAIL <reason>.
set -uo pipefail
step=60
log=$(mktemp -d /tmp/gaming-mode-pi.XXXXXX)
window= reason= started=0
say() { echo "$(date +%T) $*" >>"$log/steps"; }
fg() { local t; read -r t </sys/class/tty/tty0/active; echo "$t"; }
kwin_pid() {
    local main
    main=$(systemctl show command-kde-console.service -p MainPID --value)
    pgrep -x kwin_wayland -P "$main" 2>/dev/null || pgrep -x -u "$(id -u)" kwin_wayland | head -n1
}
wait_for() { # wait_for SECONDS CONDITION...
    local end=$((SECONDS + $1))
    shift
    until eval "$@"; do ((SECONDS < end)) || return 1; sleep 0.5; done
}
kde_session_active() {
    local sid
    sid=$(loginctl show-seat seat0 -p ActiveSession --value)
    [[ -n $sid && $(loginctl show-session "$sid" -p VTNr --value) == 1 &&
        $(loginctl show-session "$sid" -p Desktop --value) == KDE ]]
}
fail() {
    reason=$1
    exit 1
}
restore() {
    local rc=$?
    trap - EXIT
    if ((started)) && { [[ $(fg) != tty1 ]] || systemctl is-active --quiet command-gaming@steam.service ||
        systemctl is-active --quiet command-gaming@play.service; }; then
        say "restoring KDE"
        timeout "$step" systemctl start command-desktop-switch@back.service ||
            timeout "$step" systemctl start command-desktop-switch@kde.service || true
    fi
    [[ -z $window ]] || kill "$window" 2>/dev/null
    if ((rc == 0)); then
        echo "GAMING_MODE_PI PASS 3 switches, kwin $kwin kept, window kept, command-play returned 0 (log $log)"
    else
        if ((started)) && [[ $(fg) != tty1 ]]; then reason="$reason; KDE NOT RESTORED: press Ctrl+Alt+F1"; fi
        echo "GAMING_MODE_PI FAIL ${reason:-exit $rc} (log $log)"
    fi
    exit "$rc"
}
trap restore EXIT
trap 'fail interrupted' INT TERM

# --- preconditions --------------------------------------------------------------
[[ $(id -un) == steamos ]] || fail "run as steamos"
for f in /usr/local/lib/command-os/switch-desktop /usr/local/lib/command-os/command-gaming-session \
    /usr/local/bin/command-play /etc/systemd/system/command-gaming@.service; do
    [[ -e $f ]] || fail "not installed: $f"
done
lib=/usr/local/lib/command-os
unset COMMAND_GAMING_BASE COMMAND_GAMESCOPE
if [[ -e $lib/switch.env ]]; then
    # Use the same installed settings as the tty2 service.
    # shellcheck source=/dev/null
    . "$lib/switch.env" || fail "invalid Gaming Mode settings"
fi
scope=${COMMAND_GAMESCOPE:-${COMMAND_GAMING_BASE:-$HOME/.local/share/command-gaming-mode}/gamescope}
[[ -x $scope && -x $lib/command-desktop-ready ]] || fail "missing Gamescope or readiness checker"
systemctl is-active --quiet command-kde-console.service || fail "KDE is not running"
[[ $(fg) == tty1 ]] || fail "tty1 is not in front"
! systemctl is-active --quiet command-gaming@steam.service || fail "Gaming Mode is already open"
! systemctl is-active --quiet command-gaming@play.service || fail "a game is already open"
! pgrep -u "$(id -u)" -x 'steam|steamwebhelper|gamescope|gamescope-wl' >/dev/null || fail "Steam or Gamescope is busy"
kwin=$(kwin_pid)
[[ -n $kwin ]] || fail "no kwin_wayland"
say "kwin $kwin"

# A KDE window that must survive (a new, unsaved document).
app=
for a in /usr/bin/kwrite /usr/bin/konsole /usr/bin/foot; do [[ -x $a ]] && { app=$a; break; }; done
[[ -n $app ]] || fail "no test window app (kwrite, konsole or foot)"
WAYLAND_DISPLAY=/run/command-kde/kde02 XDG_RUNTIME_DIR=/run/command-kde QT_QPA_PLATFORM=wayland \
    XDG_SESSION_TYPE=wayland setsid "$app" >"$log/window.log" 2>&1 </dev/null &
window=$!
sleep 5
kill -0 "$window" 2>/dev/null || fail "test window $app did not stay open"
say "window $app $window"

# --- three round trips ------------------------------------------------------------
for i in 1 2 3; do
    say "round $i: to Gaming Mode"
    started=1
    timeout "$step" systemctl start command-desktop-switch@gaming.service || fail "round $i: switch to Gaming Mode failed"
    wait_for "$step" '[[ $(fg) == tty2 ]] && systemctl is-active --quiet command-gaming@steam.service' ||
        fail "round $i: Gaming Mode not on screen"
    sleep 8 # let Steam start drawing
    reports=(/run/command-gaming/display.*)
    ((${#reports[@]} == 1)) && "$lib/command-desktop-ready" gaming "${reports[0]}" ||
        fail "round $i: missing or stale Gamescope display"
    pids=()
    while read -r pid; do
        [[ /proc/$pid/exe -ef $scope ]] && pids+=("$pid")
    done < <(pgrep -u "$(id -u)" -x 'gamescope|gamescope-wl')
    ((${#pids[@]} == 1)) || fail "round $i: expected one compositor running $scope"
    [[ $(kwin_pid) == "$kwin" ]] || fail "round $i: kwin changed while in Gaming Mode"
    say "round $i: back"
    timeout "$step" systemctl start command-desktop-switch@back.service || fail "round $i: back failed"
    wait_for "$step" '[[ $(fg) == tty1 ]] && kde_session_active' || fail "round $i: KDE session not active again"
    wait_for "$step" '! systemctl is-active --quiet command-gaming@steam.service' || fail "round $i: Gaming Mode did not stop"
    sleep 5 # kwin must hold the display again, not just survive the switch
    [[ $(kwin_pid) == "$kwin" ]] || fail "round $i: kwin restarted ($(kwin_pid) != $kwin)"
    kill -0 "$window" 2>/dev/null || fail "round $i: the test window closed"
    say "round $i: ok"
done

# --- a short command-play game ----------------------------------------------------
say "command-play"
marker=$log/played
timeout "$((step * 2))" /usr/local/bin/command-play --fullscreen --name gaming-mode-pi-test -- \
    /bin/sh -c 'echo "${COMMAND_GAMING_SESSION:-0} ${DISPLAY:-none}" >"$1"; sleep 5' sh "$marker"
rc=$?
((rc == 0)) || fail "command-play exited $rc"
read -r nested display <"$marker" 2>/dev/null || fail "the game did not run"
[[ $nested == 1 && $display == :* ]] || fail "the game did not run inside Gaming Mode ($nested $display)"
wait_for "$step" '[[ $(fg) == tty1 ]] && kde_session_active' || fail "command-play: no return to KDE"
sleep 5
[[ $(kwin_pid) == "$kwin" ]] || fail "command-play: kwin restarted"
kill -0 "$window" 2>/dev/null || fail "command-play: the test window closed"
say "command-play ok"
