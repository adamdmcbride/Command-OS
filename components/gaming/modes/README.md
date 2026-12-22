# Command Modes

Command Modes is a C++20 launcher for Desktop, Work and Play on the
[Pi 5](../pi5/sessions) and [Intel MacBookPro11,1](../../intel/macbookpro11/run).
See the [Linux build and session checks](checks/LINUX-SEAT.md). Selecting
a mode changes the shortcut list. Only opening a shortcut requests an action.

| Mode | Available actions | Limits |
| --- | --- | --- |
| Desktop | Dismiss the launcher, browse with Dolphin, open System Settings | The existing desktop keeps its windows and audio session. |
| Work | Switch to Omarchy, open Projects, a terminal, a text editor, or the local assistant | [Availability](APPS.md) depends on installed apps, session policy and the selected model. The Linux Studio editor remains unavailable. |
| Play | Open [Gaming Mode](../pi5/sessions/switch/README.md), the [Steam desktop client](../physical/STEAM-DESKTOP.md) or [offline V3D](../pi5/planetary/gpu/command-planetary-gpu.desktop) entry, or request an approved Command Game (full screen through `command-play`) | Gaming Mode leaves the desktop running. For the others, if Omarchy is running, confirm keeping it open or cancel. An installed player alone cannot authorize a game. |

## Switching between KDE Plasma, Omarchy and Gaming Mode

Play's first row is **Gaming Mode**, from KDE Plasma or Omarchy. It starts
`command-desktop-switch@gaming.service` without asking. Gaming Mode runs on its
own VT, and the current desktop keeps its windows underneath. Steam's Switch to
Desktop, quitting Steam, or a failure brings the desktop back
([details](../pi5/sessions/switch/README.md)). The row is unavailable until the
switch's `gaming` instance and the Steam session service both load.

Command Modes is the switcher between the two full desktops on the Pi's screen.
Desktop's first row is KDE Plasma and Work's first row is Omarchy. Choosing the
desktop already on screen closes the launcher. Choosing the other one asks once,
because the current desktop's windows close, then starts
`command-desktop-switch@kde.service` or `command-desktop-switch@omarchy.service`.
That root unit stops one console desktop and starts the other
([switch files](../pi5/sessions/switch)). A polkit rule lets the desktop account
start the five named switch actions. On the Pi install them with `pi5/sessions/switch/install.sh`.

Open Command Modes from the KDE application menu, or in Omarchy from the app
menu or with Super + F12. In Omarchy the seat controller runs it on the host
(`command-os-session launch modes`). Choose **Play → Steam library** to use
Omarchy's Steam workspace, the same action as Super + F9. Super + F10 opens
Big Picture in that workspace and Super + F11 returns to the desktop.
Gaming Mode is a separate full-screen session. KDE apps stay in Plasma.
The launcher checks for a listening Wayland socket owned by the desktop user
and rechecks the active seat before dispatching a request.
Omarchy no longer opens as a window inside KDE. The on-demand drop-ins in
`on-demand/` stay installed so that KDE does not start that window on login.

### On the MacBookPro11,1

The switch rows work the same way on the MacBook. `session.cpp` picks the seat from the firmware
model name (`/sys/class/dmi/id/product_name`): on `MacBookPro11,1` KDE is `command-seat.service`
for `deck` (its KDE drop-in uses the Pi's runtime folder `/run/command-kde` and socket `kde02`),
and Work (Omarchy inside KDE) is not installed, so it counts as idle. Any other machine is the
Pi. `command-play` and `command-game-quiet` are looked up in `/usr/local/bin`, then in
`/run/command-os/bin`, where the Mac's boot file puts them. Projects and the optional
assistant use the fixed `/home/deck` account. **Steam in a window** asks Valve's
client to open the main window in Plasma. On the Pi it uses the ARM64 GPU and
Steam wrappers. The [nested Gamescope launcher](../pi5/steam/command-gaming-mode.desktop)
remains available separately. In Omarchy the updated Intel controller starts
Big Picture with `-gamepadui` and sends a URI when Steam is already running.
The Intel Omarchy app menu also offers [Steam Big Picture (800p)](../../intel/macbookpro11/run/README.md#steam-big-picture-at-800p)
for a fresh client with a lower render resolution and maximum fan speed.
The V3D game and Pi-specific Command package stay disabled on Intel.
The [Intel KDE entry](user/macbookpro11/command-modes.desktop) and Omarchy's
Super + F12 both use `/home/deck/.local/share/command-modes/current/command-modes`.
The Intel image needs the updated Omarchy integration files as well as the controller,
launcher and switch units. An older boot running only Hyprland under `command-seat`
does not have the two separate desktop services. On this layout the launcher
checks that the active service actually starts Omarchy and disables both full
desktop switching and Gaming Mode. The Steam workspace requires the matching
Xwayland and Hyprland endpoints. Use the matching updated Intel controller
to pass the display settings when starting the launcher from Omarchy.

## Moving between projects and games

Open **Work** and choose **Projects** to open KDE's `~/Projects`
directory. Use `~/Documents` for files shared with Omarchy. Choose **Text editor** to open a new document in KWrite, Kate or
nano in Konsole. Work apps stay in the KDE session when changing modes.
Keep the launcher open and bring it forward to choose Play. The launcher
remembers the last Work row you left. It releases the SDL window, buffers and
controller before launching a game, sleeps while the foreground launcher is
running, then checks KDE again and redraws the menu at the remembered row.
A failed game is reported on return. This relies on the game launcher
waiting for its own client. Returning to Work does not move the text cursor,
raise a particular window, or close a running editor.

Nothing starts an AI model on login. [Local AI](APPS.md) is an explicit,
CPU-only terminal action with two low-priority threads and polling disabled.
One launcher tracks its own assistant window and refuses a duplicate while
that child is active. Other workloads and unsaved work stay untouched. A
running model may still hold RAM. Close that terminal yourself to release it.
Planetary’s embedded browser has had GPU process crashes. Graphical startup
and browser health are assessed separately.

## Try it without a Command desktop

Build with CMake 3.19+, a C++20 compiler, pkg-config, SDL2 2.0.14+ and Cairo.
Use a build folder outside the source tree. Set `-DCOMMAND_SESSION_TOOLS=ON`
on a native build to also compile and test [command-update](../updates) and
[command-bench](../bench) with rustc. Neither tool is started by the menu.

```sh
out=$(mktemp -d)
cmake -S . -B "$out" -DCMAKE_BUILD_TYPE=Release
cmake --build "$out"
ctest --test-dir "$out" --output-on-failure
"$out/command-modes" --preview
```

On macOS, open `Command Modes Preview.app` from that build folder instead.
Other x86-64 Linux machines default to preview. On all platforms,
`--preview` skips session queries and never dispatches an app. Select Work,
open Omarchy, then choose Play and Steam to try the keep-open prompt. Closing
the preview clears the simulation. For a headless image, use
`--snapshot Play /path/to/new.png` with Desktop, Work or Play.

| Interaction | Keyboard | Controller | Pointer |
| --- | --- | --- | --- |
| Choose mode | Left, right or 1–3 | D-pad, left stick or shoulders | Pick a card |
| Choose shortcut | Up/down | D-pad or left stick up/down | Point to a row |
| Change Work column | Tab | X | Click a shortcut |
| Open or continue | Enter | A | Click row or Continue |
| Cancel prompt or dismiss launcher | Escape | B | Click Cancel or close window |

The launcher uses a single mapped SDL controller. Losing the active controller
or window focus dismisses the confirmation. Queued presses and stick motions
from a disconnected or different controller are ignored. Release held controls
after reconnecting or regaining focus before navigating. A held keyboard key
cannot confirm. The interface waits for events between repaints.

Run `command-modes --check-controller` in a focused desktop window with
one mapped controller. Follow the prompts for Work, Play, Steam library,
selection, disconnect, reconnect and Back. Press the indicated buttons
using the SDL layout. The check consumes Select and Back locally so no
game, Steam client or desktop switch starts. A new SDL instance must
deliver Back. The check exits on keyboard input, a click, focus loss or
a 90-second timeout. Success prints `MODES_CONTROLLER_OK`.

This checks the controller path exposed to SDL. Record the controller
model, connection and whether a virtual device was present separately.
Steam Input still needs an independent navigation and reconnect check
inside Steam.

## Reversible KDE entry

The [personal KDE shortcut](user/command-modes.desktop) references the
stable `/home/steamos/.local/share/command-modes/current/command-modes`
path. Run the [user updater](../updates/README.md) as steamos, validate
the resulting release and the desktop checks, then install the desktop file
under `~/.local/share/applications/` only if the name is unused. Validate
the launcher in the same KDE environment including the session bus and menu
lookup. Keep the updater outside the release directory. Before deactivating
a first install, withdraw only the exact desktop entry you installed.

On either supported desktop, `--work` opens at Work. `--check-desktop`
reports resolved routes without opening a window. `--check-window` paints
Work and Play on Wayland, checks focus, and exits without dispatch. The
navigation in this check is internal to the window. Physical controller,
keyboard and mouse operation require separate observations.

**The separate `--check-planetary-return` check actually starts the installed
offline game.** It requires an idle Work unit and focused Wayland window.
It waits for the normal game exit, checks the returned Work paint, and
propagates failure. The game launcher owns its normal locks, personal
offline profile and session. Do not hold a competing lease through launch.
Use [the disposable editor check](checks/README.md) for a real unsaved
text buffer. No check runs at login or changes the boot profile.

## Optional Pi image profile

The default image, personal boot files and [original KDE files](../pi5/sessions)
are unchanged. For a separate **offline image candidate**, place the Linux
executable at `/usr/local/bin/command-modes` (0755) and the desktop entry in
`/usr/local/share/applications/` (0644). Place both [on-demand](on-demand)
drop-ins together under `/etc/systemd/system` (0644). Preserve the original
units, use root-owned files and confirm the effective unit properties on the
candidate. No system-wide permissions, credentials or controller daemon are
required by the launcher. Do not reload a live session to try this profile.

* The path drop-in clears the automatic KDE socket trigger. Closing a writable
  descriptor for the empty request file in the private KDE runtime directory
  signals Work. A pre-existing file does not request another session.
* The service drop-in allows a later start after an ordinary guest logout.
  It requires its path companion. No stop, restart, exit or kill operation is
  sent to another session. Remove both drop-ins together on the offline
  image to restore the original automatic profile.
* Work requires an idle guest, the loaded matching pair, the correct target
  and only the expected path trigger. A running service confirms a process.
  It cannot prove Hyprland has drawn a frame. If startup is uncertain, check
  KDE before requesting Work again.
* The live entry requires a supported Linux build, the machine's desktop account, its
  active unlocked seat, a running console, the desktop's Wayland socket and the intended
  Wayland environment. Missing programs and unknown guest state are shown
  conservatively. Games retain their own launchers, profile checks, locks
  and error handling. Their presence in the catalog is not a health check.

## Verification and remaining work

The tests cover menu policy, safe guest requests, controller navigation,
unavailable apps, reaping game children, project creation, guarded argument
vectors, a dummy SDL window and virtual controller attach and removal.
On Linux with GNU nano, CTest also runs the private editor self-test with
`/usr/bin/true` instead of a game. See the [physical check record](VERIFICATION.md)
for which routes were exercised on a Pi.

Verify audio and actual controller reconnection on a physical input-equipped
seat. Qualify a Linux editor and the native Game package separately. Run the
[four-session comparison](../bench/README.md) on the same scene and display
before recommending a default for performance. An OS transport bundle
can be staged offline. Its activation and boot recovery remain independent
of the launcher’s per-user rollback.
