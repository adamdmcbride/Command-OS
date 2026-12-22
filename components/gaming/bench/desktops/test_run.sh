#!/usr/bin/env bash
# Offline run of run-desktops.sh against a fake Pi: stub systemctl, sudo, pgrep, bwrap, Gamescope,
# a fake game and a fixture /proc and /sys. Nothing real is started, switched or signalled.
# Needs bash 4+ (macOS: /opt/homebrew/bin/bash test_run.sh). Prints TEST_RUN OK or exits 1.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
F=$(mktemp -d "${TMPDIR:-/tmp}/desktops-test.XXXXXX"); trap 'rm -rf "$F"' EXIT
B=$F/bin; mkdir -p "$B" "$F/units" "$F/home/claude-pi/bin" "$F/src/godot/sim_native" "$F/etc/systemd/system" \
    "$F/usr/local/bin" "$F/usr/local/lib/command-os" "$F/run/command-kde" "$F/run/user/1000/command-omarchy/X11-unix" \
    "$F/sys/class/thermal/thermal_zone0" "$F/sys/class/drm/card1/device" "$F/sys/devices/system/cpu/cpu0/cpufreq" \
    "$F/proc/sys/kernel/random" "$F/home/.local/share/command-gaming-mode/scripts"
echo 41000 > "$F/sys/class/thermal/thermal_zone0/temp"
printf 'queue\ttimestamp\tjobs\truntime\nrender\t1000\t1\t10\n' > "$F/sys/class/drm/card1/device/gpu_stats"
echo performance > "$F/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor"
printf 'MemTotal: 16264088 kB\nMemFree: 9000000 kB\nMemAvailable: 14000000 kB\nCmaTotal: 65536 kB\nCmaFree: 30000 kB\n' > "$F/proc/meminfo"
printf 'cpu  100 0 50 800 10 5 5 0 0 0\n' > "$F/proc/stat"
echo fixture-boot > "$F/proc/sys/kernel/random/boot_id"; echo fixture > "$F/proc/cmdline"
touch "$F/run/command-trial-confirmed" "$F/src/godot/sim_native/pi_bench4.gd" "$F/etc/systemd/system/command-kde-inner.service" \
      "$F/etc/systemd/system/command-omarchy-console.service" "$F/etc/systemd/system/command-desktop-switch@.service" \
      "$F/etc/systemd/system/command-gaming@.service"
echo 1 > "$F/vt"
for u in command-kde-console.service:active command-omarchy-console.service:inactive command-kde-inner.service:inactive command-kde-inner.path:active; do
    echo "${u#*:}" > "$F/units/${u%%:*}"
done
proc(){ mkdir -p "$F/proc/$1"; echo "$1 ($2) S $3 $1 $1 0 -1 0 0 0 0 0 5 5 0 0 20 0 1 0 100" > "$F/proc/$1/stat"; echo "$2" > "$F/proc/$1/comm"; }
proc 1 systemd 0

stub(){ printf '#!/usr/bin/env bash\n%s\n' "$2" > "$B/$1"; chmod +x "$B/$1"; }
stub sudo 'while [[ ${1:-} == -* ]]; do shift; done; exec "$@"'
stub setsid 'mkdir -p "$F/proc/$$"; echo "$$ (timeout) S $PPID $$ $$ 0 -1 0 0 0 0 0 0 0 0 0 20 0 1 0 100" > "$F/proc/$$/stat"; exec "$@"'
stub flock 'exit 0'
stub fgconsole 'cat "$F/vt"'
# Omarchy's Xwayland starts at the monitor's preferred mode; a Hyprland reload brings it to 1920x1080
echo 2560x1440 > "$F/xscreen"; mkdir -p "$F/run/user/1000/hypr/fixture-sig"
stub xrandr 'echo "Screen 0: minimum 16 x 16, current $(sed "s/x/ x /" "$F/xscreen"), maximum 32767 x 32767"'
stub hyprctl 'echo "hyprctl $* sig=$HYPRLAND_INSTANCE_SIGNATURE" >> "$F/log"; [[ $1 == reload ]] && echo 1920x1080 > "$F/xscreen"; echo ok'
stub sha256sum 'shasum -a 256 "$@"'
stub pacman 'echo "$2 1.0"'
stub ffmpeg 'echo picture > "${@: -1}"'
stub xwininfo 'echo "     0x400001 \"Command\": (\"godot\" \"Godot\")  1920x1080+0+0  +0+0"'
stub xwd 'while (($#)); do [[ $1 == -out ]] && echo xwd > "$2"; shift; done'
stub setpriv 'while [[ $1 == --* ]]; do shift; done; exec "$@"'
stub nsenter 'while [[ $1 != -- ]]; do shift; done; shift; exec "$@"'
stub bwrap 'while [[ $1 != -- ]]; do shift; done; shift; exec "$@"'
stub systemd-run 'echo "systemd-run $*" >> "$F/log"; for a; do [[ $a == --unit=* ]] && echo active > "$F/units/${a#--unit=}.timer"; done; true'
# systemctl: unit states in files. The two switch units copy the real switch-desktop, and starting
# KDE pulls in the Work path, which starts Omarchy-in-KDE again, as on the Pi.
stub systemctl '
U=$F/units; st(){ cat "$U/$1" 2>/dev/null || echo inactive; }
put(){ echo "$2" > "$U/$1"; sync_procs; }
sync_procs(){
    rm -rf "$F/proc/100" "$F/proc/101" "$F/proc/200" "$F/proc/201" "$F/proc/300" "$F/proc/301"
    rm -f "$F/run/command-kde/kde02" "$F/run/user/1000/command-omarchy/X11-unix/X1"
    [[ $(st command-kde-console.service) == active ]] && { p 100 dbus-run-session 1; p 101 plasmashell 100; touch "$F/run/command-kde/kde02"; }
    [[ $(st command-kde-inner.service) == active ]] && { p 200 command-omarch 1; p 201 Hyprland 200; }
    [[ $(st command-omarchy-console.service) == active ]] && { p 300 command-os-ses 1; p 301 Hyprland 300; touch "$F/run/user/1000/command-omarchy/X11-unix/X1"; }
    true
}
p(){ mkdir -p "$F/proc/$1"; echo "$1 ($2) S $3 $1 $1 0 -1 0 0 0 0 0 5 5 0 0 20 0 1 0 100" > "$F/proc/$1/stat"; echo "$2" > "$F/proc/$1/comm"; printf "DISPLAY=:0\0" > "$F/proc/$1/environ"; }
echo "systemctl $*" >> "$F/log"
q=0; [[ $1 == is-active ]] && { shift; [[ $1 == --quiet ]] && { q=1; shift; }; s=$(st "$1"); ((q)) || echo "$s"; [[ $s == active ]]; exit; }
case $1 in
start) shift; for u; do case $u in
    command-desktop-switch@kde.service) put command-omarchy-console.service inactive; put command-kde-console.service active
        put command-kde-inner.path active; put command-kde-inner.service active ;;
    command-desktop-switch@omarchy.service) put command-kde-inner.service inactive; put command-kde-console.service inactive
        put command-omarchy-console.service active ;;
    command-kde-inner.path) put "$u" active; [[ $(st command-kde-console.service) == active ]] && put command-kde-inner.service active ;;
    command-desktop-switch@back.service) echo 1 > "$F/vt"; put command-gaming@play.service inactive ;;
    *) put "$u" active ;; esac; done ;;
stop) shift; for u; do put "$u" inactive; done ;;
show) for u; do :; done; case $u in command-kde-console.service) n=100;; command-kde-inner.service) n=200;; command-omarchy-console.service) n=300;;
      command-gaming@play.service) n=$(cat "$F/playpid" 2>/dev/null || echo 0);; *) n=0;; esac
      [[ $(st "$u") == active ]] || n=0; echo $n ;;
reset-failed|daemon-reload) ;;
set-environment) shift; printf "%s\n" "$@" >> "$F/menv" ;;
unset-environment) : > "$F/menv" ;;
sync) sync_procs ;;
*) echo "unexpected systemctl $*" >&2; exit 3 ;;
esac'
# pgrep over the fixture /proc: -x NAME, -P PID, ^godot, and the busy patterns (none).
stub pgrep '
a=0; x=""; par=""; pat=""
while (($#)); do case $1 in -a) a=1;; -f) ;; -x) x=$2; shift;; -P) par=$2; shift;; -d) shift;; --) ;; *) pat=$1;; esac; shift; done
[[ -n $x || -n $par || $pat == "^godot" || $pat == "^gamescope" ]] || exit 1
hit=1
for d in "$F"/proc/[0-9]*; do n=${d##*/}; c=$(cat "$d/comm" 2>/dev/null) || continue
    pp=$(awk "{print \$4}" "$d/stat")
    [[ -n $x && $c != "$x" ]] && continue
    [[ -n $par && $pp != "$par" ]] && continue
    [[ $pat == "^godot" && $c != godot* ]] && continue
    [[ $pat == "^gamescope" && $c != gamescope* ]] && continue
    echo "$n"; hit=0
done; exit $hit'
cat > "$F/usr/local/bin/command-os-graphics" <<'EOF'
#!/usr/bin/env bash
[[ ${1:-} == --show ]] && { echo /opt/command-os/mesa-command; exit; }
[[ ${1:-} == --driver ]] && shift 2; [[ ${1:-} == -- ]] && shift; exec "$@"
EOF
# command-play: Gaming Mode on "tty2" while the game runs, as the unit's main process, then tty1 again
cat > "$F/usr/local/bin/command-play" <<'EOF'
#!/usr/bin/env bash
echo "command-play $* env=$(tr "\n" " " < "$F/menv" 2>/dev/null)vt_before=$(cat "$F/vt")" >> "$F/log"
while [[ $1 != -- ]]; do shift; done; shift
mkdir -p "$F/proc/$$"; echo "$$ (command-gaming-) S 1 $$ $$ 0 -1 0 0 0 0 0 1 1 0 0 20 0 1 0 100" > "$F/proc/$$/stat"
echo command-gaming- > "$F/proc/$$/comm"; echo $$ > "$F/playpid"; echo active > "$F/units/command-gaming@play.service"; echo 2 > "$F/vt"
back(){ rm -rf "$F/proc/$$"; echo 0 > "$F/playpid"; echo inactive > "$F/units/command-gaming@play.service"; echo 1 > "$F/vt"; }
trap 'kill $g 2>/dev/null; back; exit 143' TERM   # as command-play: a stopped game sends Gaming Mode back
DISPLAY=:2 "$@" & g=$!; wait $g; rc=$?
back; exit $rc
EOF
cat > "$F/home/.local/share/command-gaming-mode/gamescope" <<'EOF'
#!/usr/bin/env bash
echo "gamescope $*" >> "$F/log"; while [[ $1 != -- ]]; do shift; done; shift; DISPLAY=:1 exec "$@"
EOF
# the fake game: registers itself in the fixture /proc, logs like pi_bench4.gd, exits
cat > "$F/home/claude-pi/bin/godot-clock3" <<'EOF'
#!/usr/bin/env bash
echo "game $* LIBGL=${LIBGL_DRIVERS_PATH:-unset} V3D=${V3D_DEBUG:-unset} WAYLAND=${WAYLAND_DISPLAY:-unset} DISPLAY=${DISPLAY:-unset} HOME=$HOME PI_ADD=${PI_ADD:-unset} PI_DO=${PI_DO:-unset} Q=${GODOT_COMMAND_QUALITY:-unset}" >> "$F/log"
# this process and the timeout processes above it, up to the runner, as they would be on the Pi
made=()
reg(){ mkdir -p "$F/proc/$1"; echo "$1 ($2) S $3 $1 $1 0 -1 0 0 0 0 0 7 3 0 0 20 0 1 0 100" > "$F/proc/$1/stat"; echo "$2" > "$F/proc/$1/comm"; made+=("$F/proc/$1"); }
reg $$ godot-clock3 $PPID; printf 'DISPLAY=%s\0' "$DISPLAY" > "$F/proc/$$/environ"
p=$PPID
while [[ $(basename "$(ps -o comm= -p "$p")") == timeout ]]; do q=$(ps -o ppid= -p "$p" | tr -d ' '); reg "$p" timeout "$q"; p=$q; done
trap 'rm -rf "${made[@]}"' EXIT
n=$(cat "$F/tries" 2>/dev/null || echo 0); echo $((n + 1)) > "$F/tries"
echo NATIVE_BENCH_LOADED client=deck; sleep 2
[[ -e $F/slow ]] && sleep 6
if [[ $n == 1 ]]; then echo "free(): corrupted unsorted chunks"; exit 134; fi   # the second launch crashes once
echo "NATIVE_BATTLE_BENCH window=(1920, 1080) units=120 replaced=0 frames=121..420 mean_ms=$((30 + n)).0 median_ms=$((30 + n)).5 p95_ms=40.0 p99_ms=45.0 max_ms=50.0 draw_calls=900 hash=h42 listener_ms=1"
sleep 1
EOF
chmod +x "$F/usr/local/bin/command-os-graphics" "$F/home/.local/share/command-gaming-mode/gamescope" "$F/home/claude-pi/bin/godot-clock3" \
    "$F/usr/local/bin/command-play"
for x in switch-desktop command-gaming-session; do echo /bin/true > "$F/usr/local/lib/command-os/$x"; chmod +x "$F/usr/local/lib/command-os/$x"; done

# the runner with its absolute system paths moved into the fixture; sockets become plain files
sed -E -e 's#(^|[^A-Za-z0-9_.-])/(usr/local|etc/systemd/system|run|proc|sys)/#\1@F@/\2/#g' \
    -e 's#/tmp/claude-cos-ab.lock#@F@/lock#' -e 's#/home/steamos#@F@/home#g' -e 's#\[\[ -S #[[ -e #' -e "s#@F@#$F#g" \
    "$here/run-desktops.sh" > "$F/run-desktops.sh"
cp "$here/desk.py" "$F/desk.py"
export SRC=$F/src F DESK_ROOT=$F HOME=$F/home PATH="$B:$PATH" SETTLE_S=0 IDLE_S=2 SHOT_DELAY_S=0 OUT=$F/out
"$B/systemctl" sync
"$BASH" "$F/run-desktops.sh" --check > "$F/check.txt" || { cat "$F/check.txt"; echo "TEST_RUN FAIL check"; exit 1; }
set +e; "$BASH" "$F/run-desktops.sh" > "$F/run.txt" 2> "$F/err.txt"; rc=$?; set -e
fail(){ echo "TEST_RUN FAIL $*"; echo "--- stdout"; cat "$F/run.txt"; echo "--- stderr"; tail -30 "$F/err.txt"; echo "--- log"; tail -40 "$F/log"; exit 1; }
((rc == 0)) || fail "rc=$rc"
v=$(grep '^DESKTOPS_VERDICT' "$F/run.txt")
[[ $v == "DESKTOPS_VERDICT OK ran=kde,kde-gamescope,kde-work,omarchy,gaming-mode failed=none skipped=none same_battle_hash=yes frozen=yes restored=yes thread=separate"* ]] || fail "verdict: $v"
[[ $(grep -c '^DESKTOP ' "$F/run.txt") == 5 ]] || fail "lines"
grep -q 'setup=kde-gamescope .* attempt=1 ' "$F/run.txt" || fail "the crashed attempt was not retried"
grep -q 'shot=.*/shot.png' "$F/out/kde/result.txt" || fail "screenshot"
grep -q 'cmafree_min_kB=30000' "$F/out/kde/result.txt" || fail "CMA"
[[ $(grep -c ' window=1920x1080 ' "$F/run.txt") == 5 ]] || fail "window size"
grep -q '^DESKTOP setup=omarchy .* window=1920x1080 x_screen=1920x1080 ' "$F/run.txt" || fail "Omarchy X screen"
grep -q '^hyprctl reload sig=fixture-sig$' "$F/log" || fail "no Hyprland reload for the X screen"
# the game never inherits Gamescope's driver variables, and never sees a Wayland display
! grep '^game ' "$F/log" | grep -qv 'LIBGL=unset V3D=unset WAYLAND=unset' || fail "game environment"
[[ $(grep -c '^game --display-driver x11 --audio-driver Dummy .*--render-thread separate .*--distance 6000 --warmup 120 --frames 300 --size 1920x1080 .* PI_ADD=pi_add.gd PI_DO=nosel Q=pi4$' "$F/log") == 6 ]] || fail "same command"
grep -q 'gamescope --backend wayland -f -W 1920 -H 1080 -w 1920 -h 1080 -r 60 --force-composition --' "$F/log" || fail "nested gamescope"
# Gaming Mode: through command-play at the full size, its game log, KDE on tty1 again, size cleared
grep -q '^command-play --fullscreen --name command-desktops-bench -- bash -c .* env=COMMAND_GAMING_SIZE=1920x1080 COMMAND_OS_GRAPHICS=/usr/bin/env vt_before=1$' "$F/log" || fail "command-play call"
grep -q '^DESKTOP setup=gaming-mode median_ms=3[0-9].5 .* hash=h42 .* window=1920x1080 in_gaming_mode=yes tty_after=1 kwin_kept=yes play_size=1920x1080 play_graphics=/usr/bin/env shot=.*/shot.png' "$F/run.txt" || fail "gaming-mode line"
grep -q '^NATIVE_BATTLE_BENCH' "$F/out/gaming-mode/game.log" || fail "gaming-mode game log"
(( $(wc -w < "$F/out/gaming-mode/roots") == 2 )) || fail "gaming-mode roots"
[[ ! -s $F/menv && $(cat "$F/vt") == 1 ]] || fail "Gaming Mode size or tty left behind"
grep -q 'unit=claude-desktops-return' "$F/log" || fail "no return timer before Omarchy"
[[ $(cat "$F/units/claude-desktops-return.timer") == inactive ]] || fail "return timer left armed"
for u in command-kde-console.service:active command-omarchy-console.service:inactive command-kde-inner.service:inactive command-kde-inner.path:active; do
    [[ $(cat "$F/units/${u%%:*}") == "${u#*:}" ]] || fail "final state of ${u%%:*}"
done
# setup (a) really had Omarchy-in-KDE off, and (e) had it on
(( $(wc -w < "$F/out/kde/roots") == 1 && $(wc -w < "$F/out/kde-work/roots") == 2 )) || fail "desktop process roots"
# interrupted while Omarchy is on the screen: KDE and the starting state come back
touch "$F/slow"; : > "$F/log"
SETUPS=omarchy OUT=$F/out2 "$BASH" "$F/run-desktops.sh" > "$F/run2.txt" 2> "$F/err2.txt" & r=$!
for ((i = 0; i < 100; i++)); do grep -q '^game ' "$F/log" && break; sleep 0.1; done
[[ $(cat "$F/units/command-omarchy-console.service") == active ]] || fail "interrupt test never reached Omarchy"
kill -TERM "$r"; wait "$r" && fail "interrupted run reported success"
grep -q 'DESKTOPS_VERDICT HOLD stopped before the end' "$F/err2.txt" || fail "no HOLD after interrupt"
grep -q 'restored=yes' "$F/err2.txt" || fail "not restored after interrupt"
for u in command-kde-console.service:active command-omarchy-console.service:inactive command-kde-inner.service:inactive command-kde-inner.path:active claude-desktops-return.timer:inactive; do
    [[ $(cat "$F/units/${u%%:*}") == "${u#*:}" ]] || fail "after interrupt: ${u%%:*}"
done
# interrupted while Gaming Mode is on the screen: tty1, KDE and the starting state come back
for ((i = 0; i < 150; i++)); do grep -qs godot "$F"/proc/*/comm || break; sleep 0.1; done   # the slow game above ends
: > "$F/log"
SETUPS=gaming-mode OUT=$F/out3 "$BASH" "$F/run-desktops.sh" > "$F/run3.txt" 2> "$F/err3.txt" & r=$!
for ((i = 0; i < 100; i++)); do grep -q '^game ' "$F/log" && break; sleep 0.1; done
[[ $(cat "$F/vt") == 2 && -s $F/menv ]] || fail "interrupt test never reached Gaming Mode"
kill -TERM "$r"; wait "$r" && fail "interrupted Gaming Mode run reported success"
grep -q 'DESKTOPS_VERDICT HOLD stopped before the end' "$F/err3.txt" || fail "no HOLD after Gaming Mode interrupt"
grep -q 'restored=yes now .* tty=1' "$F/err3.txt" || fail "not restored after Gaming Mode interrupt"
[[ $(cat "$F/vt") == 1 && ! -s $F/menv && $(cat "$F/units/command-gaming@play.service") == inactive ]] || fail "Gaming Mode left behind"
[[ $(cat "$F/units/claude-desktops-return.timer") == inactive ]] || fail "return timer left armed after Gaming Mode"
echo "TEST_RUN OK $(grep -oE 'by_median=[^ ]+' <<< "$v")"
