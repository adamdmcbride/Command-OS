# Desktop switch and Gaming Mode

The switch puts one of three things on the Pi's screen: **KDE Plasma**,
**Omarchy**, or **Gaming Mode**, a Steam Deck-style full-screen Steam Big Picture.
Command Modes, Steam and `command-play` ask for a switch by starting
`command-desktop-switch@WHAT.service`. The polkit rule lets the `steamos`
account start only `kde`, `omarchy`, `gaming`, `play` and `back`.

| Request | What happens |
| --- | --- |
| `kde`, `omarchy` | Swaps the full desktop on tty1. The other desktop stops, so its windows close (Command Modes asks first). If Gaming Mode is open, it closes first. |
| `gaming` | Opens Gaming Mode on tty2. The desktop on tty1 keeps running with its windows and unsaved work. If Gaming Mode is already open (for example behind Ctrl+Alt+F1), it comes to the front. |
| `play` | Like `gaming`, but the Gamescope runs only the game `command-play` asked for, with no Steam UI. |
| `back` | Leaves Gaming Mode for the desktop it was opened from. |

Install everything with `install.sh` (a running Pi, or a mounted root as the
first argument). It installs `switch-desktop` and `command-gaming-session` in
`/usr/local/lib/command-os/`, the two units, the getty drop-in, the polkit
rule, and from the overlay `command-play`, `command-os-session`,
`command-os-pi-game` and Steam's `steamos-session-select` helper. The installer
builds the static ARM64 `command-desktop-ready` with a C++20 compiler.
Set `CXX=aarch64-linux-gnu-g++` on a cross builder.

## Check the destination before closing the desktop

The KDE and Omarchy switch requests have separate `40-target.conf`
drop-ins. systemd evaluates their assertions before it runs `switch-desktop`.
If required programs, tty1 or boot settings are missing, the request fails
while the original desktop is still running. On the Pi, KDE also needs
the monitor configuration and either the KDE boot flag or the test marker.
The Intel checks use the Mac's boot flag and the helpers under `/run`.
Gaming Mode, play and back have no such dependencies.

Before closing a desktop, both targets require the readiness checker.
After starting the new unit the checker waits up to 60 seconds for three
consecutive samples of a live Wayland socket owned by the expected compositor
and desktop account. KDE also requires Plasma. If startup or readiness fails,
the switch stops the failed target and requests the original desktop again.
This recovers a session, but cannot restore unsaved windows. The failed request
remains visible in the switch unit's journal.

To test both staged installations on a Linux builder, run the following
from the repository root with an empty private directory in OUT. Use an
absolute path. The test passes simulated boot arguments and substitute
paths to `systemd-analyze condition`. It starts no services.

```sh
src=components/gaming/pi5/sessions/switch
bash "$src/install.sh" "$OUT/pi"
bash components/intel/macbookpro11/run/stage-run.sh "$OUT/intel"
rustc --edition 2021 -D warnings "$src/tests/target.rs" -o "$OUT/check-target"
"$OUT/check-target" "$OUT/pi/etc/systemd/system" "$OUT/intel/systemd/system"
```

On 20 December the ARM64 builder passed all four combinations with systemd
257. The first verification lacked the base systemd targets in the test root.
With stand-ins for those targets, `systemd-analyze verify` loaded the drop-ins
only for KDE and Omarchy on both machines. The simulated switch suite
initially stalled when a failed Gamescope disappeared between two polls.
After fixing the mock service manager, three runs passed all 46 cases each.
Intel staging passed 22 checks and four mount layouts. The 38-file Intel
tree had manifest SHA-256
`4750881701ec95225410a1e225c1ac3d2945c1e48b54afc6b9b70d63fe075098`.
Neither physical machine received these files.

The subsequent [Intel trial](../../../../intel/macbookpro11/run/hsw14/README.md)
passed 25 staging checks. All four staged target checks and 50 simulated
switch cases passed, including missing probe, startup failure and readiness
failure. The ARM64 staging check produced a static checker with SHA-256
`54b8158207735558a25297a5bac3893b089cd72c88e6564b53fc21743504f8a7`.

## Other machines: `switch.env`

`switch-desktop` and `command-gaming-session` read a `switch.env` beside themselves when there is
one. Without it, the Pi's values in the scripts are used, so nothing changes on the Pi. The
MacBookPro11,1's file is [intel/macbookpro11/run/switch.env](../../../../intel/macbookpro11/run/switch.env).

| Setting | Pi (built in) | MacBookPro11,1 |
| --- | --- | --- |
| `COMMAND_SWITCH_KDE_UNIT` | `command-kde-console.service` | `command-seat.service` (KDE drop-in) |
| `COMMAND_SWITCH_OMARCHY_UNIT` | `command-omarchy-console.service` | the same name, its own unit |
| `COMMAND_SWITCH_INNER_UNIT` | `command-kde-inner.service` | none |
| `COMMAND_SWITCH_CONNECTORS` | `HDMI-A-*` | `eDP-*` |
| `COMMAND_GAMING_CARD` | `/dev/dri/by-path/platform-gpu-card` | `/dev/dri/card0` |
| `COMMAND_GAMING_OUTPUTS` | `HDMI-A-2,HDMI-A-1` | `eDP-1` |
| `COMMAND_GAMING_SIZE` | `1280x720` | `2560x1600` |
| `COMMAND_STEAM_SIZE` | same as game | `1280x800` |
| `COMMAND_STEAM_REFRESH` | default | `30` Hz requested |
| `COMMAND_GAMESCOPE` | private Anatase build | Valve's `/usr/bin/gamescope` 3.16.30.2-2 |
| `COMMAND_OS_GRAPHICS` | `/usr/local/bin/command-os-graphics` | `/run/command-os/bin/command-os-graphics` |
| `COMMAND_GAMING_ENV` | `V3D_DEBUG=disable_tfu` | empty |

A value already in the environment wins over the file. The Mac's units get drop-ins
instead of copies (user `deck`, scripts under `/run/command-os/lib`), and its polkit
rule names `deck`. The Gamescope base folder is bound with `--ro-bind-try`, so a
machine without `~/.local/share/command-gaming-mode` still starts.
`tests/run-tests.sh` runs a MacBook section with that file: KDE on
`command-seat.service`, Steam at 1280×800 on `eDP-1`, standalone games at
2560×1600, stock Gamescope, cooling request and release, the way back, KDE↔Omarchy without a nested unit,
and an unlit panel.

## How Gaming Mode keeps the desktop alive

Gaming Mode runs on **its own VT, tty2, as its own logind session**
(`command-gaming@steam.service` or `@play`, `PAMName=login`,
`TTYPath=/dev/tty2`). `switch-desktop gaming` switches to tty2 first, then
starts the unit, the same order `physical/run-shared-seat.sh` uses. On the VT
switch logind deactivates the KDE session and revokes its DRM device. KWin,
which runs in a logind session of its own (`command-kde-console.service` has
`PAMName=login`), pauses and drops DRM master. Gamescope then takes the display
through libseat. Going back is a VT switch to tty1. logind reactivates the KDE
session, and KWin takes the display again and repaints. Nothing on tty1 is
stopped, so open apps survive. This is the ordinary Ctrl+Alt+F*n* path KWin
supports under logind. Gamescope also handles Ctrl+Alt+F1 itself, so the
keyboard escape always works.

**Physical VT test pending.** The desktop Steam test on the Pi does not
exercise the loss and recovery of DRM master on the vc4 HDMI output.
`tests/gaming-mode-pi.sh` checks this with three round trips using
the same kwin PID and an open test window. If KWin cannot reliably come back,
the fallback is to stop and start KDE as `kde`/`omarchy` do today. That fallback
is not built in: KDE's windows would close, which is what this design avoids.
`back` already restarts the desktop if it died while Gaming Mode was open, so
the screen is never left empty.

The display: the Pi has two DRM cards. `card1` is V3D (render only, no
connectors) and `card2` is vc4 driving HDMI (`/dev/dri/by-path/platform-gpu-card`,
the same card `KWIN_DRM_DEVICES` names). Valve's `/usr/bin/gamescope` 3.16.30 opens
the KMS node that belongs to its Vulkan device. On the Pi that is `card1`,
which is not a KMS device. It also fails to allocate descriptor sets on V3D
(`performance/graphics/gamescope`). On a fresh [Pi build](../../../../../builder/clean/README.md#pi-gaming-mode-from-public-sources),
`switch.env` selects `/usr/local/lib/command-os/gamescope/gamescope`.
Without a configured path the session uses the earlier user-local Anatase
bundle in `~/.local/share/command-gaming-mode`. Its DRM backend picks the KMS
card by connector and carries the VC4 workaround. The session points it at
`card2` with `WLR_DRM_DEVICES` and prefers `-O HDMI-A-2,HDMI-A-1`. HDMI-A-2 is
the connected one today. Steam runs at 1280×720 (`COMMAND_GAMING_SIZE`) and
Gamescope scales it to the output mode, as the nested Gaming Mode does.

SteamOS's own `gamescope-session` is not used. When the disk is low, it
deletes the user's Steam games. `command-gaming-session` keeps only its safe
parts, including Gamescope with `-e` and `steam -gamepadui`.

Despite the name `--ready-fd`, both Valve 3.16.30.2 and Anatase 5832f1af
open the argument as a pathname. The session creates a private empty file
in its runtime directory and passes that path through the mount namespace.
The unprivileged checker expects one complete line such as
`:9 gamescope-1` and verifies the named socket's owner and live Gamescope
peer. An early socket alone cannot confirm startup. The privileged switch
also requires the unit to be active and logind to report an active tty2
session owned by UID 1000. This verifies compositor startup. Test Steam
itself separately with the [window observer](../../../../../tests/steam-window.cpp).

On ARM64 only, the Steam session saves the existing channel from the
client selected by `~/.steam/steam`. It restores the exact bytes if the
client changed it to `steamdeck_stable`. Other channel selections,
replacement symlinks, standalone games and the Intel client are left alone.

## The way back

| Event | Return |
| --- | --- |
| Steam's **Switch to Desktop** | Steam runs `steamos-session-select plasma`. Inside Gaming Mode (`COMMAND_GAMING_SESSION=1`) the overlay helper starts `command-desktop-switch@back`. `gamescope` (Return to Gaming Mode) does nothing there. |
| Quitting Steam, or the game ending | Gamescope exits with its primary client, then the unit's `OnSuccess=command-desktop-switch@back.service` runs. |
| Gaming Mode crashes | `OnFailure=command-desktop-switch@back.service`. |
| Gamescope fails to start | `switch-desktop` sees the unit stop before the screen is confirmed, stops it and returns at once. |
| The screen is not confirmed in 30 s | Confirmed means the session's `ready` file (from Gamescope's `--ready-fd`), tty2 in front with an active logind session on it, and an HDMI connector `enabled`. If it is not, the switch returns. Change the time with `COMMAND_GAMING_TIMEOUT`. |
| The switch itself is killed | Before switching, it arms a transient `command-gaming-guard.timer` for the timeout plus 30 s. If Gaming Mode was not confirmed by then, the timer's `switch-desktop guard` returns. SIGTERM and SIGINT return at once through the script's trap. No SSH is needed in any case. |
| Anything else | Ctrl+Alt+F1. Gaming Mode keeps running on tty2. Choosing Gaming Mode again brings it back. |

Switches are serialized with a lock in `/run/command-gaming-switch`. A `back`
queued by a unit that a switch is stopping waits, then finds nothing to do.
While Gaming Mode owns tty2, a drop-in keeps logind's automatic getty off it
(`getty@tty2.service.d/90-command-gaming.conf`). The gaming unit only starts
through the switch: its `ConditionPathExists` is the switch's tty2 reservation.

Opening Steam's Gaming Mode closes a Steam client still open on the desktop
first (`steam -shutdown`), because one account cannot run two clients. If
it will not close within 20 s, Gaming Mode does not open and the desktop
comes back. On exit, the Steam shutdown request uses the same private
temporary directory and the display names that Gamescope reported. A
request to reopen Gaming Mode rechecks the active session and connector.
If the panel is dark it switches back to tty1 and leaves the existing
client alive. Steam cannot take over a running standalone game.

## Full-screen games: `command-play`

`command-play -- GAME ARGS...` runs a game. A full-screen game gets its own
Gamescope on the Gaming Mode VT with only that game, with no Steam UI. The
desktop comes back when it exits, and the game's exit status is returned.
The game keeps the desktop's environment and working directory. Only the
display, bus and runtime variables come from Gamescope.

Full screen is decided by the first of these that answers:

1. `--windowed` or `--fullscreen`.
2. `COMMAND_PLAY=windowed|fullscreen` in the environment. This is handy in Steam launch options.
3. `~/.config/command-play/apps`, with lines like `windowed NAME` or `fullscreen NAME`. NAME is `--name`, the game's file name, or `steam:APPID`. Later lines win.
4. `X-Command-Fullscreen=true|false` in a desktop entry passed as `--desktop FILE`: `Exec=command-play --desktop %k -- /path/to/game`.
5. Otherwise the game runs **full screen**. Games are full screen unless they are set to windowed.

A game's own settings file is not read, because there is no general way to read
it. Use the per-app file for a game you have set to windowed.

| Situation | Behaviour |
| --- | --- |
| Already inside Gaming Mode (`COMMAND_GAMING_SESSION=1` or any Gamescope child) | Runs the game directly and never switches again. A Steam launch option `command-play -- %command%` is therefore safe in both desktop and Gaming Mode. |
| Windowed, or Gaming Mode not installed | Runs the game on the desktop as usual. |
| A second full-screen game while one is playing | Refused with exit 75. One game owns the Gaming Mode screen. |
| Steam's Gaming Mode is open | Refused with exit 75. Start the game from Steam instead. |
| Gaming Mode fails to start | The desktop comes back and the game runs on it, windowed. |
| `command-play` is stopped (for example Steam's Stop) | The game is ended and the desktop comes back. |

**Quiet mode.** If `command-game-quiet` (branch `claude/desktop-pause`) is
installed at `/usr/local/bin/command-game-quiet`, the game runs as
`command-game-quiet run -- GAME`, in Gaming Mode and on the desktop. The
desktop's background work then pauses while the game plays, even under Gaming
Mode, since KDE is still running on tty1. Steam's own Gaming Mode is not quieted
as a whole, for the same reason quiet mode gives for desktop Steam. Use
`command-play -- %command%` per game.

**Where it is used.**

- The Command game: `command-os-pi-game` hands itself to `command-play --name command-game`. `--windowed` and `--headless` keep it on the desktop.
- Command Modes' **Command Game** row goes through `command-play`.
- Steam: games started from Steam in Gaming Mode run in its Gamescope already. KDE's **Steam Big Picture** entry (`command-os-session launch gaming`) and desktop Steam's **Return to Gaming Mode** now open Gaming Mode. For a game started from desktop Steam, use the launch option `command-play -- %command%`.
- Not wrapped: the **Steam in a window** row (the nested Gamescope launcher, `pi5/steam`) and **Planetary Annihilation**. Both launchers check for KWin's display, so they stay on KDE.

## A window going full screen inside KDE

When a game or video goes full screen in a KDE window, KWin already uses
direct scanout. It puts the window's buffer on the display plane and skips
compositing, which removes most of the cost of the desktop. Gaming Mode still
helps a full-screen game: it has no panels or desktop effects, Gamescope's
scaler and frame pacing, and quiet mode. Nothing here changes KWin's behaviour,
and nothing intercepts windows that go full screen inside KDE.

## Tests

```sh
tests/run-tests.sh   # Linux, C++20, bash 4.4+, Python 3 and Perl
```

The 21 December run passed 66 cases, including the Intel cooling guard,
separate Steam and game display sizes and the nested compositor startup
timeout. The C++ fixture opens the supplied
report as Gamescope does and listens on a real temporary Unix socket.
Tests cover partial and malformed notifications, missing or unrelated
peers, the wrong session owner, inactive sessions and channel restoration.
The Intel staging check passed 25 cases including the Omarchy wrapper.

`systemctl`, `chvt`, `loginctl`, `systemd-run`, `flock`, Gamescope, Steam,
`command-game-quiet` and a game are stubs in `tests/stubs`. The fake
`systemctl` really runs `switch-desktop` and `command-gaming-session`, keeps
a unit table, runs units without the caller's descriptors, and queues the
`OnSuccess`/`OnFailure` returns. The KDE desktop is a process whose PID must
not change, with a "window" process that must stay alive. The tests cover each
direction (KDE, Omarchy, Gaming Mode, Steam's Switch to Desktop, quitting
Steam), the failure fallback, the timeout return, a crash, a desktop that died
underneath, an interrupted switch (SIGTERM, and SIGKILL followed by the guard
timer), and `command-play`. For `command-play` they cover every full-screen
rule, nested calls, two games at once, the fallback to windowed, an
interrupted game, quiet mode and the Command game's re-launch.

On the Pi, as `steamos`, with KDE on screen:

```sh
tests/gaming-mode-pi.sh
```

It prints one `GAMING_MODE_PI PASS|FAIL` line. Each step times out at 60 s,
and its exit trap always asks for `back`, then `kde`.
