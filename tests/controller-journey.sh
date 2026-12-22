#!/usr/bin/env bash
# A controller-only trip through Command Modes on the KDE Plasma desktop (Pi 5 or, by its
# machine settings, the MacBookPro11,1):
# open Play, start a game entry, exit it, unplug and replug the pad, check that the
# launcher takes input again, and return to Desktop. Buttons only; no keyboard or mouse.
#   tests/controller-journey.sh            run in the foreground
#   tests/controller-journey.sh --detach   keep running if SSH drops; prints the log path
# The game entry is Play's first row (Steam Gaming Mode) with a dummy game bound over
# its launcher path inside the launcher's own mount namespace only. Real Steam never runs.
# Prints one line: PASS|FAIL controller-journey: <check>=<ok|fail|warn> (reason); ...
# See tests/JOURNEY.md.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
. "$here/lib/journey.sh"
detach_if_asked "$here/controller-journey.sh" "$@"
[[ $J_LOG != /dev/null ]] || J_LOG=$(mktemp /tmp/controller-journey-log-XXXXXX)

launcher=$J_LAUNCHER
steam_entry=$J_GAMING_ENTRY # catalog Play row 0
started_on=none scratch= box_pid= modes_pid= pad_on=0 node=

finish() {
    local rc=$?
    trap - EXIT
    # Our launcher and our pad only, by the PIDs we started.
    if [[ -n $modes_pid ]] && kill -0 "$modes_pid" 2>/dev/null; then
        kill "$modes_pid" 2>/dev/null; sleep 1; kill -9 "$modes_pid" 2>/dev/null
        check launcher-stopped warn "stopped our launcher pid $modes_pid at the end"
    fi
    [[ -n $box_pid ]] && kill "$box_pid" 2>/dev/null
    if (( pad_on )); then
        local helper=${PAD_PID:-}
        [[ -n ${PAD[1]:-} ]] && pad quit >/dev/null
        [[ -n ${PAD[1]:-} ]] && eval "exec ${PAD[1]}>&-"
        [[ -n $helper ]] && { wait_for 10 "pad helper exited" bash -c '! kill -0 "$1"' _ "$helper" || kill "$helper" 2>/dev/null; }
        [[ -n $node ]] && wait_for 10 "event node removed" bash -c '[[ ! -e $1 ]]' _ "$node" \
            && check pad-removed ok "virtual pad destroyed" || check pad-removed fail "$node still present"
    fi
    if [[ $started_on == kde && $(desktop_now) != kde ]]; then
        switch_desktop kde && check restored-kde ok || check restored-kde fail "KDE did not come back"
    fi
    if [[ -n $scratch && $scratch =~ ^/tmp/claude-journey-pad-[A-Za-z0-9]{6}$ && -d $scratch && ! -L $scratch && -O $scratch ]]; then
        rm -rf -- "$scratch"
    fi
    verdict controller-journey
    exit $(( rc || J_FAILED ))
}
trap finish EXIT
trap 'exit 130' INT TERM

# pad COMMAND...: one request to the uinput helper, one reply line, 15 s at most.
pad() {
    local reply
    [[ -n ${PAD[1]:-} && -n ${PAD[0]:-} ]] || { say "pad helper is gone"; return 1; }
    printf '%s\n' "$*" >&"${PAD[1]}" || return 1
    IFS= read -r -t 15 reply <&"${PAD[0]}" || { say "pad: no reply to $*"; return 1; }
    say "pad $*: $reply"
    printf '%s\n' "$reply"
    [[ $reply == ok* ]]
}
holds() { [[ -n $modes_pid ]] && for f in /proc/"$modes_pid"/fd/*; do [[ $(readlink "$f") == "$1" ]] && return 0; done; return 1; }
lets_go() { ! holds "$1"; }
holds_input() { for f in /proc/"$modes_pid"/fd/*; do [[ $(readlink "$f") == /dev/input/* ]] && return 0; done; return 1; }
starts() { local n; n=$(grep -c '^start ' "$scratch/markers" 2>/dev/null); echo "${n:-0}"; }
started() { (( $(starts) >= $1 )); }
logged() { [[ $(grep -c -- "$1" "$scratch/modes.log" 2>/dev/null) -ge $2 ]]; }

# --- Preconditions: change nothing until all hold. ---------------------------------
host_ok || { check host fail "run on $J_MACHINE ($J_ARCH) as $J_USER"; exit 1; }
for tool in systemctl timeout python3 bwrap setpriv cmp readlink pgrep; do
    command -v "$tool" >/dev/null || { check tools fail "missing $tool"; exit 1; }
done
started_on=$(desktop_now)
[[ $started_on == kde ]] && kde_ready || { check start-kde fail "start with KDE Plasma on screen (now: $started_on)"; started_on=none; exit 1; }
guard_busy || { check idle fail "another test or switch is running"; exit 1; }
unit_idle "$J_WORK_UNIT" || { check work-idle fail "$J_WORK_UNIT is not idle"; exit 1; }
pgrep -u "$(id -u)" -x command-modes >/dev/null && { check launcher-free fail "Command Modes is already open"; exit 1; }
[[ -x $launcher && -x $steam_entry ]] || { check launcher fail "need $launcher and $steam_entry"; exit 1; }
[[ -w /dev/uinput ]] || { check uinput fail "/dev/uinput is not writable for $(id -un)"; exit 1; }
shell_pid=$(kde_pid plasmashell) || { check start-kde fail "no plasmashell"; exit 1; }
check start-kde ok "KDE Plasma on screen, Work idle, launcher closed"

# --- Scratch: the dummy game and the launcher's environment. --------------------------
umask 077
scratch=$(mktemp -d /tmp/claude-journey-pad-XXXXXX)
say "scratch $scratch, launcher $(readlink -f "$launcher")"
cat >"$scratch/game" <<EOF
#!/bin/bash
# Dummy Play entry: records each start, waits for the test to end it, exits 0.
n=\$(grep -c '^start ' '$scratch/markers' 2>/dev/null); n=\$(( \${n:-0} + 1 ))
echo "start \$n pid=\$\$" >>'$scratch/markers'
for ((i = 0; i < 600; i++)); do
    [[ -e '$scratch/exit-'\$n ]] && { echo "exit \$n" >>'$scratch/markers'; exit 0; }
    sleep 0.1
done
echo "timeout \$n" >>'$scratch/markers'; exit 3
EOF
chmod 700 "$scratch/game"
kde_env=()
while IFS= read -r -d '' kv; do
    case ${kv%%=*} in
    DBUS_SESSION_BUS_ADDRESS|WAYLAND_DISPLAY|DISPLAY|XDG_RUNTIME_DIR|XDG_CONFIG_HOME|XDG_CURRENT_DESKTOP|\
    XDG_SESSION_TYPE|XDG_SESSION_DESKTOP|XDG_SESSION_CLASS|XDG_SEAT|XDG_VTNR|XDG_DATA_DIRS|HOME|\
    PIPEWIRE_RUNTIME_DIR|PULSE_SERVER) kde_env+=("$kv") ;;
    esac
done <"/proc/$shell_pid/environ"
kde_env+=(PATH="$J_BIN:/usr/bin" USER="$J_USER" LOGNAME="$J_USER" SDL_VIDEODRIVER=wayland)
# The launcher sees the dummy at Steam's path; the real file is untouched.
box=(/usr/bin/setpriv --inh-caps=-all --ambient-caps=-all -- /usr/bin/bwrap --die-with-parent
     --dev-bind / / --ro-bind "$scratch/game" "$steam_entry" --
     /bin/bash -c 'cmp -s "$1" "$2" || { echo JOURNEY_BIND_MISSING >&2; exit 97; }; echo $$ >"$3"; shift 3; exec "$@"'
     _ "$scratch/game" "$steam_entry" "$scratch/modes.pid")

# --- The virtual pad. -----------------------------------------------------------------
coproc PAD { exec python3 -I "$here/lib/virtual-pad.py" serve 2>>"$J_LOG"; }
pad_on=1
IFS= read -r -t 15 ready <&"${PAD[0]}" || ready=
say "pad: $ready"
node=$(sed -n 's/.* event=\(\/dev\/input\/event[0-9]*\)$/\1/p' <<<"$ready")
[[ -n $node && -c $node ]] && check pad ok "$node" || { check pad fail "helper said: ${ready:-nothing}"; exit 1; }
wait_for 10 "udev tagged the pad as a joystick" bash -c 'udevadm info -q property -n "$1" | grep -qx ID_INPUT_JOYSTICK=1' _ "$node" \
    || check pad-udev warn "udev has not marked $node as a joystick"

# --- The launcher's own route check, inside the same namespace. -----------------------
route=$(step 30 env -i "${kde_env[@]}" "${box[@]}" "$launcher" --check-desktop 2>>"$J_LOG")
# The presses below assume the catalog order: three modes, Desktop row 0 closes, Play row 0 is Steam.
modes=$(grep '/' <<<"$route" | sed 's|/.*||' | sort -u | tr '\n' ' ')
grep -q '^MODES_DESKTOP_OK' <<<"$route" && [[ $modes == "Desktop Play Work " ]] &&
    [[ $(grep -m1 '^Desktop/' <<<"$route") == "Desktop/Return to desktop available=1" ]] &&
    [[ $(grep -m1 '^Play/' <<<"$route") == "Play/Steam Gaming Mode available=1" ]] \
    && check route ok "--check-desktop: KDE desktop, catalog order as expected, dummy Play entry available" \
    || { check route fail "--check-desktop said: $(tr '\n' ' ' <<<"$route" | head -c 160)"; exit 1; }
rm -f "$scratch/modes.pid"

# --- Open the launcher; it starts at Desktop, first row. ------------------------------
env -i "${kde_env[@]}" "${box[@]}" "$launcher" 2>"$scratch/modes.log" &
box_pid=$!
wait_for 15 "launcher started" test -s "$scratch/modes.pid" && modes_pid=$(<"$scratch/modes.pid")
wait_for 30 "launcher opened the pad" holds "$node" \
    && check launcher-pad ok "pid $modes_pid opened $node" || { check launcher-pad fail "launcher never opened $node"; exit 1; }
sleep 2 # window mapped and focused

# Desktop -> LB -> Play (one tap left wraps to Play) -> A on Steam Gaming Mode (dummy).
# A lost tap leaves Desktop's "Return to desktop", where A only closes the launcher.
pad press LB >/dev/null && sleep 0.5 && pad press A >/dev/null
if wait_for 20 "Play started the game" started 1; then
    check open-play ok "LB, A started the Play entry"
else
    check open-play fail "no game start; launcher log: $(tail -n 2 "$scratch/modes.log" | tr '\n' ' ')"; exit 1
fi
logged 'Play child [0-9]* started' 1 && ! holds_input \
    && check released ok "launcher logged the child and released every input device" \
    || check released fail "launcher still holds input or did not log the child"

touch "$scratch/exit-1"
wait_for 20 "game returned" logged 'Play child [0-9]* returned clean' 1 \
    && wait_for 10 "menu back" logged 'Command Modes return mode=2 row=0' 1 \
    && check game-exit ok "child returned clean; menu back on Play" || { check game-exit fail "no clean return"; exit 1; }
wait_for 30 "pad reopened after Play" holds "$node" \
    && check pad-after-play ok || check pad-after-play fail "launcher did not reopen $node"

# --- Unplug and plug the pad back. ----------------------------------------------------
old=$node
pad unplug >/dev/null && node=
wait_for 20 "pad node removed" bash -c '! [[ -e $1 ]]' _ "$old" && wait_for 20 "launcher let go" lets_go "$old" \
    && check unplug ok "$old removed and released" || check unplug fail "$old still present or held"
reply=$(pad plug) && node=$(sed -n 's/.* event=\(\/dev\/input\/event[0-9]*\)$/\1/p' <<<"$reply")
[[ -n $node ]] && wait_for 30 "launcher picked up the new pad" holds "$node" \
    && check replug ok "launcher opened the new $node" || { check replug fail "new pad not opened (${node:-none})"; exit 1; }
sleep 1.5

# A only acts while the window has input focus, so a second start proves focus and input.
pad press A >/dev/null
wait_for 20 "second start" started 2 \
    && check focus ok "replugged pad started Play again from a focused window" \
    || { check focus fail "A after replug did nothing"; exit 1; }
touch "$scratch/exit-2"
wait_for 20 "second return" logged 'Play child [0-9]* returned clean' 2 \
    && check game-exit-2 ok || check game-exit-2 fail "second child did not return clean"
wait_for 30 "pad reopened" holds "$node" || check pad-after-play-2 fail "launcher did not reopen $node"
sleep 1.5

# --- Back to Desktop: RB wraps Play -> Desktop, A on "Return to desktop" closes it. ----
pad press RB >/dev/null && sleep 0.5 && pad press A >/dev/null
if wait_for 20 "launcher closed" bash -c '! kill -0 "$1"' _ "$modes_pid"; then
    wait "$box_pid"; status=$?
    box_pid=
    (( status == 0 && $(starts) == 2 )) && check desktop ok "RB, A closed the launcher on Desktop with status 0" \
        || check desktop fail "status $status after $(starts) starts"
    modes_pid=
else
    if (( $(starts) >= 3 )); then touch "$scratch/exit-3"; check desktop fail "RB was lost; A started Play a third time"
    else check desktop fail "launcher still open after RB, A"; fi
    sleep 2; pad press B >/dev/null
    wait_for 10 "launcher closed by B" bash -c '! kill -0 "$1"' _ "$modes_pid" && modes_pid=
fi
[[ $(desktop_now) == kde ]] && kde_ready && unit_idle "$J_OMARCHY_UNIT" && unit_idle "$J_WORK_UNIT" \
    && check kde-intact ok "KDE still on screen; Omarchy and Work idle" || check kde-intact fail "desktop state changed"
exit "$J_FAILED"
