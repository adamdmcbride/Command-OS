#!/usr/bin/env bash
# Offline test for stage-run.sh: stage the MacBook's /run tree into a temporary folder and check
# it. With CXX set (the Linux builder: CXX=x86_64-linux-gnu-g++) it also builds the three programs
# and checks they are static x86-64. With systemd-analyze present it verifies every unit and
# drop-in against the tree. Prints "TEST_STAGE_RUN OK n/n" or exits 1.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
t=$(mktemp -d "${TMPDIR:-/tmp}/stage-run.XXXXXX"); trap 'rm -rf "$t"' EXIT
pass=0 fail=0
ok(){ if eval "$2"; then pass=$((pass + 1)); else fail=$((fail + 1)); echo "FAIL: $1"; fi; }
o=$t/command-run
bash "$here/stage-run.sh" "$o" ${CXX:-} >"$t/log" 2>&1; rc=$?
ok "stage-run.sh succeeds" '[[ $rc == 0 ]] || { cat "$t/log"; false; }'
L=$o/command-os/lib B=$o/command-os/bin U=$o/systemd/system
for f in "$L/switch-desktop" "$L/command-gaming-session" "$L/command-wifi-watchdog" \
    "$L/session-helpers/steamos-session-select" "$B/command-play" "$B/command-fan-max" "$B/command-os-graphics"; do
    ok "executable ${f#"$o"/}" '[[ -x $f && -f $f ]]'
done
ok "switch.env beside the switch, not executable" '[[ -f $L/switch.env && ! -x $L/switch.env ]]'
ok "the shared scripts are the Pi's own, unchanged" \
    'cmp -s "$L/switch-desktop" "$here/../../../gaming/pi5/sessions/switch/switch-desktop" &&
     cmp -s "$B/command-fan-max" "$here/../../../pi5/fan/command-fan-max" &&
     cmp -s "$L/command-wifi-watchdog" "$here/../../../pi5/wifi-watchdog/command-wifi-watchdog"'
ok "KDE is the default: command-seat drop-in starts kwin and plasmashell (through command-kde-shell)" \
    'grep -q "^ExecStart=$" "$U/command-seat.service.d/50-command-kde.conf" &&
     grep -q "^ExecStart=.*WAYLAND_DISPLAY=kde02 /usr/bin/dbus-run-session -- /usr/bin/kwin_wayland .*--socket kde02 .*/run/command-os/lib/command-kde-shell$" "$U/command-seat.service.d/50-command-kde.conf" &&
     grep -q "^UnsetEnvironment=.*GBM_BACKENDS_PATH" "$U/command-seat.service.d/50-command-kde.conf" &&
     grep -q "^exec /usr/bin/plasmashell" "$L/command-kde-shell"'
ok "Omarchy has its own unit, not enabled" \
    '[[ -f $U/command-omarchy-console.service ]] && ! grep -q "^\[Install\]" "$U/command-omarchy-console.service" &&
     ! find "$o" -path "*wants/command-omarchy-console.service" | grep -q .'
ok "the switch and Gaming Mode units are the Pi's, with Mac drop-ins" \
    'cmp -s "$U/command-gaming@.service" "$here/../../../gaming/pi5/sessions/switch/command-gaming@.service" &&
     grep -q "^User=deck$" "$U/command-gaming@.service.d/50-macbook.conf" &&
     grep -q "^ExecStart=/run/command-os/lib/switch-desktop %i$" "$U/command-desktop-switch@.service.d/50-macbook.conf"'
ok "WiFi watchdog enabled, run from /run" \
    '[[ $(readlink "$U/multi-user.target.wants/command-wifi-watchdog.service") == ../command-wifi-watchdog.service ]] &&
     grep -q "^ExecStart=/run/command-os/lib/command-wifi-watchdog$" "$U/command-wifi-watchdog.service.d/50-macbook.conf"'
ok "session controller bind mount enabled" \
    '[[ -f "$U/usr-local-bin-command\x2dos\x2dsession.mount" && -L "$U/local-fs.target.wants/usr-local-bin-command\x2dos\x2dsession.mount" ]]'
ok "polkit rules for deck, none left for steamos" \
    '[[ $(grep -l "subject.user == \"deck\"" "$o"/polkit-1/rules.d/*.rules | wc -l | tr -d " ") == 2 ]] && ! grep -rq steamos "$o/polkit-1"'
ok "no file names the Pi's user, home or HDMI outside the Pi's own units" \
    '! grep -rlE "/home/steamos|HDMI-A" "$o" | grep -vE "/systemd/system/command-gaming@\.service$|/command-os/lib/(switch-desktop|command-gaming-session)$|/MANIFEST$" | grep -q .'
ok "MANIFEST lists every file" '[[ $(grep -c . "$o/MANIFEST") == $(find "$o" -type f ! -name MANIFEST | wc -l | tr -d " ") ]]'
ok "nothing writable by group or others" '! find "$o" ! -type l \( -perm -g+w -o -perm -o+w \) | grep -q .'
if [[ -n ${CXX:-} ]]; then
    ok "desktop-ready built static x86-64" 'file "$L/command-desktop-ready" | grep -q "x86-64.*statically linked"'
    for p in command-game-quiet command-os-session command-steam-check; do
        ok "$p built static x86-64" 'file "$B/$p" | grep -q "x86-64.*statically linked"'
    done
else
    ok "without CXX the programs are left out" '[[ ! -e $B/command-game-quiet && ! -e $B/command-os-session && ! -e $B/command-steam-check ]]'
fi
if (( $# )); then
    # Compare the actual packaged wrapper with the image builder's Intel output.
    wrapper=$1/command-omarchy-session
    ok "package includes the generated Intel Omarchy session" \
        '[[ -x $wrapper && ! -L $wrapper ]] &&
         "${HOSTCXX:-c++}" -std=c++20 "$here/../../src/desktop.cpp" -o "$t/desktop" &&
         "$t/desktop" --emit-session "$here/../../../omarchy/files" >"$t/session" &&
         cmp -s "$t/session" "$wrapper"'
fi
if command -v systemd-analyze >/dev/null; then
    # Verify the Mac's units as systemd would load them from /run, with stand-ins for the units
    # that live on the Mac's disk.
    r=$t/root; mkdir -p "$r/etc/systemd/system" "$r/run" "$r/usr/bin" "$r/home/deck"
    cp -R "$o/." "$r/run/"
    cp "$here/../command-seat.service" "$r/etc/systemd/system/"
    printf '[Mount]\nWhat=/x\nWhere=/opt/commandos/omarchy/root\n' >"$r/etc/systemd/system/opt-commandos-omarchy-root.mount"
    out=$(cd "$r" && SYSTEMD_UNIT_PATH="$r/etc/systemd/system:$r/run/systemd/system:" systemd-analyze verify --root="$r" \
        --man=no command-seat.service command-omarchy-console.service command-desktop-switch@kde.service \
        command-gaming@steam.service command-wifi-watchdog.service 2>&1 |
        tee "$t/verify.log" | grep -vE "is not executable|No such file or directory|Command .* is not|ignoring|Failed to prepare filename|not found|getty@tty|systemd-logind|user-sessions" )
    ok "systemd-analyze verify: no unit errors" '[[ -z $out ]] || { echo "$out"; false; }'
    [[ -z ${VERBOSE:-} ]] || cat "$t/verify.log"
fi
echo "TEST_STAGE_RUN $([[ $fail == 0 ]] && echo OK || echo FAIL) $pass/$((pass + fail))"
((fail == 0))
