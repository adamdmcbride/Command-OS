#!/bin/sh
# Tests for command-game-quiet without a desktop: a stub systemctl on PATH, a
# fake /proc tree and real sleep processes standing in for desktop daemons.
# usage: run-tests.sh /path/to/command-game-quiet
set -u
bin=${1:?usage: run-tests.sh /path/to/command-game-quiet}
here=$(cd "$(dirname "$0")" && pwd)
uid=$(id -u)
pass=0 fail=0 failed=
sleepers=

setup() {
    T=$(mktemp -d "${TMPDIR:-/tmp}/quiet-test.XXXXXX")
    export QUIET_STUB=$T/stub COMMAND_GAME_QUIET_STATE_DIR=$T/state COMMAND_GAME_QUIET_PROC=$T/proc
    export COMMAND_GAME_QUIET_EXTRA=$T/extra COMMAND_GAME_QUIET_USER_RUNTIME=$T/user-runtime
    export PATH="$here:$PATH" XDG_RUNTIME_DIR=/run/command-kde DBUS_SESSION_BUS_ADDRESS=unix:path=/run/command-kde/bus
    mkdir -p "$QUIET_STUB" "$T/proc"
    : >"$QUIET_STUB/units"
    : >"$QUIET_STUB/calls"
}
teardown() {
    for p in $sleepers; do kill -CONT "$p" 2>/dev/null; kill "$p" 2>/dev/null; done
    sleepers=
    rm -rf "$T"
}
unit() { # scope name [active] [freezer] [cgroup]
    ucg=/user.slice/user-$uid.slice/user@$uid.service/app.slice/$2
    [ "$1" = user ] || ucg=/system.slice/$2
    echo "$1 $2 ${3:-active} ${4:-running} ${5:-$ucg}" >>"$QUIET_STUB/units"
}
desktop_units() {
    for u in app-org.kde.discover.notifier@autostart.service kde-baloo.service \
        app-baloo_file@autostart.service plasma-baloorunner.service plasma-krunner.service \
        app-org.kde.kalendarac@autostart.service plasma-ksystemstats.service localsearch-3.service \
        tracker-miner-fs-3.service plasma-kactivitymanagerd.service; do unit user "$u"; done
    unit system packagekit.service
    unit system command-kde-inner.service
}
fakeproc() { # pid comm [uid] [cgroup] [start] [state]
    d=$T/proc/$1
    mkdir -p "$d"
    printf '%s\n' "$2" >"$d/comm"
    printf '%s (%s) %s 1 1 1 0 -1 0 0 0 0 0 0 0 0 0 20 0 1 0 %s 0 0\n' "$1" "$2" "${6:-S}" "${5:-4242}" >"$d/stat"
    printf 'Name:\t%s\nUid:\t%s\t%s\t%s\t%s\n' "$2" "${3:-$uid}" "${3:-$uid}" "${3:-$uid}" "${3:-$uid}" >"$d/status"
    printf '0::%s\n' "${4:-/user.slice/user-$uid.slice/session-30.scope}" >"$d/cgroup"
}
# Detached from this shell so killing them prints no job messages.
sleeper() { last=$(sh -c 'sleep 60 >/dev/null 2>&1 & echo $!'); sleepers="$sleepers $last"; }
pstate() { ps -o stat= -p "$1" 2>/dev/null | cut -c1; }
calls() { grep -E "^$1 " "$QUIET_STUB/calls" | cut -d' ' -f2- ; }
check() { # name condition...
    name=$1; shift
    if "$@"; then pass=$((pass + 1)); echo "ok - $name"
    else fail=$((fail + 1)); failed="$failed
  $name"; echo "not ok - $name"; fi
}
same() { [ "$1" = "$2" ] || { printf 'expected:\n%s\ngot:\n%s\n' "$2" "$1" >&2; return 1; }; }
wait_gone() { i=0; while [ -e "$1" ] && [ $i -lt 100 ]; do sleep 0.05; i=$((i + 1)); done; [ ! -e "$1" ]; }

expected_freeze='user app-org.kde.discover.notifier@autostart.service
user kde-baloo.service
user app-baloo_file@autostart.service
user plasma-baloorunner.service
user plasma-krunner.service
user app-org.kde.kalendarac@autostart.service
user plasma-ksystemstats.service
user localsearch-3.service
user tracker-miner-fs-3.service
system packagekit.service
user plasma-kactivitymanagerd.service'
reversed() { awk '{l[NR]=$0} END {for (i=NR; i>0; i--) print l[i]}'; }

# 1. Freeze in list order, thaw in exact reverse.
setup; desktop_units
"$bin" start 2>/dev/null
check "start freezes the desktop list in order" same "$(calls freeze)" "$expected_freeze"
check "start leaves Omarchy running when no game PID is known" sh -c "! grep -q command-kde-inner '$QUIET_STUB/calls'"
"$bin" stop 2>/dev/null
check "stop thaws in exact reverse order" same "$(calls thaw)" "$(echo "$expected_freeze" | reversed)"
check "stop removes the state file" test ! -e "$T/state/state"
check "user units reach the real user manager, not the KDE private bus" \
    same "$(sort -u "$QUIET_STUB/env")" "XDG_RUNTIME_DIR=$T/user-runtime DBUS_SESSION_BUS_ADDRESS=unset"
teardown

# 2. Start twice and stop twice.
setup; desktop_units
"$bin" start 2>/dev/null; r1=$?
"$bin" start 2>/dev/null; r2=$?
check "start twice succeeds both times" same "$r1 $r2" "0 0"
check "second start freezes nothing again" same "$(calls freeze | wc -l | tr -d ' ')" 11
"$bin" stop 2>/dev/null; r1=$?
"$bin" stop 2>/dev/null; r2=$?
check "stop twice succeeds both times" same "$r1 $r2" "0 0"
check "second stop thaws nothing again" same "$(calls thaw | wc -l | tr -d ' ')" 11
check "stop without start is a no-op" sh -c "'$bin' stop && test ! -e '$T/state/state'"
teardown

# 3. Units frozen by someone else, inactive or missing stay untouched.
setup
unit user plasma-krunner.service active frozen
unit user kde-baloo.service inactive
unit user plasma-baloorunner.service
"$bin" start 2>/dev/null; "$bin" stop 2>/dev/null
check "only the running active unit is frozen and thawed" \
    same "$(cat "$QUIET_STUB/calls")" "freeze user plasma-baloorunner.service
thaw user plasma-baloorunner.service"
check "a unit someone else froze stays frozen" grep -q "plasma-krunner.service active frozen" "$QUIET_STUB/units"
teardown

# 4. The caller dies between a freeze and anything after it.
setup; desktop_units
echo plasma-krunner.service >"$QUIET_STUB/crash"
rc=$(sh -c '"$0" start 2>/dev/null; echo $?' "$bin" 2>/dev/null)
check "simulated crash kills start during the krunner freeze" test "$rc" -ge 128
check "the state file already lists the unit frozen at the crash" grep -qx "user plasma-krunner.service" "$T/state/state"
rm "$QUIET_STUB/crash"
"$bin" stop 2>/dev/null
check "stop after the crash thaws exactly what was frozen, in reverse" \
    same "$(calls thaw)" "user plasma-krunner.service
user plasma-baloorunner.service
user app-baloo_file@autostart.service
user kde-baloo.service
user app-org.kde.discover.notifier@autostart.service"
check "no unit is left frozen after the crash and stop" sh -c "! grep -q ' frozen ' '$QUIET_STUB/units'"
teardown

setup; desktop_units
echo plasma-krunner.service >"$QUIET_STUB/crash"
sh -c '"$0" start 2>/dev/null' "$bin" 2>/dev/null
rm "$QUIET_STUB/crash"
"$bin" start 2>/dev/null
check "start after a crash resumes without freezing anything twice" \
    same "$(calls freeze | sort | uniq -d)" ""
check "start after a crash completes the list" same "$(calls freeze | wc -l | tr -d ' ')" 11
"$bin" stop 2>/dev/null
check "and stop then thaws all of it" sh -c "! grep -q ' frozen ' '$QUIET_STUB/units'"
teardown

# 5. Never pause audio, network, compositor, buses, input or editors, even when asked.
setup; desktop_units
for u in pipewire.service pipewire-pulse.service wireplumber.service plasma-kwin_wayland.service \
    dbus-broker.service plasma-kded6.service plasma-kglobalaccel.service bluetooth.service; do
    unit user "$u"; echo "user $u" >>"$T/extra"
done
unit system NetworkManager.service; echo "system NetworkManager.service" >>"$T/extra"
unit system command-kde-console.service; echo "system command-kde-console.service" >>"$T/extra"
unit system command-seat.service; echo "system command-seat.service" >>"$T/extra"
for c in konsole kate kwin_wayland pipewire plasmashell; do
    sleeper; fakeproc "$last" "$c"
    [ "$c" = plasmashell ] || echo "proc $c" >>"$T/extra"
done
"$bin" start 2>"$T/err"
check "never-pause units are not frozen" \
    sh -c "! grep -Eq 'pipewire|wireplumber|kwin|dbus|kded|kglobalaccel|bluetooth|NetworkManager|console|command-seat' '$QUIET_STUB/calls'"
stopped=0; for p in $sleepers; do [ "$(pstate "$p")" = T ] && stopped=1; done
check "editors, terminals, kwin, pipewire and plasmashell are not stopped" same "$stopped" 0
check "refusals are reported" grep -q "never pauses user pipewire.service" "$T/err"
check "the MacBook's KDE unit is never paused" grep -q "never pauses system command-seat.service" "$T/err"
"$bin" stop 2>/dev/null
teardown

# 6. Never freeze the unit that holds the game.
setup; desktop_units
sleeper; game=$last
fakeproc "$game" game "$uid" /system.slice/command-kde-inner.service/app
"$bin" start --watch "$game" 2>/dev/null
check "Omarchy unit holding the game keeps running" sh -c "! grep -q 'freeze system command-kde-inner' '$QUIET_STUB/calls'"
"$bin" stop 2>/dev/null
teardown
setup; desktop_units
sleeper; game=$last
"$bin" start --watch "$game" 2>/dev/null
check "Omarchy not holding the game is frozen while a known game runs" grep -q "freeze system command-kde-inner.service" "$QUIET_STUB/calls"
"$bin" stop 2>/dev/null
teardown

# 7. Daemons sharing the KDE login scope get SIGSTOP/SIGCONT, by exact name only.
setup
sleeper; kamd=$last; fakeproc "$kamd" kactivitymanage
sleeper; kr=$last; fakeproc "$kr" krunner
sleeper; unitproc=$last; fakeproc "$unitproc" krunner "$uid" "/user.slice/user-$uid.slice/user@$uid.service/app.slice/plasma-krunner.service"
sleeper; rootproc=$last; fakeproc "$rootproc" baloo_file 0
sleeper; near=$last; fakeproc "$near" krunnerx
"$bin" start 2>/dev/null
check "kactivitymanagerd and krunner in the login scope are stopped" same "$(pstate "$kamd")$(pstate "$kr")" TT
check "a process inside a user unit, another user's process and a near name are left alone" \
    same "$(pstate "$unitproc")$(pstate "$rootproc")$(pstate "$near")" SSS
"$bin" stop 2>/dev/null
check "stop continues both" same "$(pstate "$kamd")$(pstate "$kr")" SS
teardown

# 8. A recorded PID that now belongs to another process is not continued.
setup
sleeper; p=$last; fakeproc "$p" krunner
"$bin" start 2>/dev/null
fakeproc "$p" krunner "$uid" "" 9999
"$bin" stop 2>/dev/null
check "a reused PID (new start time) is not sent SIGCONT" same "$(pstate "$p")" T
teardown

# 9. Thaw when the watched game exits.
setup; desktop_units
sleep 1 & game=$!
"$bin" start --watch "$game" 2>/dev/null
check "watch: frozen while the game runs" grep -q "^holder $game " "$T/state/state"
wait "$game"
wait_gone "$T/state/state"
check "watch: state cleared after the game exits" test ! -e "$T/state/state"
check "watch: everything thawed after the game exits" sh -c "! grep -q ' frozen ' '$QUIET_STUB/units'"
teardown

# 10. A watcher that is told to stop (desktop logout) still thaws.
setup; desktop_units
sleeper; game=$last
"$bin" start --watch "$game" 2>/dev/null
watcher=$(awk '$1 == "watcher" {print $2}' "$T/state/state")
[ -n "$watcher" ] && kill -TERM "$watcher"
wait_gone "$T/state/state"
check "watcher thaws on SIGTERM" sh -c "test -n '$watcher' && ! grep -q ' frozen ' '$QUIET_STUB/units'"
teardown

# 11. run wraps a game: exit status passes through, thaw follows.
setup; desktop_units
"$bin" run -- sh -c 'grep -q " frozen " "$QUIET_STUB/units" && exit 3' 2>/dev/null; rc=$?
check "run: game sees the desktop frozen and its exit status passes through" same "$rc" 3
check "run: everything thawed afterwards" sh -c "! grep -q ' frozen ' '$QUIET_STUB/units' && test ! -e '$T/state/state'"
teardown

# 12. Two games: the first to exit does not thaw under the second.
setup; desktop_units
sleeper; a=$last; sleeper; b=$last
"$bin" start --watch "$a" 2>/dev/null
"$bin" start --watch "$b" 2>/dev/null
"$bin" stop --holder "$a" 2>/dev/null
check "holders: no thaw while another game holds quiet mode" same "$(calls thaw)" ""
"$bin" stop --holder "$b" 2>/dev/null
check "holders: last holder thaws everything, Omarchy included" same "$(calls thaw | wc -l | tr -d ' ')" 12
teardown

# 13. reconcile resumes after every holder died with its watcher.
setup; desktop_units
sh -c 'exit 0' & dead=$!; wait "$dead"
mkdir -p -m 700 "$T/state"
printf 'command-game-quiet 1\nholder %s 0\nuser plasma-krunner.service\ndone\n' "$dead" >"$T/state/state"
sed -i.bak 's/plasma-krunner.service active running/plasma-krunner.service active frozen/' "$QUIET_STUB/units"
"$bin" reconcile 2>/dev/null
check "reconcile thaws when the recorded game is gone" same "$(calls thaw)" "user plasma-krunner.service"
teardown

# 14. A failed freeze is not thawed later.
setup; desktop_units
echo plasma-krunner.service >"$QUIET_STUB/fail"
"$bin" start 2>/dev/null; rm "$QUIET_STUB/fail"; "$bin" stop 2>/dev/null
check "a freeze that failed is not thawed" sh -c "! grep -q 'thaw user plasma-krunner' '$QUIET_STUB/calls'"
teardown

echo "$pass passed, $fail failed"
[ $fail -eq 0 ] || { echo "failed:$failed"; exit 1; }
