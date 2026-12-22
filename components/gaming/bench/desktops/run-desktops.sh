#!/bin/bash
# Speed comparison of the Command OS desktop setups on the Raspberry Pi 5. See README.md.
#   run-desktops.sh --check        read-only: what would run, what is skipped and why
#   run-desktops.sh [--wait-idle]  the whole comparison, then the starting desktop again
# Same benchmark, frames and settings in every setup. Waits for < COOL_C before each,
# stops a game at HOT_C, signals only the process groups it started itself.
set -uo pipefail
here=$(cd "$(dirname "$0")" && pwd)
# Machine settings (../../machines, or machines/ beside this script when copied): COMMAND_MACHINE
# pi5|macbookpro11, else detected. Without them the Pi's values below and further down apply.
for mdir in "$here/machines" "$here/../../machines"; do [[ -f $mdir/machine.sh ]] && break; done
if [[ -f $mdir/machine.sh ]]; then . "$mdir/machine.sh" || exit 2
elif [[ ${COMMAND_MACHINE:-pi5} != pi5 ]]; then echo "no machine settings beside $0 for $COMMAND_MACHINE" >&2; exit 2; fi

SRC=${SRC:-/run/command-carrier/home/john/command-build/src}
GODOT=${GODOT:-$HOME/claude-pi/bin/godot-clock3}
# --rendering-driver: OpenGL ES, the path every Pi result so far used. With the expat-2.7.4 build
# (R-0665) GLX works and Godot would take desktop GL 4.0, which still fails there (framebuffers
# incomplete, then a crash); opengl3 measures that path once the driver fixes it.
RENDER_DRIVER=${RENDER_DRIVER:-opengl3_es}
THREAD=${THREAD:-separate}               # --render-thread; "safe" avoids the rare heap corruption under review
QUALITY=${QUALITY:-pi4}                  # GODOT_COMMAND_QUALITY, as the zoom runs (cos-zoom.sh); an asked level is never lowered
DIST=${DIST:-6000}                       # --distance, one fixed camera distance from the zoom table
PI_ADD=${PI_ADD:-pi_add.gd} PI_DO=${PI_DO:-nosel}   # the zoom runs' add-on script and its mode
GRAPHICS=${GRAPHICS:-system}             # system: the system Mesa, as cos-ab.sh; or a command-os-graphics --driver value, or "default"
BATTLE=${BATTLE:-60} WARMUP=${WARMUP:-120} FRAMES=${FRAMES:-300} SIZE=${SIZE:-1920x1080} REFRESH=${REFRESH:-60}
GAME_TIMEOUT=${GAME_TIMEOUT:-300}
COOL_C=${COOL_C:-60} HOT_C=${HOT_C:-80} COOL_MAX_S=${COOL_MAX_S:-900}
IDLE_S=${IDLE_S:-30} SETTLE_S=${SETTLE_S:-15} SHOT_DELAY_S=${SHOT_DELAY_S:-1}
RETRY=${RETRY:-1}                        # one more attempt when a game ends without its result line
ROUNDS=${ROUNDS:-1}                      # 2: a second round in reverse order
GAMESCOPE=${GAMESCOPE:-$HOME/.local/share/command-gaming-mode/gamescope}
# Nested Gamescope: the installed 0001 build crashes (SIGSEGV in CWaylandPlane::Present) on the first
# directly presented frame of a 1920x1080 client; composing every frame avoids that path.
NESTED_FLAGS=${NESTED_FLAGS:---force-composition}
PLAY=${PLAY:-"/usr/local/bin/command-play"}  # Gaming Mode: the game alone in Gamescope on tty2, KDE kept on tty1
PLAY_SIZE=${PLAY_SIZE:-$SIZE}            # COMMAND_GAMING_SIZE for that Gamescope (its default is 1280x720)
# COMMAND_OS_GRAPHICS for Gaming Mode's Gamescope. The provider it uses by default
# (/opt/command-os/graphics/current) cannot load its GBM on this Pi (libgallium needs
# XML_GetCurrentByteIndex64, expat 2.7.4 lacks it); Gamescope --backend drm then aborts on the first
# client buffer (rendervulkan.cpp:3165 modifiers.size() > 0). /usr/bin/env runs it on the system Mesa,
# as the game itself runs. "default" keeps the shipped provider.
PLAY_GRAPHICS=${PLAY_GRAPHICS:-/usr/bin/env}
RETURN_AFTER_S=${RETURN_AFTER_S:-600}    # root fallback that puts KDE back if this script dies off KDE
SETUPS=${SETUPS:-"kde kde-gamescope kde-work omarchy gaming-mode"}
OUT=${OUT:-$HOME/claude-pi/logs/desktops-$(date +%Y%m%d-%H%M%S)}
LOCK=/tmp/claude-cos-ab.lock             # shared with cos-ab.sh: one benchmark at a time
GPU_LOCK=${GPU_LOCK:-$HOME/claude-gpu.lock}   # shared with the conformance batches (pi-batch.sh): one GPU job at a time
GPU_WAIT_S=${GPU_WAIT_S:-600}

KDE=command-kde-console.service INNER=command-kde-inner.service INNER_PATH=command-kde-inner.path
OMARCHY=command-omarchy-console.service
OM_X=/run/user/1000/command-omarchy/X11-unix
RET=claude-desktops-return PLAY_UNIT=command-gaming@play.service
W_=${SIZE%x*} H_=${SIZE#*x}

mode=run wait_idle=0
case ${1:-} in
--check) mode=check ;;
--wait-idle) wait_idle=${2:-14400} ;;
'') ;;
*) sed -n 2,6p "$0" >&2; exit 2 ;;
esac

# Machine-specific names and paths (machines/*.env); each default is the Pi's
KDE=${KDE_UNIT:-$KDE} OMARCHY=${OMARCHY_UNIT:-$OMARCHY} INNER=${WORK_UNIT:-$INNER} INNER_PATH=${WORK_PATH_UNIT:-$INNER_PATH}
UNIT_DIR=${UNIT_DIR:-"/etc/systemd/system/"}; UNIT_DIR=${UNIT_DIR%/}
SWITCH_DESKTOP=${SWITCH_DESKTOP:-"/usr/local/lib/command-os/switch-desktop"}
GRAPHICS_TOOL=${GRAPHICS_TOOL:-"/usr/local/bin/command-os-graphics"}
TRIAL_FLAG=${TRIAL_FLAG-"/run/command-trial-confirmed"}   # empty: no trial boot on this machine
KWIN_OUTPUT=${KWIN_OUTPUT:-${KDE_CONFIG:-"/home/steamos/.config/command-kde"}/kwinoutputconfig.json}
export TEMP_SOURCE=${TEMP_SOURCE:-thermal:thermal_zone0}  # desk.py reads it too
temp_file(){ # TEMP_SOURCE: thermal:ZONE, hwmon:NAME[:INPUT] or a file path, in millidegrees
    local k n i h; IFS=: read -r k n i <<< "$TEMP_SOURCE"
    case $k in
    thermal) echo "/sys/class/thermal/$n/temp" ;;
    hwmon) for h in /sys/class/hwmon/hwmon*; do [[ $(cat "$h/name" 2>/dev/null) == "$n" ]] && { echo "$h/${i:-temp1_input}"; return; }; done
           echo "/sys/class/hwmon/no-$n" ;;
    *) echo "$TEMP_SOURCE" ;;
    esac
}
[[ $mode == check || -r $(temp_file) ]] || { echo "DESKTOPS_VERDICT HOLD no temperature at $TEMP_SOURCE ($(temp_file))" >&2; exit 1; }
if [[ $mode == run && -n ${FAN_MAX:-} && -z ${COMMAND_FAN_HELD:-} ]]; then   # the whole run at full fan
    [[ -x $FAN_MAX ]] || { echo "DESKTOPS_VERDICT HOLD the fan tool $FAN_MAX is missing" >&2; exit 1; }
    COMMAND_FAN_HELD=1 exec "$FAN_MAX" -- "$BASH" "$0" "$@"
fi

say(){ printf '%s %s\n' "$(date +%T)" "$*" | tee -a "$OUT/run.log" >&2; }
sc(){ sudo -n systemctl "$@"; }
vt(){ sudo -n fgconsole 2>/dev/null || echo NA; }   # the VT on the screen; KDE is tty1
active(){ systemctl is-active --quiet "$1"; }
temp_c(){ echo $(( $(cat "$(temp_file)") / 1000 )); }
mainpid(){ systemctl show -p MainPID --value "$1" 2>/dev/null || echo 0; }
sha(){ sha256sum "$1" 2>/dev/null | cut -c1-64 || echo missing; }
until_ok(){ local n=$1; shift; for ((i = 0; i < n; i++)); do "$@" && return 0; sleep 1; done; return 1; }

# Foreign work that would spoil the numbers or that this script must not disturb.
busy(){
    pgrep -a -f -- 'kwin_wayland --virtual|claude-combined|split-tonight|cos-ab\.sh|cos-zoom' 2>/dev/null
    # running conformance programs by their own name (a queued "flock ... glcts" waiter is not work)
    pgrep -a -x 'glcts|deqp-vk|deqp-gles[0-9]*|deqp-egl|test_[a-z_]+' 2>/dev/null
    pgrep -a '^godot' 2>/dev/null; pgrep -a '^gamescope' 2>/dev/null; pgrep -a -x steam 2>/dev/null
    true
}

# Which setups can run here, and why the others cannot. Read-only.
declare -A why
plan(){
    why=()
    [[ -x $GODOT ]] || { for s in $SETUPS; do why[$s]="game binary $GODOT missing"; done; return; }
    [[ -f $SRC/godot/sim_native/pi_bench4.gd ]] || { for s in $SETUPS; do why[$s]="pi_bench4.gd missing under $SRC"; done; return; }
    [[ -x $GAMESCOPE ]] || why[kde-gamescope]="nested Gamescope $GAMESCOPE missing"
    [[ -x $GRAPHICS_TOOL ]] || why[kde-gamescope]="$GRAPHICS_TOOL missing"
    [[ -f $UNIT_DIR/$INNER ]] || why[kde-work]="$INNER not installed"
    [[ -x $SWITCH_DESKTOP && -f $UNIT_DIR/command-desktop-switch@.service ]] ||
        why[omarchy]="no desktop switch installed, so no safe route back to KDE"
    [[ -f $UNIT_DIR/$OMARCHY ]] || why[omarchy]="$OMARCHY not installed"
    if [[ ! -x $PLAY ]]; then why[gaming-mode]="$PLAY missing"
    elif [[ ! -f $UNIT_DIR/command-gaming@.service || ! -x ${COMMAND_LIB:-"/usr/local/lib/command-os"}/command-gaming-session ]]; then
        why[gaming-mode]="Gaming Mode (command-gaming@.service, command-gaming-session) not installed"
    elif [[ ! -x $SWITCH_DESKTOP ]]; then why[gaming-mode]="no desktop switch installed, so no safe route back to KDE"
    elif [[ ! -x $GAMESCOPE ]]; then why[gaming-mode]="Gamescope $GAMESCOPE missing"
    fi
}

check(){
    local bad=0
    echo "start: kde=$(systemctl is-active $KDE) omarchy=$(systemctl is-active $OMARCHY) work=$(systemctl is-active $INNER) work_path=$(systemctl is-active $INNER_PATH)"
    echo "tty=$(vt)  gaming mode: $PLAY ($( [[ -x $PLAY ]] && echo present || echo MISSING)) $(systemctl is-active $PLAY_UNIT)"
    echo "trial boot confirmed: $([[ -z $TRIAL_FLAG || -e $TRIAL_FLAG ]] && echo yes || echo NO)  return timer: $(systemctl is-active command-trial-return.timer)"
    echo "temp=$(temp_c)C  $(grep -E '^Cma(Total|Free)' /proc/meminfo | tr -s ' \n' '  ')"
    echo "sudo: $(sudo -n true 2>/dev/null && echo ok || echo NO)  game=$GODOT ($( [[ -x $GODOT ]] && echo present || echo MISSING))"
    echo "machine=${COMMAND_MACHINE:-unknown} user=$(id -un) units=$UNIT_DIR switch=$SWITCH_DESKTOP temp=$TEMP_SOURCE ($(temp_file)) fan=${FAN_MAX:-none} trial=${TRIAL_FLAG:-none} gpu=${DRM_CARD:-NA} ${CONNECTOR:-NA} ${PANEL_SIZE:-NA}"
    echo "gamescope: $GAMESCOPE sha=$(sha "$GAMESCOPE")  system /usr/bin/gamescope $(pacman -Q gamescope 2>/dev/null)"
    local b; b=$(busy); [[ -z $b ]] && echo "busy: none" || { echo "busy:"; echo "$b" | sed 's/^/  /'; bad=1; }
    plan
    for s in $SETUPS; do
        if [[ -n ${why[$s]:-} ]]; then echo "setup $s: SKIP (${why[$s]})"; else echo "setup $s: run"; fi
    done
    sudo -n true 2>/dev/null || bad=1
    [[ -z $TRIAL_FLAG || -e $TRIAL_FLAG ]] || bad=1
    active $KDE || active $OMARCHY || bad=1
    [[ -x $GODOT ]] || bad=1
    return $bad
}

if [[ $mode == check ]]; then OUT=/dev/null; check; exit; fi

mkdir -p "$OUT" "$HOME/claude-pi/logs"; OUT=$(cd "$OUT" && pwd)
exec 9>"$LOCK"
# Hold the GPU lock for the whole comparison, so queued conformance jobs wait for it. Taken first:
# the job holding it now is exactly what the busy check below would refuse.
exec 8>"$GPU_LOCK"
flock -w "$GPU_WAIT_S" 8 || { say "DESKTOPS_VERDICT HOLD $GPU_LOCK stayed held for ${GPU_WAIT_S}s by other GPU work"; exit 1; }
if (( wait_idle )); then
    end=$((SECONDS + wait_idle))
    until flock -n 9 && [[ -z $(busy) ]]; do
        (( SECONDS < end )) || { say "DESKTOPS_VERDICT HOLD the Pi stayed busy for ${wait_idle}s"; exit 1; }
        sleep 60
    done
else
    flock -n 9 || { say "DESKTOPS_VERDICT HOLD another benchmark holds $LOCK"; exit 1; }
    b=$(busy); [[ -z $b ]] || { say "DESKTOPS_VERDICT HOLD the Pi is busy: $(echo $b)"; exit 1; }
fi
sudo -n true || { say "DESKTOPS_VERDICT HOLD sudo without a password is needed for the session units"; exit 1; }
[[ -z $TRIAL_FLAG || -e $TRIAL_FLAG ]] || { say "DESKTOPS_VERDICT HOLD this boot is not confirmed; the trial timer could reboot mid-run"; exit 1; }

# ---- starting state; everything below returns to it -----------------------------------------
st_kde=$(systemctl is-active $KDE) st_om=$(systemctl is-active $OMARCHY)
st_inner=$(systemctl is-active $INNER) st_path=$(systemctl is-active $INNER_PATH) st_vt=$(vt)
[[ $st_kde == active || $st_om == active ]] || { say "DESKTOPS_VERDICT HOLD neither KDE nor Omarchy is on the screen"; exit 1; }
[[ $st_vt == 1 ]] || { say "DESKTOPS_VERDICT HOLD tty$st_vt is on the screen, not the desktop on tty1"; exit 1; }
say "start kde=$st_kde omarchy=$st_om work=$st_inner work_path=$st_path tty=$st_vt out=$OUT"

render_label=gl_compatibility; [[ $RENDER_DRIVER == auto ]] && render_label=godot-default
TH=$OUT/home; mkdir -p "$TH"            # throwaway HOME for the game
cat > "$OUT/freeze.txt" <<EOF
boot=$(cat /proc/sys/kernel/random/boot_id)
kernel=$(uname -r)
cmdline=$(cat /proc/cmdline)
cma_total_kB=$(awk '/^CmaTotal:/{print $2}' /proc/meminfo)
governor=$(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor 2>/dev/null)
machine=${COMMAND_MACHINE:-unknown} user=$(id -un) gpu=${DRM_CARD:-NA} connector=${CONNECTOR:-NA} panel=${PANEL_SIZE:-NA} temp=$TEMP_SOURCE fan=${FAN_MAX:-none} kwin_output_config=$KWIN_OUTPUT $(sha "$KWIN_OUTPUT")
game=$GODOT $(sha "$GODOT")
script=pi_bench4.gd $(sha "$SRC/godot/sim_native/pi_bench4.gd")
project=$SRC
graphics=$GRAPHICS system_mesa=$(pacman -Q mesa 2>/dev/null | tr ' ' '-') command_provider=$("$GRAPHICS_TOOL" --show 2>/dev/null)
gamescope=$GAMESCOPE $(sha "$GAMESCOPE")
kwin_output=$(sha "$KWIN_OUTPUT")
settings=thread=$THREAD quality=$QUALITY distance=$DIST pi_add=$PI_ADD pi_do=$PI_DO battle=$BATTLE warmup=$WARMUP frames=$FRAMES size=$SIZE refresh=$REFRESH display_driver=x11 audio_driver=Dummy rendering=${render_label} render_driver=$RENDER_DRIVER game_env=${GAME_ENV:-none} timeout=$GAME_TIMEOUT nested=$NESTED_FLAGS play_size=$PLAY_SIZE play_graphics=$PLAY_GRAPHICS
controls=none (scripted battle; no input during the run)
EOF
freeze_sum=$(grep -E '^(game|script|graphics|gamescope|settings)=' "$OUT/freeze.txt" | sha256sum | cut -c1-64)

# The game command, identical in every setup. Graphics variables a compositor wrapper may have
# exported are removed so the game always gets the same driver. Audio is the dummy driver in every
# setup: with no session manager running, an ALSA open through PipeWire blocks forever (Omarchy's
# XDG_RUNTIME_DIR and Gaming Mode's PIPEWIRE_RUNTIME_DIR reach PipeWire; KDE's did not and fell back).
GAME=(env -u WAYLAND_DISPLAY -u LD_LIBRARY_PATH -u LIBGL_DRIVERS_PATH -u GBM_BACKENDS_PATH
      -u __EGL_VENDOR_LIBRARY_FILENAMES -u __GLX_VENDOR_LIBRARY_NAME -u VK_DRIVER_FILES -u VK_ICD_FILENAMES -u V3D_DEBUG
      HOME="$TH" GODOT_BAR_QUALITY="$QUALITY" GODOT_COMMAND_QUALITY="$QUALITY" COMMAND_GL_SAY=1 COMMAND_WEAK_LOOK_SAY=1
      ${PI_ADD:+PI_ADD="$PI_ADD"} ${PI_DO:+PI_DO="$PI_DO"}
      timeout --foreground "$GAME_TIMEOUT")
case $GRAPHICS in
system) ;;
default) GAME+=("$GRAPHICS_TOOL" --) ;;
*) GAME+=("$GRAPHICS_TOOL" --driver "$GRAPHICS" --) ;;
esac
# GAME_ENV="K=V ..." reaches the game only (after the graphics wrapper, so it can point the game at a
# private Mesa prefix or Vulkan ICD); Gamescope and the compositors keep the system driver.
read -ra game_env <<<"${GAME_ENV:-}"
for kv in "${game_env[@]}"; do [[ $kv =~ ^[A-Za-z_][A-Za-z0-9_]*= ]] || { echo "GAME_ENV entry is not K=V: $kv" >&2; exit 2; }; done
((${#game_env[@]})) && GAME+=(env "${game_env[@]}")
# RENDER_DRIVER=auto leaves the renderer to Godot's own project settings.
render=(--rendering-method gl_compatibility --rendering-driver "$RENDER_DRIVER")
[[ $RENDER_DRIVER == auto ]] && render=()
GAME+=("$GODOT" --display-driver x11 --audio-driver Dummy "${render[@]}" --render-thread "$THREAD"
       --resolution "$SIZE" --path godot --script res://sim_native/pi_bench4.gd -- --client deck --battle "$BATTLE"
       ${DIST:+--distance "$DIST"} --warmup "$WARMUP" --frames "$FRAMES" --size "$SIZE")

# ---- desktop moves ---------------------------------------------------------------------------
kde_up(){ active $KDE && [[ -S /run/command-kde/kde02 ]] && pgrep -x plasmashell >/dev/null; }
om_up(){ active $OMARCHY && pgrep -x Hyprland >/dev/null && compgen -G "$OM_X/X[0-9]*" >/dev/null; }
to_kde(){
    kde_up && return 0
    sc start command-desktop-switch@kde.service; until_ok 90 kde_up || return 1; sleep "$SETTLE_S"
}
to_omarchy(){
    om_up && return 0
    sc start command-desktop-switch@omarchy.service; until_ok 90 om_up || return 1; sleep "$SETTLE_S"
}
# Omarchy's Xwayland can come up with the monitor's preferred mode (2560x1440 on this Pi's PA278QV)
# while Hyprland drives the configured 1920x1080; a fullscreen X game then renders at 2560x1440.
om_hypr(){ # the console's Hyprland, its instance and its X display -> "pid sig :N"
    local hp="" c sig x
    for c in $(pgrep -x Hyprland); do descendant_of "$c" "$(mainpid $OMARCHY)" && { hp=$c; break; }; done
    [[ -n $hp ]] || return 1
    sig=$(from_env "$(pgrep -P "$hp" | head -1)" HYPRLAND_INSTANCE_SIGNATURE)
    [[ -n $sig ]] || sig=$(ls -t /run/user/1000/hypr 2>/dev/null | head -1)
    x=$(cd "$OM_X" && ls -t -d X[0-9]* | grep -v _ | head -1)
    echo "$hp $sig :${x#X}"
}
om_in(){ # run in that Hyprland's mount namespace as this user
    local h; h=($(om_hypr)) || return 1
    sudo -n nsenter -t "${h[0]}" -m -- setpriv --reuid="$(id -u)" --regid="$(id -g)" --init-groups \
        env XDG_RUNTIME_DIR=/run/user/$(id -u) HYPRLAND_INSTANCE_SIGNATURE="${h[1]}" DISPLAY="${h[2]}" "$@"
}
x_screen(){ om_in xrandr 2>/dev/null | sed -nE 's/^Screen 0:.* current ([0-9]+) x ([0-9]+),.*/\1x\2/p' | head -1; }
om_size(){ # until Xwayland reports SIZE: hyprctl reload (runtime only) at most three times
    local i
    for ((i = 0; i < 3; i++)); do
        [[ $(x_screen) == "$SIZE" ]] && return 0
        om_in hyprctl reload >/dev/null 2>&1; sleep 3
    done
    [[ $(x_screen) == "$SIZE" ]]
}
work_off(){ sc stop $INNER_PATH $INNER; }
work_on(){
    sc start $INNER
    until_ok 60 inner_up || return 1; sleep "$SETTLE_S"
}
inner_up(){ local p; p=$(mainpid $INNER); (( p > 0 )) && descendant_named "$p" Hyprland; }
descendant_named(){ # pid name: is there a process called name below pid
    local root=$1 name=$2 q=("$1") p
    while ((${#q[@]})); do p=${q[0]}; q=("${q[@]:1}")
        for c in $(pgrep -P "$p"); do [[ $(cat /proc/$c/comm 2>/dev/null) == "$name" ]] && return 0; q+=("$c"); done
    done; return 1
}
arm_return(){ # if this script dies away from KDE, root puts KDE back after RETURN_AFTER_S
    sc stop $RET.timer 2>/dev/null; sc reset-failed $RET.service 2>/dev/null
    sudo -n systemd-run --quiet --unit=$RET --on-active="$RETURN_AFTER_S" --timer-property=AccuracySec=1s \
        /bin/sh -c "systemctl unset-environment COMMAND_GAMING_SIZE COMMAND_OS_GRAPHICS; exec $SWITCH_DESKTOP kde"
}
disarm_return(){ sc stop $RET.timer 2>/dev/null; sc reset-failed $RET.service 2>/dev/null; true; }
kwin_pid(){ mainpid $KDE; }
# Gaming Mode's Gamescope takes its size from the manager environment; set only for that setup.
size_on(){
    sc set-environment COMMAND_GAMING_SIZE="$PLAY_SIZE"
    [[ $PLAY_GRAPHICS == default ]] || sc set-environment COMMAND_OS_GRAPHICS="$PLAY_GRAPHICS"
}
size_off(){ sc unset-environment COMMAND_GAMING_SIZE COMMAND_OS_GRAPHICS 2>/dev/null; true; }
play_off(){ # Gaming Mode closed and tty1 (KDE) in front again
    until_ok 60 bash -c "! systemctl is-active --quiet $PLAY_UNIT" || sc start command-desktop-switch@back.service
    [[ $(vt) == 1 ]] || sc start command-desktop-switch@back.service
    until_ok 30 test "$(vt)" = 1 || sc start command-desktop-switch@kde.service
    size_off
}

restored=no restoring=0
restore(){
    (( restoring )) && return; restoring=1
    [[ -n ${launch:-} ]] && kill -0 "$launch" 2>/dev/null && kill -TERM -- "-$launch" 2>/dev/null
    if active $PLAY_UNIT || [[ $(vt) != 1 ]]; then play_off; fi
    size_off
    to_kde || say "restore: KDE did not come back"
    if [[ $st_path == active ]]; then sc start $INNER_PATH; else sc stop $INNER_PATH; fi
    if [[ $st_inner == active ]]; then work_on; else sleep 2; sc stop $INNER; fi
    [[ $st_om == active ]] && to_omarchy
    disarm_return
    local now="kde=$(systemctl is-active $KDE) omarchy=$(systemctl is-active $OMARCHY) work=$(systemctl is-active $INNER) work_path=$(systemctl is-active $INNER_PATH) tty=$(vt)"
    [[ $now == "kde=$st_kde omarchy=$st_om work=$st_inner work_path=$st_path tty=1" ]] && restored=yes
    say "restored=$restored now $now"
}
finished=0
trap 'restore; (( finished )) || say "DESKTOPS_VERDICT HOLD stopped before the end"' EXIT
trap 'exit 130' INT TERM HUP

cool(){
    local t0=$SECONDS
    while (( $(temp_c) >= COOL_C )); do (( SECONDS - t0 < COOL_MAX_S )) || return 1; sleep 5; done
}

# ---- one setup -------------------------------------------------------------------------------
roots_of(){ # desktop process trees to count, by setup
    case $1 in
    kde|kde-gamescope) mainpid $KDE ;;
    kde-work) mainpid $KDE; mainpid $INNER ;;
    omarchy) mainpid $OMARCHY ;;
    gaming-mode) mainpid $KDE ;;          # plus the Gaming Mode unit once it runs (play_roots)
    esac
}
play_roots(){ # roots file of a Gaming Mode run: KDE, then the unit's tree once it has started
    local f=$1 i p
    for ((i = 0; i < 90; i++)); do
        p=$(mainpid $PLAY_UNIT); (( p > 0 )) && { echo "$(mainpid $KDE) $p" > "$f.new"; mv "$f.new" "$f"; return; }
        kill -0 "$launch" 2>/dev/null || return; sleep 1
    done
}

launch_game(){ # setup dir -> sets launch (a process group leader this script owns)
    local s=$1 d=$2
    mkdir -p "$d/tmp" "$d/rt"; chmod 700 "$d/rt"
    cd "$SRC" || return 1
    case $s in
    kde|kde-work)
        local x auth
        x=$(from_env "$(pgrep -x plasmashell | head -1)" DISPLAY); auth=$(from_env "$(pgrep -x plasmashell | head -1)" XAUTHORITY)
        setsid env XDG_RUNTIME_DIR=/run/command-kde DISPLAY="${x:-:0}" ${auth:+XAUTHORITY="$auth"} "${GAME[@]}" > "$d/game.log" 2>&1 < /dev/null & launch=$! ;;
    kde-gamescope)
        setsid timeout --foreground $((GAME_TIMEOUT + 60)) env -u DISPLAY -u XAUTHORITY XDG_RUNTIME_DIR="$d/rt" WAYLAND_DISPLAY=/run/command-kde/kde02 \
            GAMESCOPE_SCRIPT_PATH="$(dirname "$GAMESCOPE")/scripts" V3D_DEBUG=disable_tfu \
            "$GRAPHICS_TOOL" -- bwrap --die-with-parent --dev-bind / / --bind "$d/tmp" /tmp -- \
            "$GAMESCOPE" --backend wayland -f -W "$W_" -H "$H_" -w "$W_" -h "$H_" -r "$REFRESH" $NESTED_FLAGS -- "${GAME[@]}" \
            > "$d/game.log" 2>&1 < /dev/null & launch=$! ;;
    omarchy)
        local x auth=
        x=$(cd "$OM_X" && ls -t -d X[0-9]* | head -1)   # the newest: an older session can leave its socket behind
        for p in $(pgrep -x Xwayland); do
            auth=$(tr '\0' '\n' < /proc/$p/cmdline | awk 'f{print; exit} $0=="-auth"{f=1}'); [[ -n $auth ]] && break
        done
        setsid env XDG_RUNTIME_DIR=/run/user/1000 DISPLAY=":${x#X}" ${auth:+XAUTHORITY="$auth"} \
            bwrap --die-with-parent --dev-bind / / --bind "$d/tmp" /tmp --ro-bind "$OM_X" /tmp/.X11-unix -- "${GAME[@]}" \
            > "$d/game.log" 2>&1 < /dev/null & launch=$! ;;
    gaming-mode) # command-play puts the game alone in Gamescope on tty2; KDE keeps running on tty1.
        # Gaming Mode runs the game in its own unit, whose output goes to the journal, so the game
        # writes its own log. command-play passes the command line and the environment through.
        : > "$d/game.log"
        setsid env XDG_RUNTIME_DIR=/run/user/$(id -u) "$PLAY" --fullscreen --name command-desktops-bench -- \
            bash -c 'exec "$@" >> "$0" 2>&1' "$d/game.log" "${GAME[@]}" > "$d/play.log" 2>&1 < /dev/null & launch=$! ;;
    esac
    cd - >/dev/null
}

shot(){ # picture of the game's own X window, taken during warm-up so the measured frames are untouched
    local d=$1 gp="" env_d env_a
    until_ok 240 grep -q NATIVE_BENCH_LOADED "$d/game.log" || { echo "shot=none(no-load)"; return; }
    sleep "$SHOT_DELAY_S"
    local under=("$launch"); [[ $2 == gaming-mode ]] && under+=("$(mainpid $PLAY_UNIT)")
    for p in $(pgrep '^godot'); do for u in "${under[@]}"; do descendant_of "$p" "$u" && { gp=$p; break 2; }; done; done
    [[ -n $gp ]] || { echo "shot=none(no-game)"; return; }
    env_d=$(from_env "$gp" DISPLAY); env_a=$(from_env "$gp" XAUTHORITY)
    python3 -I -c 'import time; print(time.monotonic_ns() // 10**6)' > "$d/shot.ms"
    sudo -n nsenter -t "$gp" -m -- setpriv --reuid="$(id -u)" --regid="$(id -g)" --init-groups \
        env DISPLAY="$env_d" ${env_a:+XAUTHORITY="$env_a"} sh -c \
        'w=$(xwininfo -root -tree | grep -E "\"[^\"]+\".* $2\+" | head -1 | awk "{print \$1}")
         if [ -n "$w" ]; then xwd -silent -id "$w" -out "$1"; else xwd -silent -root -out "$1"; fi' \
        sh "$d/shot.xwd" "$SIZE" 2>> "$d/shot.err"
    if [[ -s $d/shot.xwd ]] && ffmpeg -loglevel error -y -i "$d/shot.xwd" "$d/shot.png" &&
       ffmpeg -loglevel error -y -i "$d/shot.xwd" -f rawvideo -pix_fmt rgb24 "$d/shot.rgb"; then
        rm -f "$d/shot.xwd"; echo "shot=$d/shot.png"
    else echo "shot=none(xwd)"; fi
}
from_env(){ [[ -n $1 ]] && tr '\0' '\n' < "/proc/$1/environ" 2>/dev/null | sed -n "s/^$2=//p" | head -1; }
descendant_of(){ local p=$1; while (( p > 1 )); do [[ $p == "$2" ]] && return 0; p=$(awk '{print $4}' /proc/$p/stat 2>/dev/null || echo 0); done; return 1; }

enter(){ # put the screen into the setup's state
    case $1 in
    kde|kde-gamescope) to_kde && work_off ;;
    kde-work) to_kde && work_off && work_on ;;
    omarchy) work_off; arm_return && to_omarchy && { om_size || say "omarchy: Xwayland still reports $(x_screen)"; } ;;
    gaming-mode) to_kde && work_off && arm_return && size_on ;;
    esac
}
leave(){ # back to KDE after a standalone setup
    case $1 in
    omarchy) to_kde && disarm_return ;;
    gaming-mode) play_off; to_kde && [[ $(vt) == 1 ]] && disarm_return ;;
    esac
}

declare -A line
run_setup(){
    local s=$1 tag=$1${2:+-$2} d attempt rc res
    d=$OUT/$tag; mkdir -p "$d"
    if ! cool; then line[$tag]="DESKTOP $tag skipped reason=stayed-above-${COOL_C}C-for-${COOL_MAX_S}s"; return; fi
    for ((attempt = 0; attempt <= RETRY; attempt++)); do
        enter "$s" || { line[$tag]="DESKTOP $tag skipped reason=could-not-enter-the-setup"; leave "$s"; return; }
        roots_of "$s" > "$d/roots"
        say "$tag: idle ${IDLE_S}s"
        python3 -I "$here/desk.py" sample "$d/idle.tsv" "$d/roots" "$IDLE_S"
        say "$tag: game (attempt $attempt, thread=$THREAD)"
        launch=; launch_game "$s" "$d" || { line[$tag]="DESKTOP $tag skipped reason=could-not-start-the-game"; leave "$s"; return; }
        python3 -I "$here/desk.py" sample "$d/run.tsv" "$d/roots" $((GAME_TIMEOUT + 90)) "$d/game.log" "$launch" "$HOT_C" & local sp=$!
        local kw0 kw1 extra=; kw0=$(kwin_pid)
        [[ $s == gaming-mode ]] && { play_roots "$d/roots" & }
        [[ $s == omarchy ]] && { x_screen > "$d/x_screen" || true; }
        shot "$d" "$s" > "$d/shot.txt" & local hp=$!
        wait "$launch"; rc=$?
        wait "$sp"; wait "$hp" 2>/dev/null; launch=
        leave "$s"
        local win; win=$(sed -nE 's/^NATIVE_BATTLE_BENCH window=\(([0-9]+), ([0-9]+)\).*/\1x\2/p' "$d/game.log" | head -1)
        extra="window=${win:-NA}"
        [[ $s == omarchy ]] && extra+=" x_screen=$(cat "$d/x_screen" 2>/dev/null || echo NA)"
        if [[ $s == gaming-mode ]]; then
            # in Gaming Mode only if the game ran under the Gaming Mode unit, not command-play's desktop fallback
            local in=no; (( $(wc -w < "$d/roots") == 2 )) && ! grep -q 'running the game on the desktop' "$d/play.log" && in=yes
            kw1=$(kwin_pid)
            extra+=" in_gaming_mode=$in tty_after=$(vt) kwin_kept=$([[ $kw0 == "$kw1" && $kw0 != 0 ]] && echo yes || echo no) play_size=$PLAY_SIZE play_graphics=$PLAY_GRAPHICS"
        fi
        res=$(DESK_SHOT_MS=$(cat "$d/shot.ms" 2>/dev/null) python3 -I "$here/desk.py" summarise "$tag" "$d/idle.tsv" "$d/run.tsv" "$d/game.log" "$FRAMES")
        res="$res rc=$rc thread=$THREAD attempt=$attempt${extra:+ $extra} $(cat "$d/shot.txt")"
        echo "$res" > "$d/result.txt"
        [[ $res == *"median_ms=NA"* && $res != *"hot=1"* && $attempt -lt $RETRY ]] || break
        say "$tag: no result line (rc=$rc), once more"; mv "$d/game.log" "$d/game.$attempt.log"; cool || break
    done
    line[$tag]="DESKTOP $res"
}

# A machine without Work (command-kde-inner): nothing of it to stop
[[ -f $UNIT_DIR/$INNER ]] || work_off(){ :; }

# ---- the comparison --------------------------------------------------------------------------
plan
order=($SETUPS)
for ((round = 1; round <= ROUNDS; round++)); do
    (( round % 2 == 0 )) && { rev=(); for ((k = ${#order[@]} - 1; k >= 0; k--)); do rev+=("${order[k]}"); done; seq_=("${rev[@]}"); } || seq_=("${order[@]}")
    for s in "${seq_[@]}"; do
        tag=$s; (( ROUNDS > 1 )) && tag=$s-r$round
        if [[ -n ${why[$s]:-} ]]; then line[$tag]="DESKTOP $tag skipped reason=\"${why[$s]}\""; continue; fi
        run_setup "$s" "$( (( ROUNDS > 1 )) && echo r$round)"
        say "${line[$tag]}"
    done
done
restore

# ---- report ----------------------------------------------------------------------------------
ran=() skipped=() hashes=() failed=()
for ((round = 1; round <= ROUNDS; round++)); do for s in "${order[@]}"; do
    tag=$s; (( ROUNDS > 1 )) && tag=$s-r$round
    l=${line[$tag]:-"DESKTOP $tag skipped reason=not-reached"}
    echo "$l" | tee -a "$OUT/results.txt"
    if [[ $l == *skipped* ]]; then skipped+=("$tag")
    elif [[ $l == *"median_ms=NA"* || $l == *"hot=1"* || $l == *"in_gaming_mode=no"* || $l == *"tty_after="[!1]* || $l != *" window=$SIZE "* ]]; then failed+=("$tag")
    else ran+=("$tag"); hashes+=("$(sed -E 's/.* hash=([^ ]+).*/\1/' <<< "$l")"); fi
done; done
same=$(printf '%s\n' "${hashes[@]}" | sort -u | wc -l)
now_sum=$(sed -E "s|^game=.*|game=$GODOT $(sha "$GODOT")|; s|^script=.*|script=pi_bench4.gd $(sha "$SRC/godot/sim_native/pi_bench4.gd")|; s|^gamescope=.*|gamescope=$GAMESCOPE $(sha "$GAMESCOPE")|" "$OUT/freeze.txt" |
    grep -E '^(game|script|graphics|gamescope|settings)=' | sha256sum | cut -c1-64)
by=$(for t in "${ran[@]}"; do grep -h -oE "setup=[^ ]+ median_ms=[^ ]+" "$OUT/$t/result.txt" | sed -E 's/setup=([^ ]+) median_ms=(.*)/\2 \1/'; done | sort -n | awk '{printf "%s%s(%s)", (NR > 1 ? "<" : ""), $2, $1}')
verdict=OK
(( ${#failed[@]} )) && verdict=HOLD
(( same <= 1 )) || verdict=HOLD
[[ $restored == yes && $now_sum == "$freeze_sum" ]] || verdict=HOLD
(( ${#ran[@]} )) || verdict=HOLD
echo "DESKTOPS_VERDICT $verdict ran=$(IFS=,; echo "${ran[*]:-none}") failed=$(IFS=,; echo "${failed[*]:-none}") skipped=$(IFS=,; echo "${skipped[*]:-none}") same_battle_hash=$([[ $same -le 1 ]] && echo yes || echo NO) frozen=$([[ $now_sum == "$freeze_sum" ]] && echo yes || echo NO) restored=$restored thread=$THREAD by_median=${by:-none} out=$OUT" | tee -a "$OUT/results.txt"
finished=1
[[ $verdict == OK ]]
