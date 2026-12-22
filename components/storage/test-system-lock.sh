#!/bin/bash
# Checks system-lock on Linux (it needs util-linux flock). Prints one line: PASS or FAIL and why.
set -u
here=$(cd "$(dirname "$0")" && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
export COMMAND_OS_LOCK_DIR=$t COMMAND_OS_PACMAN_LOCK=$t/db.lck
l=$here/system-lock fail=()
check() { [[ $2 == "$3" ]] || fail+=("$1: got $2 want $3"); }

out=$("$l" mesa -- echo ran); check "runs the command" "$out" ran
"$l" --check pacman; check "free lock passes the hook" $? 0
"$l" mesa -- bash -c "sleep 2" & sleep 0.5
grep -q '^mesa (pid' "$t/command-os-system.who"; check "names the holder" $? 0
"$l" --check pacman 2>"$t/err"; check "hook refuses while held" $? 75
grep -q 'mesa (pid' "$t/err"; check "says who holds it" $? 0
"$l" kernel -- true 2>/dev/null; check "second change refused" $? 75
wait
[[ -e $t/command-os-system.who ]]; check "holder note removed" $? 1
touch "$t/db.lck"; "$l" mesa -- true 2>/dev/null; check "refused while pacman runs" $? 75; rm "$t/db.lck"
out=$("$l" kernel -- bash -c '"$0" --check pacman && echo nested' "$l"); check "a held change may run pacman" "$out" nested
"$l" mesa -- false; check "passes the command's failure on" $? 1
"$l" mesa true 2>/dev/null; check "needs --" $? 2
"$l" 2>/dev/null; check "needs arguments" $? 2

if ((${#fail[@]})); then printf 'FAIL system-lock: %s\n' "${fail[*]}"; exit 1; fi
echo "PASS system-lock: 12 checks"
