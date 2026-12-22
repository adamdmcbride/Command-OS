# Shared helpers for the Command OS desktop journey tests. Source it; do not run it.
# Every wait is bounded (at most 60 s per step) and every check is recorded.
# Progress goes to stderr and the log; only the final verdict goes to stdout.

J_STEP_MAX=60

# Machine settings (components/gaming/machines, or machines/ beside this file when copied):
# COMMAND_MACHINE=pi5|macbookpro11, else detected. Without them the Pi's values below apply.
for j_mdir in "$(dirname "${BASH_SOURCE[0]}")/machines" "$(dirname "${BASH_SOURCE[0]}")/../../components/gaming/machines"; do
    [[ -f $j_mdir/machine.sh ]] && break
done
if [[ -f $j_mdir/machine.sh ]]; then
    . "$j_mdir/machine.sh" || exit 2
elif [[ ${COMMAND_MACHINE:-pi5} != pi5 ]]; then
    echo "journey: no machine settings for COMMAND_MACHINE=$COMMAND_MACHINE" >&2; exit 2
fi
J_MACHINE=${COMMAND_MACHINE:-unknown}
J_USER=${DESK_USER:-steamos} J_HOME=${DESK_HOME:-/home/steamos} J_ARCH=${DESK_ARCH:-aarch64}
J_KDE_UNIT=${KDE_UNIT:-command-kde-console.service}
J_KDE_SOCKET=${KDE_RUNTIME:-/run/command-kde}/${KDE_SOCKET:-kde02}
J_OMARCHY_UNIT=${OMARCHY_UNIT:-command-omarchy-console.service}
J_WORK_UNIT=${WORK_UNIT:-command-kde-inner.service}
J_SWITCH_UNIT=command-desktop-switch@%s.service
J_BIN=${COMMAND_BIN:-/usr/local/bin}
J_OMARCHY_SESSION=${J_OMARCHY_SESSION:-${OMARCHY_SESSION:-/usr/bin/command-omarchy-session}}
J_SEAT_CTL=${J_SEAT_CTL:-${SEAT_CTL:-$J_BIN/command-os-session}}
J_LAUNCHER=${JOURNEY_LAUNCHER:-${COMMAND_MODES:-$J_HOME/.local/share/command-modes/current/command-modes}}
J_GAMING_ENTRY=${GAMING_ENTRY:-$J_HOME/.local/share/command-gaming-mode/command-gaming-mode}
J_USER_RUNTIME=/run/user/$(id -u)
J_CHECKS=()
J_FAILED=0
J_LOG=${J_LOG:-/dev/null}

# A dropped SSH link (seen during switch testing on 2026-12-18) must not stop the
# test half way: keep going, restore the desktop and clean up.
trap '' HUP PIPE

say() { printf '%s %s\n' "$(date +%T)" "$*" | tee -a "$J_LOG" >&2 || true; }

# check NAME ok|fail REASON
check() {
    local name=$1 verdict=$2; shift 2
    J_CHECKS+=("$name=$verdict${*:+ ($*)}")
    [[ $verdict == ok || $verdict == warn ]] || J_FAILED=1
    say "check $name: $verdict${*:+ - $*}"
}

# verdict TEST: the single PASS/FAIL line.
verdict() {
    local joined
    joined=$(IFS=';'; printf '%s' "${J_CHECKS[*]}")
    joined=${joined//;/; }
    if (( J_FAILED == 0 )) && (( ${#J_CHECKS[@]} > 0 )); then
        printf 'PASS %s: %s [log %s]\n' "$1" "$joined" "$J_LOG"
    else
        printf 'FAIL %s: %s [log %s]\n' "$1" "${joined:-no checks ran}" "$J_LOG"
    fi | tee -a "$J_LOG" 2>/dev/null
}

# wait_for SECONDS DESCRIPTION COMMAND...: poll every 0.25 s; never longer than 60 s.
wait_for() {
    local secs=$1 what=$2; shift 2
    (( secs <= J_STEP_MAX )) || secs=$J_STEP_MAX
    local end=$((SECONDS + secs))
    while (( SECONDS < end )); do
        "$@" >/dev/null 2>&1 && return 0
        sleep 0.25
    done
    say "timed out after ${secs}s waiting for: $what"
    return 1
}

# step SECONDS COMMAND...: run one external command under a hard deadline.
step() {
    local secs=$1; shift
    (( secs <= J_STEP_MAX )) || secs=$J_STEP_MAX
    timeout --kill-after=5s "${secs}s" "$@"
}

unit_active() { [[ $(systemctl show -p ActiveState --value "$1" 2>/dev/null) == active ]]; }
unit_idle() {
    [[ $(systemctl show -p ActiveState --value "$1" 2>/dev/null) == inactive &&
       $(systemctl show -p MainPID --value "$1" 2>/dev/null) == 0 ]]
}

# Which full desktop owns the screen: kde, omarchy or none.
desktop_now() {
    if unit_active "$J_KDE_UNIT"; then echo kde
    elif unit_active "$J_OMARCHY_UNIT"; then echo omarchy
    else echo none; fi
}

kde_ready() {
    unit_active "$J_KDE_UNIT" && [[ -S $J_KDE_SOCKET ]] && kde_pid plasmashell >/dev/null
}

# A process of the KDE console session by exact name (its session scope, not ours).
kde_pid() {
    local scope pid
    scope=$(kde_scope) || return 1
    for pid in $(cat "/sys/fs/cgroup/user.slice/user-$(id -u).slice/$scope/cgroup.procs" 2>/dev/null); do
        [[ $(cat "/proc/$pid/comm" 2>/dev/null) == "$1" ]] && { echo "$pid"; return 0; }
    done
    return 1
}

# The KDE unit runs with PAMName=login, so its processes live in a logind session scope.
kde_scope() {
    local main
    main=$(systemctl show -p MainPID --value "$J_KDE_UNIT" 2>/dev/null)
    [[ $main =~ ^[0-9]+$ && $main != 0 ]] || return 1
    sed -n 's|^0::.*/\(session-[0-9]*\.scope\)$|\1|p' "/proc/$main/cgroup" | grep .
}

omarchy_status() {
    env -i HOME="$HOME" PATH="$J_BIN:/usr/bin" XDG_RUNTIME_DIR="$J_USER_RUNTIME" \
        timeout 10 "$J_SEAT_CTL" status 2>/dev/null
}
omarchy_ready() {
    unit_active "$J_OMARCHY_UNIT" &&
        omarchy_status | python3 -c 'import json,sys; d=json.load(sys.stdin); sys.exit(0 if d.get("display_ready") and d.get("compositor_pid") else 1)'
}
omarchy_compositor_pid() {
    omarchy_status | python3 -c 'import json,sys; print(json.load(sys.stdin)["compositor_pid"])'
}

# switch_desktop kde|omarchy: the real switcher, exactly as Command Modes asks for it.
switch_desktop() {
    local to=$1 unit
    unit=$(printf "$J_SWITCH_UNIT" "$to")
    say "switching to $to with $unit"
    step 15 systemctl start --no-block "$unit" || { say "could not queue $unit"; return 1; }
    if [[ $to == kde ]]; then
        wait_for 60 "KDE Plasma on the screen" kde_ready
    else
        wait_for 60 "Omarchy on the screen" omarchy_ready
    fi || return 1
    # The oneshot must have finished and not failed.
    wait_for 30 "$unit finished" unit_idle "$unit" || return 1
    [[ $(systemctl show -p Result --value "$unit") == success ]] || { say "$unit result $(systemctl show -p Result --value "$unit")"; return 1; }
}

# The machine the settings describe, as the desktop user.
host_ok() { [[ $(uname -sm) == "Linux $J_ARCH" && $(id -un) == "$J_USER" ]]; }

# Refuse to run beside the GPU driver tests or another switch.
guard_busy() {
    [[ ${JOURNEY_ALLOW_BUSY:-0} == 1 ]] && return 0
    local busy
    busy=$(pgrep -a -u "$(id -u)" -f "${JOURNEY_BUSY_PATTERN:-kwin_wayland --virtual|claude-combined|gpu-turn}" 2>/dev/null | head -3)
    if [[ -n $busy ]]; then say "another test is running: $busy"; return 1; fi
    for to in kde omarchy; do
        unit_idle "$(printf "$J_SWITCH_UNIT" "$to")" || { say "a desktop switch is in progress"; return 1; }
    done
}

# The real switcher closes every KDE window. Refuse if anything beyond the bare
# session is open unless the owner accepts that with JOURNEY_ACCEPT_KDE_CLOSE=1.
J_KDE_BASE='dbus-run-sessio (sd-pam) dbus-daemon kwin_wayland kwin_wayland_wr Xwayland xdg-desktop-por xdg-permission- xdg-document-po fusermount3 plasmashell kactivitymanage ksecretd kded6 kglobalacceld ksmserver polkit-kde-auth org_kde_powerde kaccess xembedsniproxy gmenudbusmenupr baloo_file kwalletd6 command-os-grap'
J_KDE_BASE+=${KDE_BASE_EXTRA:+ $KDE_BASE_EXTRA}   # a machine's own session processes (settings)
guard_kde_windows() {
    local scope pid comm extra=()
    scope=$(kde_scope) || { say "cannot find the KDE session scope"; return 1; }
    for pid in $(cat "/sys/fs/cgroup/user.slice/user-$(id -u).slice/$scope/cgroup.procs"); do
        comm=$(cat "/proc/$pid/comm" 2>/dev/null) || continue
        [[ " $J_KDE_BASE " == *" $comm "* ]] || extra+=("$comm[$pid]")
    done
    (( ${#extra[@]} == 0 )) && return 0
    say "KDE has open apps that the switch would close: ${extra[*]}"
    [[ ${JOURNEY_ACCEPT_KDE_CLOSE:-0} == 1 ]]
}

# --detach: keep running when SSH drops; the verdict lands in the log.
detach_if_asked() {
    local script=$1; shift
    [[ ${1:-} == --detach ]] || return 0
    shift
    local log
    log=$(mktemp "/tmp/$(basename "$script" .sh)-log-XXXXXX")
    J_LOG=$log setsid -f "$script" "$@" >/dev/null 2>&1 </dev/null
    echo "Running detached; follow with: tail -f $log   (last line is PASS/FAIL)"
    exit 0
}

# Exactly one random lowercase token: never reuses a folder.
rand_token() { LC_ALL=C tr -dc 'a-z0-9' </dev/urandom | head -c "${1:-8}"; }
