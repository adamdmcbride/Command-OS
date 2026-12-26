# MacBookPro11,1: the Pi's 2026-12-18 work, installed from the boot file

Owner rule R-0661: every Command OS change made for the Pi 5 also goes to the MacBook, or is
recorded as not applicable. This folder carries the Pi's desktop switch, Gaming Mode, quiet mode,
fan tool and WiFi watchdog to the Mac **without writing to the Mac's disk**. They ride in the next
Command.efi and live in `/run` for one boot. Booting an older Command.efi, or HSW13.efi, gives
the Mac exactly what it had before.

## How it gets there

1. In the Linux builder, [stage-desktop.cpp](stage-desktop.cpp) assembles a complete
   `OUT/command-run`. It calls the base packager `stage-run.sh` for the Pi's own
   scripts and units, this folder's `tree/` and `switch.env`, the polkit rules with the user
   `deck`, four static x86-64 tools (`command-game-quiet`, `command-steam-check`,
   `command-desktop-ready` and `command-os-session`) and a `MANIFEST` of SHA-256 sums.
   It verifies that manifest and the target architecture before adding the KDE application
   entry, Omarchy helpers, F9–F12 bindings, app entries and systemd environment drop-ins.
   It checks the final manifest before renaming the output. Use the complete tree for testing.
2. `OUT/command-run` goes into the initramfs as `/command-run`, next to `/root-uuid`,
   `/discover-root`, the existing `/command-cooling` executable and `/command-cooling.service`.
3. [early.cpp](../../src/early.cpp) mounts the root, then copies `/command-run` into `/run`
   before it starts systemd. If `/run` already has a tmpfs (another step of the boot made one),
   it uses that one and never stacks a second. A failure is logged and the boot goes on without
   the extras.
4. systemd reads `/run/systemd/system` as runtime configuration: new units, drop-ins over the
   units on the disk, and the `.wants` links that enable them.

The bootstrap includes the cooling publication from the Mac's early-fan.cpp
(`12ee1792baf30c49736c34a4a2e5a20ca96c7c1a5c66d3b65b3ed6cfa55ac06c`).
An early /run mount moves to the new root before publication. Two pre-existing mounts
cause an explicit error and skip publication so neither is hidden. Keep the original
cooling binary and service together. Validate the merged image in a VM and retain the
previous boot image before a physical boot. Staging never changes EFI or config.plist.

The separate [HSW14 trial](hsw14/README.md) keeps the same EFI size and
reads the desktop bytes from a verified ext4 file. The installed HSW14
image lacks this loader. Neither packaging path edits an installed OS.

Older Intel images ignore `COMMAND_OMARCHY_LIB` and `COMMAND_OS_SESSION_BIN`.
The complete tree generates the Intel session wrapper with the image builder
and binds it read-only over `/usr/bin/command-omarchy-session` for that boot.
Stage the Intel launcher under the deck account with
[command-update](../../../gaming/updates) before testing either desktop.

Omarchy launches Command Modes through the user service manager. That
manager can lack the Intel graphics environment used by the compositor.
On a generic image the staged controller prefixes the host launcher with
`/run/command-os/bin/command-os-graphics --` when available. Keep this
wrapper with the controller. It selects the installed Crocus libraries
for that process without changing the global driver settings. See the
[physical Intel checks](../../../gaming/modes/checks/LINUX-SEAT.md).

If the desktop already selects a managed Intel package under
`/opt/command-os/desktop-mesa*/` through both Vulkan variables, the
controller rebuilds the package's seven graphics settings for Modes, Steam
and nested Gamescope. It passes the selected manifest through the Modes
callback because the Omarchy capsule reapplies the base graphics environment
on entry. Before changing workspaces the controller checks both manifests,
then the ELF class and machine of the HasVK, EGL, GLX, GBM, DRI backend
and Crocus files in both library directories. Missing or incompatible
files and conflicting selections stop the request. These checks cannot
prove which libraries Xwayland actually loads. No
package is selected by directory presence alone. This path leaves the KDE
compositor and the dedicated Gaming Mode service unchanged.

### Steam Big Picture at 800p

The complete Intel tree adds **Steam Big Picture (800p)** to the Omarchy app
menu. Exit Steam first. This entry starts a fresh client on the Steam workspace
in a fullscreen Wayland Gamescope window with a 1280×800 render target and a
30 FPS limit request. The internal panel keeps its native mode. Games started
inside that window share the same limit. Super + F10 keeps its existing native
route. Super + F11 returns to the previous workspace and leaves Steam running.

The 800p option requests maximum fan speed from the existing cooling service
while Gamescope runs. Exit Steam and Gamescope to release the request. The
controller refuses to switch workspaces if Steam already runs, cooling is
inactive or the request file or fan helper is missing. It uses the real Steam profile and update
policy. Check available disk space before a first installation or update.

The nested launcher supplies the Command GBM, EGL, GLX and Vulkan selections.
It requires Gamescope to publish both displays and answer on the Wayland
socket within 30 seconds. If startup stalls, the monitor terminates only its
child and allows two seconds for exit. A ready session has no time limit.

The [physical trial](../../../gaming/physical/STEAM-DESKTOP.md) used a
temporary profile, additional resource limits and a temperature guard. The
installed menu route and signed-in games still need testing after booting
the new tree.

## What is in `/run`

| Path | What it does |
| --- | --- |
| `systemd/system/command-seat.service.d/50-command-kde.conf` | **KDE Plasma becomes the default desktop.** The seat starts stock `kwin_wayland --drm` with `plasmashell` for `deck`, runtime folder `/run/command-kde` and socket `kde02`. If KDE fails, Omarchy starts. |
| `systemd/system/command-omarchy-console.service` | Omarchy on tty1, as the seat ran it before. Not enabled; started by the switch or when KDE fails. |
| `command-os/lib/switch-desktop`, `command-gaming-session`, `switch.env` | The Mac uses `command-seat.service`, eDP-1, `/dev/dri/card0` and Valve's `/usr/bin/gamescope`. Steam requests 1280×800 at 30 Hz. Standalone games retain 2560×1600. Both require the cooling service and hold a fan request for the session. |
| `systemd/system/command-desktop-switch@.service`, `command-gaming@.service` (+ `.d/50-macbook.conf`), `getty@tty2.service.d/` | The Pi's units, with drop-ins for `deck` and the `/run` paths. |
| `command-desktop-switch@{kde,omarchy}.service.d/40-target.conf` | [Check the next desktop](../../../gaming/pi5/sessions/switch/README.md#check-the-destination-before-closing-the-desktop) before the switch stops the current one. |
| `polkit-1/rules.d/60-command-desktop-switch.rules`, `61-command-game-quiet.rules` | `deck` may start only the five switch requests, and freeze or thaw only PackageKit (quiet mode). |
| `command-os/bin/command-play`, `command-game-quiet` | Full-screen games in Gaming Mode; desktop background work paused while a game runs. |
| `command-os/bin/command-fan-max` | The one fan tool. On the Mac it holds a shared lock on `/run/command-cooling.request` for the length of a test; the cooling service runs the fans at full speed meanwhile. |
| `command-os/lib/command-wifi-watchdog` + its unit, drop-in and `.wants` link | The one WiFi watchdog. On the Mac it watches the BCM4360 on `wl`: reload `wl`, then remove and rescan the PCI device. |
| `command-os/bin/command-os-session` + `usr-local-bin-command\x2dos\x2dsession.mount` | The Omarchy controller with the new `switch kde`, `omarchy`, `gaming-mode` and `back` entries, bound read-only over `/usr/local/bin/command-os-session` for this boot. |
| `command-os/bin/command-os-graphics` | Runs a command with `/opt/command-os/graphics/env.sh` (Mesa 26.3.2: Crocus, HasVK). |
| `environment.d/50-command-os.conf` | `/run/command-os/bin` on the PATH of user services. |

## Tests

From the repository root on Linux, use an existing private scratch directory in OUT.
The check uses inert cooling fixtures. No fan controller or desktop service runs.

```sh
g++ -std=c++20 -Wall -Wextra -Werror components/intel/macbookpro11/run/stage-desktop.cpp -o "$OUT/stage-desktop"
"$OUT/stage-desktop" "$OUT/boot" x86_64-linux-gnu-g++
g++ -std=c++20 -Dmain=early_main -c components/intel/src/early.cpp -o "$OUT/early.o"
g++ -std=c++20 components/intel/src/check-run.cpp "$OUT/early.o" -o "$OUT/check-run"
for layout in early late both plain; do
    root=$(mktemp -d)
    cp -a "$OUT/boot/command-run" "$root/"
    unshare -rmf "$OUT/check-run" "$root" "$layout" || exit 1
done
```

From this directory, the original base checks are still available.

```sh
bash test-stage-run.sh                               # any machine: stage and check the tree
CXX=x86_64-linux-gnu-g++ bash test-stage-run.sh      # Linux builder checks four static tools and verifies units
bash test-stage-run.sh "$OUT/amd64"                 # compare the packaged wrapper with the Intel image builder's output
bash ../../src/test-publish-run.sh                   # Linux: early.cpp's publishing step in a user and mount namespace
```

## Not verified on the Mac

The complete boot tree has not run on the MacBook. The
[physical desktop checks](../../../gaming/physical/STEAM-DESKTOP.md)
used the original HSW13 boot. The cooling request worked on that boot.
The following checks still need the new tree.

- Stock KDE Plasma on physical i915 with the new switch units. The VM reproduced
  a GBM loader failure when KWin inherited the private Mesa backend directory.
  KWin has a file capability and drops the corresponding library path. The
  revised unit clears private driver variables and selects the Plasma menu.
  Application wrappers can still request the private driver.
- Verify the physical seat accepts the switch as `deck`. The VM with
  polkit 127 read the runtime rules and accepted both desktop requests.
- The [private Gamescope candidate](../gamescope/README.md) handles an empty
  modifier list on Valve 3.16.30.2. The Pi patch uses a different selection loop.
  The Mac still uses the stock Gamescope. The candidate needs a native build
  and a private physical DRM test.
- VT switching between KWin on tty1 and Gamescope on tty2 on i915, the `wl` reload and PCI
  rescan, and the packaged `command-fan-max` wrapper during a real launch.
