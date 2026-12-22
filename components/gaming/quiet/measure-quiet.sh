#!/usr/bin/env bash
# Measure the desktop's cost to a running game with and without quiet mode.
# Run on the Pi as the desktop user while a game runs that was started WITHOUT
# quiet mode. Prints one line per measurement: "<off|quiet> <name> <value>".
#
# usage: measure-quiet.sh GAME_PID [SECONDS] [FRAME_LOG]
#   FRAME_LOG: a file the game appends one frame time in milliseconds per line
#   to (for MangoHud, extract its frametime column into such a file).
set -euo pipefail
game=${1:?usage: measure-quiet.sh GAME_PID [SECONDS] [FRAME_LOG]}
seconds=${2:-30}
frames=${3:-}
quiet=${COMMAND_GAME_QUIET:-command-game-quiet}
uid=$(id -u)
hz=$(getconf CLK_TCK)
[[ -d /proc/$game ]] || { echo "game $game is not running" >&2; exit 1; }
if [[ $("$quiet" status) != "not paused" ]]; then
    echo "quiet mode is already on; start the game without it" >&2
    exit 1
fi

# The desktop: this user's processes outside the game's process tree.
desktop_pids() {
    local pid ppid uid_line
    declare -A parent=()
    for d in /proc/[0-9]*; do
        pid=${d#/proc/}
        read -r uid_line < <(awk '/^Uid:/ {print $2}' "$d/status" 2>/dev/null) || continue
        [[ $uid_line == "$uid" ]] || continue
        ppid=$(awk '{sub(/.*\) /, ""); print $2}' "$d/stat" 2>/dev/null) || continue
        parent[$pid]=$ppid
    done
    for pid in "${!parent[@]}"; do
        local p=$pid in_game=0
        while [[ -n ${parent[$p]:-} && $p != 1 ]]; do
            [[ $p == "$game" ]] && { in_game=1; break; }
            p=${parent[$p]}
        done
        [[ $pid == "$game" ]] && in_game=1
        ((in_game)) || echo "$pid"
    done
}
# CPU ticks (utime+stime) and context switches of the desktop processes.
sample() {
    local ticks=0 switches=0 t c
    for pid in $(desktop_pids); do
        t=$(awk '{sub(/.*\) /, ""); print $12 + $13}' "/proc/$pid/stat" 2>/dev/null) || continue
        c=$(awk '/ctxt_switches/ {s += $2} END {print s + 0}' "/proc/$pid/status" 2>/dev/null) || continue
        ticks=$((ticks + t)) switches=$((switches + c))
    done
    echo "$ticks $switches $(awk '/^intr/ {print $2}' /proc/stat) $(awk '/^cpu / {print $2+$3+$4+$6+$7+$8, $2+$3+$4+$5+$6+$7+$8}' /proc/stat)"
}
meminfo() { awk -v k="$1:" '$1 == k {printf "%.0f", $2 / 1024}' /proc/meminfo; }
desktop_rss_mb() {
    local kb=0 r
    for pid in $(desktop_pids); do
        r=$(awk '/^VmRSS:/ {print $2}' "/proc/$pid/status" 2>/dev/null) || continue
        kb=$((kb + ${r:-0}))
    done
    echo $((kb / 1024))
}
frame_lines() { [[ -n $frames && -r $frames ]] && wc -l <"$frames" || echo 0; }

measure() { # phase
    local phase=$1 f0 s0 s1
    f0=$(frame_lines)
    read -r t0 c0 i0 busy0 all0 < <(sample)
    sleep "$seconds"
    read -r t1 c1 i1 busy1 all1 < <(sample)
    awk -v p="$phase" -v t=$((t1 - t0)) -v hz="$hz" -v s="$seconds" \
        'BEGIN {printf "%s cpu_desktop_pct %.2f\n", p, 100 * t / (hz * s)}'
    awk -v p="$phase" -v b=$((busy1 - busy0)) -v a=$((all1 - all0)) \
        'BEGIN {printf "%s cpu_total_pct %.2f\n", p, a ? 100 * b / a : 0}'
    echo "$phase mem_available_mb $(meminfo MemAvailable)"
    echo "$phase desktop_rss_mb $(desktop_rss_mb)"
    echo "$phase cma_free_mb $(meminfo CmaFree)"
    echo "$phase cma_total_mb $(meminfo CmaTotal)"
    awk -v p="$phase" -v c=$((c1 - c0)) -v s="$seconds" \
        'BEGIN {printf "%s desktop_wakeups_per_s %.1f\n", p, c / s}'
    awk -v p="$phase" -v i=$((i1 - i0)) -v s="$seconds" \
        'BEGIN {printf "%s interrupts_per_s %.1f\n", p, i / s}'
    if [[ -n $frames ]]; then
        tail -n +"$((f0 + 1))" "$frames" | head -n "$(($(frame_lines) - f0))" | sort -n | awk -v p="$phase" '
            {v[NR] = $1; sum += $1}
            END {
                if (!NR) {print p, "frame_ms_mean", "none"; print p, "frame_ms_p99", "none"; exit}
                i = int(NR * 0.99); if (i < 1) i = 1
                printf "%s frame_ms_mean %.2f\n%s frame_ms_p99 %.2f\n", p, sum / NR, p, v[i]
            }'
    fi
}

measure off
"$quiet" start --watch "$game" 2>/dev/null
sleep 3 # let frozen work settle
measure quiet
"$quiet" stop --holder "$game" 2>/dev/null
