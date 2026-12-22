#!/usr/bin/env bash
# One project open from KDE Plasma and from Omarchy, across the real desktop switch,
# with nothing lost. Run as the desktop user (steamos on the Pi 5, deck on the MacBookPro11,1,
# from the machine settings) while KDE is on screen.
#   tests/same-project.sh            run in the foreground
#   tests/same-project.sh --detach   keep running if SSH drops; prints the log path
# Prints one line: PASS|FAIL same-project: <check>=<ok|fail|warn> (reason); ...
# See tests/JOURNEY.md.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
. "$here/lib/journey.sh"
detach_if_asked "$here/same-project.sh" "$@"
[[ $J_LOG != /dev/null ]] || J_LOG=$(mktemp /tmp/same-project-log-XXXXXX)

started_on=none proj= scratch= nano_pid= lock_pid= watch_pid= tmux_sock=

tmuxc() { step 10 tmux -S "$tmux_sock" -f /dev/null "$@"; }
pane() { tmuxc capture-pane -p -t journey 2>/dev/null; }
pane_has() { pane | grep -qF -- "$1"; }

finish() {
    local rc=$?
    trap - EXIT
    # Our own helper processes only, by the PIDs we started.
    [[ -n $watch_pid ]] && kill "$watch_pid" 2>/dev/null
    [[ -n $lock_pid ]] && kill "$lock_pid" 2>/dev/null
    [[ -n $tmux_sock && -S $tmux_sock ]] && tmuxc kill-server 2>/dev/null
    if [[ $started_on == kde && $(desktop_now) != kde ]]; then
        if switch_desktop kde; then check restored-kde ok "returned to KDE after an early stop"
        else check restored-kde fail "KDE Plasma did not come back; run: systemctl start command-desktop-switch@kde.service"; fi
    fi
    # Only the folder this run made: exact pattern, ours, a real directory.
    if [[ -n $proj && $proj =~ ^$HOME/Documents/claude-journey-[a-z0-9]{8}$ && -d $proj && ! -L $proj && -O $proj ]]; then
        rm -rf -- "$proj"
    fi
    if [[ -n $scratch && $scratch =~ ^/tmp/claude-journey-[A-Za-z0-9]{6}$ && -d $scratch && ! -L $scratch && -O $scratch ]]; then
        rm -rf -- "$scratch"
    fi
    if [[ -n $proj ]]; then
        [[ ! -e $proj ]] && check cleanup ok "project folder removed" || check cleanup fail "left $proj"
    fi
    verdict same-project
    exit $(( rc || J_FAILED ))
}
trap finish EXIT
trap 'exit 130' INT TERM

# --- Preconditions: change nothing until all hold. ---------------------------------
host_ok || { check host fail "run on $J_MACHINE ($J_ARCH) as $J_USER"; exit 1; }
need=(systemctl timeout flock inotifywait tmux nano python3 sha256sum stat "$J_OMARCHY_SESSION" "$J_SEAT_CTL")
for tool in "${need[@]}"; do
    command -v "$tool" >/dev/null || { check tools fail "missing $tool"; exit 1; }
done
started_on=$(desktop_now)
[[ $started_on == kde ]] || { check start-kde fail "start with KDE Plasma on screen (now: $started_on)"; started_on=none; exit 1; }
kde_ready || { check start-kde fail "KDE console is up but its socket or plasmashell is missing"; exit 1; }
guard_busy || { check idle fail "another test or switch is running"; exit 1; }
guard_kde_windows || { check kde-apps fail "open KDE apps would close; set JOURNEY_ACCEPT_KDE_CLOSE=1 to accept"; exit 1; }
[[ -d $HOME/Documents && ! -L $HOME/Documents ]] || { check documents fail "no real ~/Documents"; exit 1; }
check start-kde ok "KDE Plasma on screen, nothing else running"

# --- KDE side: a project with one saved and one unsaved edit. --------------------------
umask 077
tok=$(rand_token 8)
proj=$HOME/Documents/claude-journey-$tok
mkdir -m 700 -- "$proj" || { proj=; check project fail "cannot create the folder"; exit 1; }
scratch=$(mktemp -d /tmp/claude-journey-XXXXXX)
tmux_sock=$scratch/tmux.sock
say "project $proj, scratch $scratch"
printf 'kde-saved-%s\n' "$tok" >"$proj/notes.txt"
printf 'draft-v1\n' >"$proj/draft.txt"
sync -f "$proj/notes.txt"
inode_before=$(stat -c %i "$proj/notes.txt")
dir_id=$(stat -c %d:%i "$proj")

# The file watcher runs on the host for the whole journey.
stdbuf -oL inotifywait -m -e modify,close_write,create,moved_to --format '%e %f' "$proj" \
    >"$scratch/inotify.log" 2>"$scratch/inotify.err" &
watch_pid=$!
wait_for 10 "inotify watches" grep -q 'Watches established' "$scratch/inotify.err" \
    || { check watcher fail "inotifywait did not start"; exit 1; }

# The unsaved edit: GNU nano in a private tmux, typed but not saved.
pending="unsaved-kde-$tok"
TERM=xterm-256color HOME=$scratch tmux -S "$tmux_sock" -f /dev/null new-session -d -s journey -x 100 -y 30 \
    -c "$proj" -- /usr/bin/nano --ignorercfile --restricted draft.txt \
    || { check unsaved-held fail "could not start nano in tmux"; exit 1; }
wait_for 10 "nano shows the draft" pane_has draft-v1 || { check unsaved-held fail "nano never showed the file"; exit 1; }
nano_pid=$(tmuxc list-panes -t journey -F '#{pane_pid}')
tmuxc send-keys -t journey -l "$pending" && tmuxc send-keys -t journey Enter
wait_for 10 "pending text on screen" pane_has "$pending" || { check unsaved-held fail "typed text never appeared"; exit 1; }
[[ $(cat "$proj/draft.txt") == draft-v1 ]] || { check unsaved-held fail "the draft reached the disk early"; exit 1; }

# A second holder: an exclusive lock the Omarchy side must see.
# One process holds it: the subshell takes the lock on fd 9, then becomes sleep.
( exec 9>"$proj/notes.lock"; flock -x 9 && exec sleep 900 ) &
lock_pid=$!
wait_for 5 "lock taken" bash -c '! flock -n "$1" true' _ "$proj/notes.lock" || { check lock-holder fail "lock not taken"; exit 1; }
check kde-side ok "saved notes.txt, unsaved draft in nano pid $nano_pid, lock held"

# --- The real switch to Omarchy. ------------------------------------------------------
switch_desktop omarchy || { check switch-omarchy fail "Omarchy did not come up within 60 s"; exit 1; }
check switch-omarchy ok "command-desktop-switch@omarchy; Omarchy display ready"

# --- Inside the Omarchy capsule (same binds as the running desktop). ------------------
inner='set -u
p=$1 tok=$2 dir=$3 home=$4
[[ -d /usr/share/omarchy && $HOME == "$home" ]] && echo capsule=1
echo dir=$(stat -c %d:%i "$p")
echo owner=$(stat -c %u:%g:%a "$p/notes.txt")
grep -qx "kde-saved-$tok" "$p/notes.txt" && echo read=1
echo draft=$(cat "$p/draft.txt")
flock -n -x "$p/notes.lock" true; echo lock_rc=$?
printf "omarchy-edit-%s\n" "$tok" >>"$p/notes.txt" && echo edit=1
printf "from-omarchy-%s\n" "$tok" >"$p/omarchy-new.txt" && echo new_owner=$(stat -c %u:%g:%a "$p/omarchy-new.txt")
echo sha=$(sha256sum <"$p/notes.txt" | cut -c1-64)'
out=$(step 60 env -i HOME="$HOME" USER="$USER" LOGNAME="$USER" PATH="$J_BIN:/usr/bin" \
        XDG_RUNTIME_DIR="$J_USER_RUNTIME" "$J_OMARCHY_SESSION" --run /bin/bash -c "$inner" _ "$proj" "$tok" "$dir_id" "$J_HOME" 2>>"$J_LOG")
say "capsule said: $(tr '\n' ' ' <<<"$out")"
get() { sed -n "s/^$1=//p" <<<"$out"; }
[[ $(get capsule) == 1 ]] && check capsule ok "command-omarchy-session --run" || check capsule fail "not inside the Omarchy root"
[[ $(get dir) == "$dir_id" ]] && check same-folder ok "dev:inode $dir_id" || check same-folder fail "capsule sees $(get dir), host $dir_id"
[[ $(get owner) == "$(id -u):$(id -g):600" ]] && check capsule-owner ok "$(get owner)" || check capsule-owner fail "capsule sees $(get owner)"
[[ $(get read) == 1 ]] && check capsule-read ok || check capsule-read fail "KDE's saved line not visible"
[[ $(get draft) == draft-v1 ]] && check unsaved-private ok "Omarchy sees only the saved draft" || check unsaved-private fail "draft on disk: $(get draft)"
[[ $(get lock_rc) == 1 ]] && check lock-shared ok "KDE's lock honoured in Omarchy" || check lock-shared fail "flock -n returned $(get lock_rc)"
[[ $(get edit) == 1 ]] && check capsule-edit ok || check capsule-edit fail "append failed"
[[ $(get new_owner) == "$(id -u):$(id -g):"* ]] && check capsule-create ok "new file $(get new_owner)" || check capsule-create fail "new file $(get new_owner)"

# The live Hyprland's own namespaces, if nsenter may join them (informational).
if cpid=$(omarchy_compositor_pid 2>/dev/null) && [[ $cpid =~ ^[0-9]+$ ]]; then
    if live=$(step 15 nsenter -t "$cpid" -U -m -r --preserve-credentials -- /bin/cat "$proj/notes.txt" 2>&1) \
            && grep -qx "omarchy-edit-$tok" <<<"$live"; then
        check live-capsule ok "Hyprland pid $cpid sees the edit"
    else
        check live-capsule warn "could not read through Hyprland pid $cpid: $(head -c 80 <<<"$live")"
    fi
else
    check live-capsule warn "no compositor pid from command-os-session status"
fi

# --- Host-side watcher and ownership, still on Omarchy. -------------------------------
if wait_for 10 "inotify saw the edit" grep -qE '(MODIFY|CLOSE_WRITE).* notes\.txt$' "$scratch/inotify.log" &&
   grep -qE '^CREATE omarchy-new\.txt$' "$scratch/inotify.log"; then
    check watcher ok "host inotify saw MODIFY notes.txt and CREATE omarchy-new.txt"
else
    check watcher fail "inotify log: $(tr '\n' ' ' <"$scratch/inotify.log" | head -c 120)"
fi
host_owner=$(stat -c %u:%g:%a "$proj/notes.txt")
[[ $host_owner == "$(id -u):$(id -g):600" && $(stat -c %i "$proj/notes.txt") == "$inode_before" ]] \
    && check host-owner ok "$host_owner, same inode" || check host-owner fail "$host_owner inode $(stat -c %i "$proj/notes.txt") (was $inode_before)"
host_sha=$(sha256sum <"$proj/notes.txt" | cut -c1-64)
[[ $host_sha == "$(get sha)" ]] && check same-bytes ok || check same-bytes fail "host $host_sha capsule $(get sha)"

# --- Back to KDE and verify what KDE kept. --------------------------------------------
switch_desktop kde && check switch-kde ok "command-desktop-switch@kde; Plasma ready" \
    || { check switch-kde fail "KDE Plasma did not come back within 60 s"; exit 1; }
if kill -0 "$nano_pid" 2>/dev/null && [[ $(tmuxc list-panes -t journey -F '#{pane_pid}') == "$nano_pid" ]] && pane_has "$pending"; then
    check unsaved-held ok "same nano pid $nano_pid still shows the unsaved line"
else
    check unsaved-held fail "nano $nano_pid gone or the unsaved line is missing"
fi
kill -0 "$lock_pid" 2>/dev/null && ! flock -n "$proj/notes.lock" true \
    && check lock-holder ok "lock still held" || check lock-holder fail "lock lost"
expected=$(printf 'kde-saved-%s\nomarchy-edit-%s' "$tok" "$tok")
[[ $(cat "$proj/notes.txt") == "$expected" ]] && check kde-sees-edit ok "notes.txt has both edits" \
    || check kde-sees-edit fail "notes.txt: $(tr '\n' '|' <"$proj/notes.txt")"

# Save the held draft now; it must land exactly.
tmuxc send-keys -t journey C-s
if wait_for 10 "draft saved" bash -c '[[ $(cat "$1") == "$2" ]]' _ "$proj/draft.txt" "$(printf '%s\ndraft-v1' "$pending")"; then
    tmuxc send-keys -t journey C-x
    wait_for 10 "nano exited" bash -c '! kill -0 "$1"' _ "$nano_pid" \
        && check draft-saved ok "the held edit saved exactly" || check draft-saved fail "nano did not exit"
else
    check draft-saved fail "draft.txt: $(tr '\n' '|' <"$proj/draft.txt")"
fi
exit "$J_FAILED"
