# Speed comparison of the desktop setups on the Pi 5

`run-desktops.sh` runs Command's native battle benchmark under each Command OS desktop setup on the
Raspberry Pi 5. It uses the same game binary, benchmark script, frames and settings each time. It
then puts the starting desktop back. It prints one `DESKTOP` line per setup and a final
`DESKTOPS_VERDICT` line. `desk.py` holds the counters and the summary. The script follows Codex's
December 15 plan for the four-way comparison, using what the Pi has today, plus the dedicated
Gaming Mode added on December 18. The
[comparison tool](../README.md) one level up is the strict, evidence-reviewed protocol. This script
is the automated first pass. It produces no camera evidence, so its numbers cannot be fed into
`command-bench compare`.

## The setups on this Pi

All setups use one HDMI output at 1920×1080, 60 Hz. The game runs fullscreen through Xwayland
(`--display-driver x11`) at 1920×1080 in every setup. Each line reports the game's own `window=`.

| Setup | Meaning on this Pi | Runs |
| --- | --- | --- |
| `kde` (a) | `command-kde-console.service` (KWin `--drm` on tty1, Plasma) alone. Omarchy-in-KDE is off: `command-kde-inner.path` and `command-kde-inner.service` are stopped. The game uses KWin's Xwayland. | yes |
| `omarchy` (b) | Standalone Omarchy: `command-omarchy-console.service` (Hyprland on tty1). It is reached with `command-desktop-switch@omarchy.service`, the switch Command Modes uses. KDE is stopped. The game uses Omarchy's Xwayland socket from `/run/user/1000/command-omarchy/X11-unix`, bound into a private `/tmp` the same way `command-os-session` starts Steam. | yes, see the safe return below |
| `kde-gamescope` (c) | Setup (a), with the game inside nested Gamescope as a fullscreen KWin window. This is the Gaming Mode Gamescope (`~/.local/share/command-gaming-mode/gamescope`, patch 0001, SHA-256 `8a6b5a72…`) started the way `command-gaming-mode` starts it: `--backend wayland -f`, a private `/tmp`, `V3D_DEBUG=disable_tfu` for Gamescope only. The output and the game are both 1920×1080 with `-r 60`, so nothing is scaled. It adds `--force-composition` (`NESTED_FLAGS`), see below. | yes |
| `kde-work` (e) | Idle Work overhead: setup (a) plus `command-kde-inner.service`, the Omarchy (Hyprland) desktop nested in KDE, left idle behind the game. | yes |
| `gaming-mode` (d) | Dedicated Gaming Mode: `command-play --fullscreen -- <game command>`. The switcher (`command-desktop-switch@play`) runs the game alone in Gamescope `--backend drm` on tty2 as `command-gaming@play.service`. KDE stays alive on tty1 and comes back when the game exits. Work is off, as in (a). | yes |

**Nested Gamescope crash.** Before December 18 the nested setup never produced a frame: Gamescope
died with SIGSEGV in `CWaylandPlane::Present` on its first directly presented frame (coredump of
`gamescope-wl`, rc=139). The game's own log then shows a parse error in
`command_engine_world_view_v1.gd:103` and "Unreferenced static string". These come from the game
being torn down halfway through loading, not from the project: the same file loads in every other
setup. The installed 0001 build does not handle a client buffer with no host `wl_buffer`. Patch 0002
(`../../pi5/gamescope/0002-wayland-buffer.patch`, build `2ad622fe`, not installed on this Pi) fixes
this. A scaled client (as the nested Steam launcher's 1280×720) is always composed, so it never
took that path. `--force-composition` composes every frame, so the 1920×1080 client works on the
installed build. A direct-scanout nested run needs the 0002 build installed.

**Gaming Mode.** `command-play` records the command line, environment and working directory of the
request. Inside Gamescope, `command-gaming-session client` runs it with that environment, keeping
only Gamescope's display, bus and runtime variables. The game command is the same as in the other
setups, wrapped in `bash -c 'exec "$@" >> game.log'`, because the unit's own output goes to the
journal. The bind mount of the exec copy of `godot/bin` is made in the host mount namespace, and
the unit has no private mounts, so the game sees it. Gamescope takes its size from
`COMMAND_GAMING_SIZE` (default 1280×720). The script sets it to `PLAY_SIZE` (1920×1080) in the
systemd manager environment for this setup only, with `systemctl set-environment`. It removes it
again afterwards, and also on restore and from the return timer. The line adds
`in_gaming_mode=yes|no`. It is `yes` only when the game ran under the Gaming Mode unit, not through
command-play's fallback to the desktop. The line also adds `tty_after`, the VT in front after the
return, which must be 1. `kwin_kept=yes` means the KDE console kept its main process through the
switch. The game is found under the unit's tree for the game CPU and the picture, and the unit's
tree counts as desktop CPU.

**Gaming Mode's Gamescope graphics.** Gaming Mode's Gamescope runs through `command-os-graphics`.
That uses the provider `/opt/command-os/graphics/current` (`/opt/command-os/mesa-command`). On this
Pi its `libgallium-27.0.0-devel.so` cannot load as GBM: `undefined symbol: XML_GetCurrentByteIndex64`
against expat 2.7.4. Gamescope `--backend drm` then falls back to Vulkan scanout allocation and
aborts on the first client buffer:
`rendervulkan.cpp:3165 ... Assertion 'modifiers.size() > 0' failed` (SIGABRT, unit status 134).
The December 18 `GAMING_MODE_PI PASS` did not catch this, because its game, `sh -c 'sleep 5'`, never
draws. The journal shows the same GBM error during that test. The script sets `COMMAND_OS_GRAPHICS`
to `PLAY_GRAPHICS` in the manager environment (default `/usr/bin/env`, the system Mesa, as the
game uses) for this setup only. `command-gaming-session` honours that variable. `PLAY_GRAPHICS=default`
keeps the shipped provider. The line shows `play_graphics=`. Gaming Mode itself needs the provider
fixed, or its own Gamescope run on the system Mesa.

**Omarchy's X screen.** The HDMI monitor is a 2560×1440 ASUS PA278QV. KDE's output configuration
and Omarchy's Hyprland both drive it at 1920×1080. Omarchy's Xwayland can still come up reporting
the preferred 2560×1440 (`xrandr`: `current 2560 x 1440`). This happens in some starts but not all.
A fullscreen X game then renders at 2560×1440. That was the December 18 15:45 Omarchy line:
`window=2560x1440`, 40.76 ms. After the switch the script reads the X screen inside Hyprland's
namespace. If it is not `SIZE`, the script runs `hyprctl reload` (runtime only, up to three times).
It records `x_screen=`. A line whose game `window=` is not `SIZE` counts as failed.

**Audio.** Every setup now runs the game with `--audio-driver Dummy`. Before December 18 the Omarchy
run never got past audio start: no frame was drawn in 300 s, then rc=124. With
`XDG_RUNTIME_DIR=/run/user/1000`, Godot's ALSA open goes through the PipeWire plugin.
`wireplumber.service` had crashed at boot (SIGSEGV, 12:26), so the open blocks for ever.
`aplay` blocks the same way. KDE's runtime folder has no PipeWire socket, so the game fell back to
the dummy driver there in any case. Gaming Mode's unit sets `PIPEWIRE_RUNTIME_DIR`, so it would hang
the same way.

## Safe return

* **Start state.** The script records the KDE console, the Omarchy console, the Work service and the
  Work path, and restores all four at the end. At the end it compares them again and reports
  `restored=yes|no`. Starting KDE pulls the Work path back in, which starts Omarchy-in-KDE. The
  script stops that service again if it was off at the start.
* **Standalone setups.** Before switching away from KDE the script arms a transient root timer,
  `claude-desktops-return.timer`. After `RETURN_AFTER_S` (600 s), the timer clears `COMMAND_GAMING_SIZE`
  and runs `/usr/local/lib/command-os/switch-desktop kde`, which also closes Gaming Mode, even if the
  script itself has died. One
  standalone setup takes at most about 6 minutes: 15 s settle, 30 s idle and a game capped at 300 s.
  The script disarms the timer once KDE is back. The switch itself was exercised on December 18:
  three rounds each way left both desktops working, with no failed units (`~/claude-pi/cycle.out`).
  SSH does not depend on either desktop.
* **Gaming Mode.** Gaming Mode returns to KDE by itself when the game ends, crashes, or is not
  confirmed within 30 s. Then the script waits up to 60 s for `command-gaming@play.service` to stop
  and for tty1 to be in front (`sudo -n fgconsole`). If not, it asks for `back`, then `kde`. The
  script must start with tty1 in front. `restored=yes` requires tty1 in front at the end.
* **Interruptions.** INT, TERM and HUP, as well as errors, run the same restore through the EXIT trap. The verdict is then
  `HOLD stopped before the end`.
* **Processes.** The script signals only the process groups it started with `setsid`, or its own
  transient units. It never stops the driver test, Steam or another user's work.

## Before it starts

* It takes `/tmp/claude-cos-ab.lock`, the lock `cos-ab.sh` uses, so only one benchmark runs at a time.
* It first takes `~/claude-gpu.lock`, the lock other sessions' conformance batches (`pi-batch.sh`,
  `run-list.sh`) hold for each GPU job. It waits up to `GPU_WAIT_S` (600 s) and holds the lock for
  the whole comparison, so queued GPU jobs wait. Running `glcts`, `deqp-*` and `test_*` conformance
  programs also count as busy.
* It refuses to run while other work is running: a virtual KWin, `claude-combined`,
  `split-tonight`, `cos-ab.sh` or `cos-zoom`, any `godot*` or `gamescope*` process, or Steam.
  With `--wait-idle [SECONDS]` (default 4 h) it waits for these to finish and then starts by itself.
* It needs `sudo -n` and a confirmed trial boot (`/run/command-trial-confirmed`). Otherwise the trial
  timer could reboot the Pi into Pi OS partway through.
* Before each setup it waits until `thermal_zone0` reads below `COOL_C` (60 °C), in KDE. If the Pi is still above that after
  `COOL_MAX_S` (900 s), it skips the setup. While a game runs, the sampler sends SIGTERM to that game's own
  group at `HOT_C` (80 °C), and the line shows `hot=1`.
* `--check` makes no changes. It prints the start state, the busy list and which setups would run or be skipped.

## What is frozen

`freeze.txt` in the output directory records the following:

* boot ID, kernel, command line, CMA size, CPU governor
* SHA-256 of the game binary, `pi_bench4.gd`, Gamescope and the KWin output configuration
* Mesa package and Command graphics provider
* every setting

The script checks the game, script, Gamescope and settings hashes again at the end (`frozen=yes|no`).
The game command is the same in every setup:

```text
env -u WAYLAND_DISPLAY -u <graphics variables> HOME=<throwaway> GODOT_BAR_QUALITY=pi4 GODOT_COMMAND_QUALITY=pi4 \
  COMMAND_GL_SAY=1 COMMAND_WEAK_LOOK_SAY=1 PI_ADD=pi_add.gd PI_DO=nosel timeout --foreground 300 $GODOT \
  --display-driver x11 --audio-driver Dummy --rendering-method gl_compatibility --render-thread $THREAD \
  --resolution 1920x1080 --path godot --script res://sim_native/pi_bench4.gd -- --client deck --battle 60 \
  --distance 6000 --warmup 120 --frames 300 --size 1920x1080
```

It runs from `/run/command-carrier/home/john/command-build/src`. The script removes any graphics
variables a compositor wrapper exported. With the default `GRAPHICS=system`, the game always uses
the system Mesa, as in `cos-ab.sh`. Gamescope itself runs through `command-os-graphics`, as Gaming
Mode does. Fixed parts of the benchmark:

* **Quality and camera:** the zoom runs' settings (`cos-zoom.sh` through `cos-ab.sh`): `QUALITY=pi4`,
  `PI_ADD=pi_add.gd PI_DO=nosel`, and one fixed camera distance, `DIST=6000`. The Command OS KDE zoom
  table of December 18 gives a median of 30.88 ms at 6000 (164 draw calls, hash `a193662c97eeda45`).
  The December 18 13:52 run used the old default, `balanced`, with no add-on and the default camera.
  It drew 1696 calls at about 346 ms, so it cannot be compared with that table.
* **Replay:** the scripted battle, with no input during the run.
* **Warm-up:** 120 frames.
* **Determinism:** each `DESKTOP` line carries the battle `hash`, and the verdict requires all of them to be equal.

The render thread mode is a variable because `--render-thread separate` has rarely crashed with heap
corruption (under investigation). The mode is part of every line (`thread=`). If a game ends without
its result line, the script cools the Pi and runs the setup once more (`RETRY=1`). The line then
shows `attempt=1`, and the crashed log is kept as `game.0.log`.

## What each line reports

| Field | Source |
| --- | --- |
| `median_ms`, `p95_ms`, `p99_ms`, `mean_ms`, `draw_calls`, `hash` | the game's own `NATIVE_BATTLE_BENCH` line over the 300 measured frames |
| `gpu_busy_pct` | V3D `gpu_stats` render queue: runtime delta / its own timestamp delta over the measured window. The other queues may overlap and are not added. |
| `desk_cpu_pct` | CPU time of every process below the setup's desktop units (console, Work) and the Gamescope tree, minus the game, as % of one core |
| `game_cpu_pct`, `sys_cpu_pct` | the game's own tree (% of one core); the whole system from `/proc/stat` (% of all cores) |
| `memavail_min_MB`, `cmafree_min_kB` | lowest `MemAvailable` and `CmaFree` while the game ran |
| `max_C` | highest `thermal_zone0` reading while the game ran |
| `idle_*` | the same counters over 30 s with no game, just before it. Compare `kde-work` with `kde` for the idle Work overhead. |
| `shot`, `shot_in_window` | a picture of the game's X window through `xwd`, about 1 s after the game has loaded, during warm-up, then `shot.png` and `shot.rgb` (RGB8). `shot_in_window=yes` means the picture landed inside the measured frames, so treat those frame times with care. |

The measured window is the last `frames × mean_ms + 1 s` before the first sample that sees the
result line. The sampler reads once per second, and `window_samples` gives the count.

Not measured:

* **Input latency.** It needs a calibrated sensor or camera, and nothing here provides one.
* **Physical scanout quality.** A window readback cannot show it.

The script computes no combined score. `by_median=` in the verdict only orders the setups that ran.
Repeat in reverse order (`ROUNDS=2`) before drawing conclusions.

## On the MacBook (Intel)

The same script runs on the MacBookPro11,1 version of Command OS. What differs between the
machines is in one settings file per machine, shared with the journey tests:
[`../../machines/`](../../machines/) holds `machine.sh`, `pi5.env` and `macbookpro11.env`. The
script loads it from `machines/` beside itself or from `../../machines`. `COMMAND_MACHINE=pi5|macbookpro11`
picks the file. Without it, the script reads `/sys/class/dmi/id/product_name` (`MacBookPro11,1`)
or `/proc/device-tree/model` (`Raspberry Pi 5`). Without a file, as in a copy of only the two
files, the script uses its built-in values, which are the Pi's. `pi5.env` holds the same values, so
the Pi's behaviour does not change. A value already in the environment always wins over the file.

`macbookpro11.env` sets the following:

* the user `deck` and home `/home/deck`
* the KDE console `command-seat.service`, with its output configuration in `~/.config`
* units in `/run/systemd/system`, and tools in `/run/command-os/lib` and `/run/command-os/bin`
  (`switch-desktop`, `command-play`, `command-fan-max`, `command-os-graphics`)
* the temperature from coretemp's package sensor (`TEMP_SOURCE=hwmon:coretemp:temp1_input`), with `HOT_C=95`
* no trial boot (`TRIAL_FLAG=`)
* the whole run held under `command-fan-max --` (`FAN_MAX`)
* the eDP panel at 2560×1600: `SIZE` follows `PANEL_SIZE`, so the game fills the panel unscaled
* `/dev/dri/card0`, `renderD128` and `eDP-1`, recorded in `--check` and in `freeze.txt` (`machine=` line)

Work (`command-kde-inner`) is not installed there, so `kde-work` is skipped and Work is never stopped or
started. A setup whose tool is missing is skipped with the reason, as on the Pi.

Run it on the MacBook as `deck`, with KDE on the screen (copy `machines/` along):

```sh
cd components/gaming/bench/desktops
tar cf - run-desktops.sh desk.py -C ../.. machines | ssh command-mbp 'mkdir -p ~/claude-mbp/desktops &&
  tar xf - -C ~/claude-mbp/desktops && cd ~/claude-mbp/desktops && ./run-desktops.sh --check'
```

Then start it detached as on the Pi. Set `GODOT` and `SRC` if the game and project are not in
`~/claude-mbp/bin/godot` and `~/command-build/src`.

**Not run on the MacBook yet.** Only the offline tests below have run. Before a first run, check these on the Mac:

* **Root.** The script uses `sudo -n` for the session units, the return timer and the pictures, and
  `deck` has no sudo. `--check` then reports `sudo: NO`, and a run stops with `HOLD`. The MacBook
  needs a route for that, such as a sudo rule for these commands, before the comparison can run there.
* **Assumed values**, marked in `macbookpro11.env`: the units folder `/run/systemd/system`,
  `command-os-graphics` and `command-os-session` in `/run/command-os/bin`, and the game and
  project folders.
* **Fixed in the script for both machines:** KDE's Wayland socket `/run/command-kde/kde02`, Omarchy's
  `/run/user/1000`, and `command-os-graphics` at `/usr/local/bin` for `GRAPHICS` other than
  `system`. The dedicated `gamescope` route is for the Pi only.
* `gpu_busy_pct` is `NA`: i915 has no V3D `gpu_stats`. `cmafree_*` is `NA`, because there is no CMA.

Offline: `test_machines.sh` (bash 4+) runs `test_run.sh`'s fixture with `pi5.env` (same results)
and with `macbookpro11.env` (Mac names and paths, coretemp, the fan tool and no Work).
`../../machines/test-machines.sh` checks that every file resolves.

## Running it

From the Mac, copy the two files and start the comparison detached. With `--wait-idle` it begins
by itself once the driver test is done:

```sh
cd components/gaming/bench/desktops
tar cf - run-desktops.sh desk.py | ssh command-pi5 'mkdir -p ~/claude-pi/desktops && tar xf - -C ~/claude-pi/desktops &&
  cd ~/claude-pi/desktops && { ./run-desktops.sh --check; setsid -f nohup ./run-desktops.sh --wait-idle 14400 > run.out 2>&1 < /dev/null; }'
```

`/run/command-carrier` is mounted `noexec`, so the GDExtension libraries in `src/godot/bin` cannot
load from it. Before a run, bind an exec copy over that folder, and unmount it afterwards. On
December 18 that was `~/claude-pi/desk-chain.sh` with
`sudo -n mount --bind ~/claude-pi/gdbin /run/command-carrier/home/john/command-build/src/godot/bin`.

Results go to `~/claude-pi/desktops/run.out`. Each run also writes
`~/claude-pi/logs/desktops-<time>/`, which holds:

* `results.txt` and `run.log`
* `freeze.txt`
* one folder per setup: `game.log`, `idle.tsv`, `run.tsv`, `result.txt`, `shot.png` and `shot.rgb`

The game binary defaults to `~/claude-pi/bin/godot-clock3`. On December 18 at 11:00 Pi time only
`~/claude-pi/bin/godot` was present, and `--check` marks every setup skipped while the binary is missing.
Put the intended binary in place, or start with `GODOT=~/claude-pi/bin/godot`.

Duration: about 30 minutes for the five setups when the Pi cools quickly, since each needs
15 s settle, 30 s idle, the game's load and 420 frames, and Omarchy adds two switches. The upper
bound is about 2 hours: 15 minutes of cooling per setup, 300 s game caps and one retry each.

Variables: `THREAD` (separate), `QUALITY` (pi4), `DIST` (6000), `PI_ADD` (pi_add.gd), `PI_DO` (nosel),
`NESTED_FLAGS` (--force-composition), `PLAY`, `PLAY_SIZE` (1920x1080), `PLAY_GRAPHICS` (/usr/bin/env), `GPU_LOCK`, `GPU_WAIT_S`, `GRAPHICS` (system | default | 27 | 26.2.8),
`GODOT`, `SRC`, `GAMESCOPE`, `BATTLE`, `WARMUP`, `FRAMES`, `SIZE`, `REFRESH`, `GAME_TIMEOUT`, `COOL_C`, `HOT_C`,
`COOL_MAX_S`, `IDLE_S`, `SETTLE_S`, `SHOT_DELAY_S`, `RETRY`, `ROUNDS`, `SETUPS`,
`RETURN_AFTER_S`, `OUT`.

## Offline tests

```sh
python3 -I test_desk.py                   # sampler and summary on a fixture /proc and /sys
/opt/homebrew/bin/bash test_run.sh        # the whole script against a fake Pi (bash 4+)
```

`test_run.sh` replaces `systemctl`, `sudo`, `pgrep`, `bwrap`, Gamescope and the game with stubs, and
moves every absolute system path into a temporary fixture. It also stubs `command-play` and
`fgconsole`. It covers all five setups in one pass:

* a crashed attempt and its retry
* the return timer
* the game's environment
* the restored start state, including Omarchy-in-KDE coming back with KDE
* a TERM sent while Omarchy is on the screen
* Gaming Mode: the `command-play` call, `COMMAND_GAMING_SIZE` set and cleared, the game found under
  the unit, tty1 at the end, and a TERM sent while Gaming Mode is on the screen
* the zoom settings, the dummy audio driver and `--force-composition` in every command
* Omarchy's X screen starting at 2560×1440 and brought to 1920×1080 by a Hyprland reload

The tests do not cover real compositor or VT behaviour.

## Passing settings to the game only

- `GAME_ENV="K=V K2=V2"`: environment for the game process only, applied after the graphics
  wrapper, so it can point the game at a private Mesa prefix (`LD_LIBRARY_PATH`,
  `LIBGL_DRIVERS_PATH`, `__EGL_VENDOR_LIBRARY_FILENAMES`) or a Vulkan ICD (`VK_DRIVER_FILES`,
  `VK_ICD_FILENAMES`). Gamescope and the compositors keep the system driver. Entries must be `K=V`
  without spaces; anything else stops the run. Recorded as `game_env=` in the settings line.
- `RENDER_DRIVER=auto`: no `--rendering-method`/`--rendering-driver` flags; Godot uses its
  project settings. The default stays `opengl3_es`.
- `GPU_LOCK=<file>`: the lock taken around the run (default `~/claude-gpu.lock`).
- Game tests follow R-0686 (Gamescope): use `SETUPS=gaming-mode`; other setups are comparisons.
