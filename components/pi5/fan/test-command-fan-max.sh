#!/bin/bash
# Offline test for command-fan-max against a fake thermal zone. No device access.
set -u
here=$(cd "$(dirname "$0")" && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
mkdir -p "$t/bin" "$t/cooling_device0" "$t/zone"
printf '#!/bin/bash\n[[ $1 == -n ]] && shift\nexec "$@"\n' > "$t/bin/sudo"; chmod +x "$t/bin/sudo"
echo pwm-fan > "$t/cooling_device0/type"; echo 0 > "$t/cooling_device0/cur_state"; echo 4 > "$t/cooling_device0/max_state"
ln -s "$t/cooling_device0" "$t/zone/cdev0"
echo step_wise > "$t/zone/policy"; echo 44000 > "$t/zone/temp"
export PATH="$t/bin:$PATH" COMMAND_FAN_ZONE="$t/zone" COMMAND_FAN_LOCK="$t/fan.lock"
F="$here/command-fan-max" pass=0 fail=0
ok(){ if eval "$2"; then pass=$((pass+1)); else fail=$((fail+1)); echo "FAIL: $1"; fi; }
pol(){ cat "$t/zone/policy"; }; cur(){ cat "$t/cooling_device0/cur_state"; }

# Broken max and failed write after switching policy must never launch a test.
: > "$t/cooling_device0/max_state"
"$F" -- touch "$t/launched" 2>/dev/null; rc=$?
ok "invalid top" '[[ $rc == 70 && ! -e $t/launched && $(pol) == step_wise ]]'
rm -f "$t/launched"; echo step_wise > "$t/zone/policy"
echo 4 > "$t/cooling_device0/max_state"
mkdir "$t/blocked"; mv "$t/cooling_device0/cur_state" "$t/backup"
ln -s "$t/blocked" "$t/cooling_device0/cur_state"
"$F" -- touch "$t/launched" 2>/dev/null; rc=$?
ok "restore after failed fan write" '[[ $rc == 70 && ! -e $t/launched && $(pol) == step_wise ]]'
rm "$t/cooling_device0/cur_state"; mv "$t/backup" "$t/cooling_device0/cur_state"

# A drift that cannot be corrected must stop the workload and restore policy.
COMMAND_FAN_RECHECK_S=0.1 "$F" -- bash -c '
    echo 1 > "$COMMAND_FAN_ZONE/cdev0/cur_state"
    : > "$COMMAND_FAN_ZONE/cdev0/max_state"
    exec sleep 5' 2>"$t/err"; rc=$?
ok "failed reassertion fails the run" '[[ $rc == 70 && $(pol) == step_wise ]] && grep -q "could not reassert" "$t/err"'
echo 4 > "$t/cooling_device0/max_state"

# Simulate a refused governor write. Even an otherwise successful workload
# must fail and the wrapper should leave the fan running.
cat > "$t/bin/tee" <<'STUB'
#!/bin/bash
data=$(cat)
[[ $data == step_wise ]] && exit 1
printf '%s' "$data" > "$1"
STUB
chmod +x "$t/bin/tee"
"$F" -- true 2>"$t/err"; rc=$?
ok "refused handback" '[[ $rc == 70 && $(pol) == user_space && $(cur) == 4 ]] && grep -q "automatic policy not confirmed" "$t/err"'
rm "$t/bin/tee"; "$F" auto >/dev/null

# A driver can return success without applying the requested policy.
cat > "$t/bin/tee" <<'STUB'
#!/bin/bash
data=$(cat)
[[ $data == step_wise ]] || printf '%s' "$data" > "$1"
STUB
chmod +x "$t/bin/tee"
"$F" -- true 2>"$t/err"; rc=$?
ok "ignored handback" '[[ $rc == 70 && $(pol) == user_space && $(cur) == 4 ]] && grep -q "automatic policy not confirmed" "$t/err"'
rm "$t/bin/tee"; "$F" auto >/dev/null

COMMAND_FAN_RECHECK_S=0.5 "$F" -- bash -c 'echo 2 > "$COMMAND_FAN_ZONE/cdev0/cur_state"' 2>"$t/err"; rc=$?
ok "drift at exit" '[[ $rc == 70 && $(pol) == step_wise ]] && grep -q "unconfirmed at exit" "$t/err"'

if [[ -n ${COMMAND_FAN_WAIT:-} && -x $COMMAND_FAN_WAIT ]]; then
    echo user_space > "$t/zone/policy"; echo 4 > "$t/cooling_device0/cur_state"
    sleep 0.3 & pid=$!
    "$COMMAND_FAN_WAIT" "$pid" 0.02 "$t/zone" "$t/zone/cdev0"; rc=$?
    ok "native observer saw child exit" '[[ $rc == 0 ]]'
    wait "$pid"
    sleep 1 & pid=$!
    echo 2 > "$t/cooling_device0/cur_state"
    "$COMMAND_FAN_WAIT" "$pid" 0.02 "$t/zone" "$t/zone/cdev0"; rc=$?
    ok "native observer detected drift" '[[ $rc == 1 ]]'
    "$COMMAND_FAN_WAIT" "$pid" 0 "$t/zone" "$t/zone/cdev0"; rc=$?
    ok "native observer rejects invalid interval" '[[ $rc == 2 ]]'
    kill "$pid" 2>/dev/null; wait "$pid" 2>/dev/null
    echo step_wise > "$t/zone/policy"; echo 0 > "$t/cooling_device0/cur_state"
fi

out=$("$F" -- bash -c 'echo $(cat "$COMMAND_FAN_ZONE/policy") $(cat "$COMMAND_FAN_ZONE/cdev0/cur_state")')
ok "held at max while running" '[[ $out == "user_space 4" ]]'
ok "auto after the test" '[[ $(pol) == step_wise && $(cur) == 0 ]]'
"$F" -- bash -c 'exit 7'; rc=$?
ok "passes the exit status" '[[ $rc == 7 ]]'
ok "auto after a failing test" '[[ $(pol) == step_wise ]]'

# two holders: the first one out must not hand the fan back while the second still runs
"$F" -- sleep 3 & long=$!
sleep 0.5
"$F" -- true
ok "still max while another test runs" '[[ $(pol) == user_space && $(cur) == 4 ]]'
wait "$long"
ok "auto once the last test ends" '[[ $(pol) == step_wise ]]'

# Check just this child. The desktop switch fixture also runs sleep 30.
"$F" -- bash -c 'echo "$$" > "$1"; exec sleep 30' _ "$t/pi.pid" & k=$!
sleep 0.5; kill -TERM "$k"; wait "$k"; rc=$?
ok "killed test exits 143" '[[ $rc == 143 ]]'
ok "auto after a kill" '[[ $(pol) == step_wise ]]'
ok "no stray sleep" '[[ -s $t/pi.pid ]] && ! kill -0 "$(<"$t/pi.pid")" 2>/dev/null'

# a script that writes step_wise itself while a test holds the fan: put back within the recheck
COMMAND_FAN_RECHECK_S=0.3 "$F" -- sleep 2 & h=$!
sleep 0.6; echo step_wise > "$t/zone/policy"; echo 1 > "$t/cooling_device0/cur_state"
sleep 0.8
ok "external reset undone while held" '[[ $(pol) == user_space && $(cur) == 4 ]]'
wait "$h"
ok "auto after the reset test" '[[ $(pol) == step_wise && $(cur) == 0 ]]'

"$F" status | grep -q 'policy=step_wise fan=' ; ok "status prints" '[[ $? == 0 ]]'
"$F" >/dev/null 2>&1; rc=$?
ok "usage without arguments" '[[ $rc == 64 ]]'
"$F" status | grep -q '^method=' && fail=$((fail+1)) && echo "FAIL: Pi took the Mac method"

# ---- MacBookPro11,1: applesmc present; hold the cooling service's request lock ----
mkdir -p "$t/applesmc.768" "$t/hwmon/hwmon2"
echo 2000 > "$t/applesmc.768/fan1_input"; echo 2000 > "$t/applesmc.768/fan1_min"; echo 6200 > "$t/applesmc.768/fan1_max"
echo coretemp > "$t/hwmon/hwmon2/name"; echo 52000 > "$t/hwmon/hwmon2/temp1_input"
: > "$t/request"
export COMMAND_FAN_SMC="$t/applesmc.768" COMMAND_FAN_REQUEST="$t/request" COMMAND_FAN_HWMON="$t/hwmon"
held(){ ! flock -n -x "$t/request" true; }   # someone holds a shared lock
echo step_wise > "$t/zone/policy"; echo 0 > "$t/cooling_device0/cur_state"
out=$("$F" -- bash -c 'flock -n -x "$COMMAND_FAN_REQUEST" true && echo free || echo held')
ok "mac: request lock held while running" '[[ $out == held ]]'
ok "mac: request lock free afterwards" '! held'
ok "mac: the Pi zone is never touched" '[[ $(pol) == step_wise && $(cur) == 0 ]]'
"$F" -- bash -c 'exit 5'; rc=$?
ok "mac: passes the exit status" '[[ $rc == 5 ]]'
"$F" -- sleep 3 & long=$!
sleep 0.5
"$F" -- true
ok "mac: still held while another test runs" 'held'
wait "$long"
ok "mac: free once the last test ends" '! held'
"$F" -- bash -c 'echo "$$" > "$1"; exec sleep 30' _ "$t/mac.pid" & k=$!
sleep 0.5; kill -TERM "$k"; wait "$k"; rc=$?
ok "mac: killed test exits 143 and frees the lock" '[[ $rc == 143 ]] && ! held'
ok "mac: no stray sleep" '[[ -s $t/mac.pid ]] && ! kill -0 "$(<"$t/mac.pid")" 2>/dev/null'
"$F" status | grep -q '^method=applesmc fan1=2000rpm(2000-6200) temp_mC=52000 request='; ok "mac: status prints" '[[ $? == 0 ]]'
rm "$t/request"
"$F" -- true 2>/dev/null; rc=$?
ok "mac: refuses without the cooling service (70)" '[[ $rc == 70 ]]'
COMMAND_FAN_METHOD=pi "$F" -- true
ok "COMMAND_FAN_METHOD=pi forces the Pi method" '[[ $(pol) == step_wise ]]'
echo "command-fan-max tests: $pass passed, $fail failed"
(( fail == 0 ))
