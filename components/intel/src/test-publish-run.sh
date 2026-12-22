#!/usr/bin/env bash
# Linux test for early.cpp's /run publishing step (publishRun), without booting: the step runs in
# a private user and mount namespace, chrooted into a fake initramfs with /command-run and
# /newroot. Needs g++ with C++20, unshare and chroot (util-linux, coreutils) and unprivileged
# user namespaces. Prints "TEST_PUBLISH_RUN OK n/n" or exits 1.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
CXX=${CXX:-g++}
t=$(mktemp -d "${TMPDIR:-/tmp}/publish-run.XXXXXX"); trap 'rm -rf "$t"' EXIT
pass=0 fail=0
ok(){ if eval "$2"; then pass=$((pass + 1)); else fail=$((fail + 1)); echo "FAIL: $1"; cat "$t/out" 2>/dev/null; fi; }
# Only publishRun is called; main is renamed out of the way.
cat >"$t/main.cpp" <<'EOF'
void publishRun();
int main() { publishRun(); }
EOF
"$CXX" -std=c++20 -Wall -Wextra -Werror -static -Dmain=early_main -c "$here/early.cpp" -o "$t/early.o" &&
    "$CXX" -std=c++20 -static "$t/main.cpp" "$t/early.o" -o "$t/publish" || { echo "TEST_PUBLISH_RUN FAIL build"; exit 1; }

fake(){ # fake NAME: an initramfs with a newroot and a command-run tree
    local r=$t/$1
    mkdir -p "$r/run" "$r/newroot/run" "$r/command-run/systemd/system/multi-user.target.wants" "$r/command-run/command-os/bin"
    printf '[Service]\nExecStart=/bin/true\n' >"$r/command-run/systemd/system/a.service"
    ln -s ../a.service "$r/command-run/systemd/system/multi-user.target.wants/a.service"
    printf '#!/bin/sh\n' >"$r/command-run/command-os/bin/tool"; chmod 755 "$r/command-run/command-os/bin/tool"
    cp "$t/publish" "$r/publish"
    echo "$r"
}
# inside ROOT SCRIPT: run SCRIPT (bash -c) as root of a new namespace; ROOT is chrooted into for publish
inside(){ unshare -rmf bash -c "$2" >"$t/out" 2>&1; }

r=$(fake plain)
inside "$r" "chroot '$r' /publish && test -d '$r/newroot/run/systemd/system' &&
    test \"\$(stat -c %T -f '$r/newroot/run')\" = tmpfs &&
    test \"\$(readlink '$r/newroot/run/systemd/system/multi-user.target.wants/a.service')\" = ../a.service &&
    test -x '$r/newroot/run/command-os/bin/tool' && grep -q 'COMMAND published 8 entries from /command-run to /newroot/run' '$t/out'"
ok "a tmpfs on /newroot/run gets the tree, links and modes kept" '[[ $? == 0 ]]'

r=$(fake mounted)
inside "$r" "mount -t tmpfs tmpfs '$r/newroot/run' && : >'$r/newroot/run/command-cooling.request' &&
    chroot '$r' /publish && test -e '$r/newroot/run/command-cooling.request' && test -f '$r/newroot/run/systemd/system/a.service' &&
    test \$(grep -c ' $r/newroot/run ' /proc/self/mounts) = 1"
ok "an existing /newroot/run tmpfs is used, not covered by a second one" '[[ $? == 0 ]]'

r=$(fake early)
inside "$r" "mount -t tmpfs tmpfs '$r/run' && chroot '$r' /publish && test -f '$r/run/systemd/system/a.service' &&
    ! test -e '$r/newroot/run/systemd' && grep -q 'to /run' '$t/out'"
ok "an initramfs /run tmpfs (moved over later) gets the tree" '[[ $? == 0 ]]'

r=$(fake none); rm -rf "$r/command-run"
inside "$r" "chroot '$r' /publish && test -z \"\$(ls -A '$r/newroot/run')\" && ! grep -q tmpfs <(grep ' $r/newroot/run ' /proc/self/mounts)"
ok "without /command-run nothing is mounted or copied" '[[ $? == 0 ]]'

echo "TEST_PUBLISH_RUN $([[ $fail == 0 ]] && echo OK || echo FAIL) $pass/$((pass + fail))"
((fail == 0))
