#!/usr/bin/env bash
# Offline: run-desktops.sh with each machine's settings (../../machines). It runs test_run.sh's
# fake-Pi fixture as changed copies and adds checks for each:
#   pi5           the Pi's settings file, detected from /proc/device-tree/model: same results
#   macbookpro11  detected from /sys/class/dmi/id/product_name, with the Mac's unit names,
#                 /run/command-os tools, /run/systemd/system units, the coretemp temperature,
#                 no trial flag and the fan tool; then a run without Work
#   errors        an unknown machine name, and a copy without its settings, stop with status 2
# Needs bash 4+ (macOS: /opt/homebrew/bin/bash test_machines.sh) and python3.
# Prints TEST_MACHINES OK n/n or exits 1.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
export MACHINES=$(cd "$here/../../machines" && pwd)
T=$(mktemp -d "${TMPDIR:-/tmp}/desktops-machines.XXXXXX"); trap 'rm -rf "$T"' EXIT
cp "$here/run-desktops.sh" "$here/desk.py" "$T/"
pass=0 fail=0
ok(){ if [[ $1 == 0 ]]; then pass=$((pass + 1)); echo "ok   $2"; else fail=$((fail + 1)); echo "FAIL $2"; [[ -n ${3:-} ]] && tail -25 "$3"; fi; }

# variant NAME: test_run.sh changed by $T/NAME.rules, python that sets SUBS, a list of
# (regex, literal) applied to each line, and AFTER, a list of (regex, text) adding text after the
# matching line. The checks in $T/NAME.extra go before its final OK line. The settings files are
# moved into the fixture the same way test_run.sh moves the runner.
variant(){
    python3 -I - "$here/test_run.sh" "$T/$1.rules" "$T/$1.extra" "$T/test_$1.sh" <<'EOF'
import re, sys
src, rules, extra, out = sys.argv[1:]
env = {}
exec(open(rules).read(), env)
copy = ('mkdir -p "$F/machines"; for m in "$MACHINES"/*; do sed -E'
        " -e 's#(^|[^A-Za-z0-9_.-])/(usr/local|etc/systemd/system|run|proc|sys)/#\\1@F@/\\2/#g'"
        " -e 's#=/etc/systemd/system}#=@F@/etc/systemd/system}#' -e 's#/home/(steamos|deck)#@F@/home#g'"
        ' -e "s#@F@#$F#g" "$m" > "$F/machines/${m##*/}"; done')
subs = env.get("SUBS", [])
after = env.get("AFTER", []) + [(r'^cp "\$here/desk\.py" "\$F/desk\.py"', copy)]
text, used = [], set()
for line in open(src):
    for pat, lit in subs:
        if re.search(pat, line):
            used.add(pat)
            line = re.sub(pat, lambda m: lit, line)
    if line.startswith('echo "TEST_RUN OK'):
        text.append(open(extra).read())
    text.append(line)
    for pat, add in after:
        if re.search(pat, line):
            used.add(pat)
            text.append(add.rstrip("\n") + "\n")
missing = [p for p, _ in subs + after if p not in used]
if missing:
    sys.exit(f"test_run.sh has no line for: {missing}")
open(out, "w").write("".join(text))
EOF
}

# ---- pi5: settings loaded, nothing changes ----
cat > "$T/pi5.rules" <<'EOF'
AFTER = [(r'^echo fixture-boot ',
          'mkdir -p "$F/proc/device-tree"; printf "Raspberry Pi 5 Model B Rev 1.1\\0" > "$F/proc/device-tree/model"')]
EOF
cat > "$T/pi5.extra" <<'EOF'
grep -q '^machine=pi5 user=' "$F/check.txt" || fail "pi5 not detected"
grep -q '^machine=pi5 .* temp=thermal:thermal_zone0 fan=none ' "$F/out/freeze.txt" || fail "pi5 freeze line"
EOF
variant pi5 || exit 1
out=$("$BASH" "$T/test_pi5.sh" 2>&1); rc=$?; echo "$out" > "$T/pi5.out"
[[ $rc == 0 && $out == *"TEST_RUN OK"* ]]; ok $? "pi5 settings: $(grep -o 'TEST_RUN [A-Z]*.*' <<< "$out" | head -1)" "$T/pi5.out"

# ---- macbookpro11: the Mac's names and paths ----
cat > "$T/mac.rules" <<'EOF'
SUBS = [
    (r'command-kde-console\.service', 'command-seat.service'),
    (r'\$F/etc/systemd/system', '$F/run/systemd/system'),
    (r'\$F/usr/local/lib/command-os', '$F/run/command-os/lib'),
    (r'\$F/usr/local/bin', '$F/run/command-os/bin'),
    (r'"\$F/run/command-trial-confirmed" ', ''),
    (r'claude-pi/bin/godot-clock3', 'claude-mbp/bin/godot'),
    (r'claude-pi/bin', 'claude-mbp/bin'),
    # thermal_zone0 and acpitz read 99 C, above COOL_C and HOT_C: the run passes only if coretemp is read
    (r'^echo 41000 > "\$F/sys/class/thermal/thermal_zone0/temp"$',
     'echo 99000 > "$F/sys/class/thermal/thermal_zone0/temp"; mkdir -p "$F/sys/class/hwmon/hwmon0" "$F/sys/class/hwmon/hwmon3"\n'
     'echo acpitz > "$F/sys/class/hwmon/hwmon0/name"; echo 99000 > "$F/sys/class/hwmon/hwmon0/temp1_input"\n'
     'echo coretemp > "$F/sys/class/hwmon/hwmon3/name"; echo 41000 > "$F/sys/class/hwmon/hwmon3/temp1_input"'),
    (r'^export SRC=', 'export SIZE=1920x1080 COOL_MAX_S=3 SRC='),
]
AFTER = [(r'^echo fixture-boot ',
          'mkdir -p "$F/sys/class/dmi/id" "$F/run/command-os/bin"; echo MacBookPro11,1 > "$F/sys/class/dmi/id/product_name"\n'
          "printf '%s\\n' '#!/usr/bin/env bash' 'echo \"$*\" >> \"$F/fanlog\"; shift; exec \"$@\"' > \"$F/run/command-os/bin/command-fan-max\"\n"
          'chmod +x "$F/run/command-os/bin/command-fan-max"')]
EOF
cat > "$T/mac.extra" <<'EOF'
grep -q '^machine=macbookpro11 user=.* units=.*/run/systemd/system switch=.*/run/command-os/lib/switch-desktop temp=hwmon:coretemp:temp1_input (.*/sys/class/hwmon/hwmon3/temp1_input) fan=.*/run/command-os/bin/command-fan-max trial=none gpu=/dev/dri/card0 eDP-1 2560x1600$' "$F/check.txt" || fail "Mac check line: $(grep ^machine= "$F/check.txt")"
grep -q '^-- .*bash .*/run-desktops.sh$' "$F/fanlog" || fail "the run was not held under the fan tool: $(cat "$F/fanlog" 2>/dev/null)"
grep -q '^machine=macbookpro11 user=.* connector=eDP-1 panel=2560x1600 temp=hwmon:coretemp:temp1_input .*kwin_output_config=.*/home/.config/kwinoutputconfig.json ' "$F/out/freeze.txt" || fail "Mac freeze line"
grep -q 'max_C=41.0' "$F/out/kde/result.txt" || fail "temperature not from coretemp"
grep -q 'exec .*/run/command-os/lib/switch-desktop kde' "$F/log" || fail "return timer does not use the Mac's switch"
# without Work installed (its units inactive, as unknown units are): kde-work skipped, the setups
# never stop Work (work_off) and nothing starts it
for ((i = 0; i < 150; i++)); do grep -qs godot "$F"/proc/*/comm || break; sleep 0.1; done
mv "$F/run/systemd/system/command-kde-inner.service" "$F/inner.off"; : > "$F/log"
echo inactive > "$F/units/command-kde-inner.path"
"$BASH" "$F/run-desktops.sh" --check > "$F/check-nowork.txt"
grep -q '^setup kde-work: SKIP (command-kde-inner.service not installed)$' "$F/check-nowork.txt" || fail "no-Work skip"
SETUPS="kde kde-work" OUT=$F/out4 "$BASH" "$F/run-desktops.sh" > "$F/run4.txt" 2> "$F/err4.txt" || fail "no-Work run: $(tail -3 "$F/err4.txt")"
grep -q '^DESKTOPS_VERDICT OK ran=kde failed=none skipped=kde-work ' "$F/run4.txt" || fail "no-Work verdict: $(grep VERDICT "$F/run4.txt")"
! grep -qE 'systemctl (stop command-kde-inner.path command-kde-inner.service|start .*command-kde-inner)' "$F/log" || fail "Work touched on a machine without it"
EOF
variant mac || exit 1
out=$("$BASH" "$T/test_mac.sh" 2>&1); rc=$?; echo "$out" > "$T/mac.out"
[[ $rc == 0 && $out == *"TEST_RUN OK"* ]]; ok $? "macbookpro11 settings: $(grep -o 'TEST_RUN [A-Z]*.*' <<< "$out" | head -1)" "$T/mac.out"

# ---- errors ----
COMMAND_MACHINE=nosuch "$BASH" "$here/run-desktops.sh" --check > "$T/e1" 2>&1; rc=$?
[[ $rc == 2 ]] && grep -q 'no settings for COMMAND_MACHINE=nosuch' "$T/e1"; ok $? "unknown machine stops with 2 (rc=$rc)" "$T/e1"
COMMAND_MACHINE=macbookpro11 "$BASH" "$T/run-desktops.sh" --check > "$T/e2" 2>&1; rc=$?
[[ $rc == 2 ]] && grep -q 'no machine settings beside' "$T/e2"; ok $? "a copy without machines/ refuses the Mac (rc=$rc)" "$T/e2"

echo "TEST_MACHINES $([[ $fail == 0 ]] && echo OK || echo FAIL) $pass/$((pass + fail))"
[[ $fail == 0 ]]
