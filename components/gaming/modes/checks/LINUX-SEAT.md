# Command Modes on Linux, 20 December 2026

## Physical observation before the candidate

These are read-only checks of the existing installations. Both active sessions reported
UID 1000, Wayland, seat0, VT1, active and unlocked. Both systems had Steam and Gamescope
installed. Neither had Steam or Gamescope running during the sample.

| Machine | SteamOS and kernel | Observed | Still open |
| --- | --- | --- | --- |
| Pi 5 | 0.5.11 build 20261201.6121205, 7.4.0-rc6-command-pi5-r28 | KWin and Plasma running, HDMI-A-2 enabled and listed by Wayland. Installed launcher reported the older single Steam row. Switch, Omarchy and Steam units loaded but inactive. | New launcher, real switches, Steam and return, input, audio. The operator reported a WirePlumber crash. No cause established here. |
| MacBookPro11,1 | 3.9.8 build 20261208.2, 7.4.0-rc7-command-hsw13 | Hyprland and Quickshell running on the original command-seat service, eDP-1 enabled and listed by Wayland. | No installed per-user launcher, F12 binding, separate Omarchy console, switch template or Steam session unit. KDE binaries present. Requires image and boot integration before physical qualification. |

The installed Pi launcher had SHA-256 `5c87e9d3d092baa95eac4e9ba89fc5d72a5bdf91849b4934bf0abc0ec17416ab`.
No session was changed, stopped or rebooted. The Intel VM's SSH listener was unavailable.
The M3 ran the macOS preview and the M5 hosted the isolated Debian 13 ARM64 builder.
Those are test hosts. The two hardware profiles are in [machines](../../machines).

## Offline candidate

| File | SHA-256 |
| --- | --- |
| Linux ARM64 command-modes | `501e8f659e674135ff1f0a46aa8ba589732bbf5b03f5e33adc581dfa7327b222` |
| Linux x86-64 command-modes | `0f44b4d83efcedb3158f989e0628826f0ef6e44bbbbf13bc69daebfe4109bf25` |
| Static Intel command-os-session | `de2e50c395c333d667e2c1241cca8970a00fc072c50dc7cde29fdda637d79745` |

Both Linux builds used GCC 14, C++20, -O2, -Wall -Wextra -Werror, SDL 2.32.4 and Cairo 1.18.4.
ARM64 ran natively. Intel used the x86-64 cross compiler and QEMU user emulation.
Each passed 61 app checks, 258 menu and session checks and 72 dummy SDL checks.
The SDL test reads controller events from a virtual pad, moves from Work to Play,
steps past Gaming Mode to Steam in a window and checks the launch request. It
simulates the return, reconnects with a new device ID and exits through Desktop.
Only the preview event loop runs. No process or VT switch is dispatched.
Both Play previews produced identical PNG bytes. The macOS CTest run passed all five
suites including the Rust updater and benchmark tests.

* The [four-session fixture](linux-seat.cpp) ran both binaries with KDE and Hyprland
  environments. It checked the Wayland socket, lock state, home, missing target service,
  missing Steam session and the Intel host launcher request. The service manager,
  login state and Steam executable are stand-ins. No real Steam client starts.
* The separate window test used Weston 14.0.2 with its X11 backend on Xvfb,
  kiosk shell and software graphics. With the same simulated session services,
  `--check-window` reported focused Wayland windows at 1280×800 in Work and Play
  in all four cases. An earlier incomplete graphics environment exited 139 and
  the inputless headless backend failed the focus check. The passing run supplied
  Mesa EGL, input and XKB data. This does not exercise KWin, Hyprland or physical GPUs.
* The desktop switch suite passed 46 cases with fake systemd, Steam and Gamescope.
  Machine settings passed 43 checks. The Pi session test passed the compositor IPC,
  Steam lifecycle, workspace return and cleanup using disposable clients.
* Intel staging passed 22 checks including static builds and unit verification.
  The offline Intel desktop adapter installed the x86-64 launcher script, F12 binding,
  application entries and desktop helpers in a disposable image root. The script
  passed Bash syntax checking and the three desktop files matched their source.

## Original Intel seat with a managed Mesa desktop, 21 December

The original disk uses `/usr/local/bin/command-os-session` and
`/usr/lib/command-os/omarchy`. Its wrapper binds the controller at
`/mnt/command-host/command-os-session`. The launcher recognizes both the
original direct Omarchy command and the managed Mesa command that supplies
the graphics environment before starting Hyprland. It rejects an unexpected
command or extra argument. The controller advertises runtime paths only when
the staged controller and Omarchy configuration are both present.

The Linux seat fixture passed for Pi and Intel on KDE and Omarchy. The Intel
test includes the Joint V command, removal of the staged helpers, a stale
pair of environment variables from an older controller, and rejection of
partial or unrelated overrides. It keeps the desktop Steam request available
and checks that the absent switch and Gaming Mode stay disabled. The 800p
entry refuses a missing startup monitor before changing workspaces. These
are isolated dispatch tests. The installed machine needs a separate trial.

## Repeat the seat fixture

Run in a disposable ARM64 Debian Linux builder with user namespaces, Bubblewrap,
GNU timeout and qemu-x86_64. Use a private working directory containing the source
paths below. Put the two launchers at `arm64/command-modes` and `amd64/command-modes`
and the static Intel controller at `amd64/command-os-session`. Copy each
architecture's `modes-tests` executable as `arm64/tests` and `amd64/tests`.
Extract the matching
SDL2 and Cairo runtime dependencies under each architecture directory. The AMD64
directory also needs its glibc loader, libc and libstdc++. The fixture expects
the Debian multiarch library paths. It runs in a separate filesystem without the
host session bus or network. The private PID namespace isolates the simulated
Steam process. The fixture checks the KDE client arguments, the Omarchy
workspace and the Intel controller with and without a running client. It also
checks the Intel 800p Gamescope arguments and requires that a running client
or missing cooling support prevents the workspace change.

```sh
g++ -std=c++20 -O2 -Wall -Wextra -Werror components/gaming/modes/checks/linux-seat.cpp -o seat-check
timeout 60 bwrap --unshare-user --uid 1000 --gid 1000 --unshare-pid --unshare-net --die-with-parent --clearenv \
  --ro-bind /usr/lib/aarch64-linux-gnu /usr/lib/aarch64-linux-gnu \
  --ro-bind /usr/lib/ld-linux-aarch64.so.1 /usr/lib/ld-linux-aarch64.so.1 \
  --symlink usr/lib /lib --dev /dev --proc /proc \
  --ro-bind /usr/bin/env /usr/bin/env \
  --ro-bind /usr/bin/false /usr/lib/command-os/omarchy/omarchy-session.lua \
  --dir /run --dir /sys --dir /home --dir /tmp \
  --ro-bind "$PWD" /test \
  --ro-bind /usr/bin/timeout /usr/bin/timeout \
  --ro-bind /usr/bin/qemu-x86_64 /usr/bin/qemu-x86_64 \
  --ro-bind "$PWD/seat-check" /usr/bin/systemctl \
  --ro-bind "$PWD/seat-check" /usr/bin/loginctl \
  --ro-bind "$PWD/seat-check" /usr/bin/systemd-run \
  --ro-bind /bin/sh /bin/sh --ro-bind "$PWD/seat-check" /usr/bin/hyprctl \
  --ro-bind "$PWD/seat-check" /usr/bin/steam \
  --ro-bind "$PWD/seat-check" /usr/local/bin/command-os-gpu-client \
  --ro-bind "$PWD/seat-check" /usr/bin/command-omarchy-session \
  --ro-bind "$PWD/seat-check" /usr/local/bin/command-os-session \
  --ro-bind /usr/bin/false /usr/local/bin/command-os-steam \
  --dir /run/command-os/bin \
  --chdir /test /test/seat-check
```

## Follow-up checks

Both Linux updaters passed 11 tests, refused the opposite architecture and
activated and deactivated the matching launcher in a disposable store.
Both [audio checks](../../../../tests/audio-check.rs) passed four unit tests.
The [Pi fixture](../../pi5/audio) reproduced the stock WirePlumber crash on
an output change in all three final trials. The Pi user profile passed all
three isolated playbacks. On the physical board a temporary manager with the
same profile restored the real HDMI route and completed a one-second silent
stream. The first trial preserved the failed service state. The subsequent
retained profile and normal service start are recorded below.

On the physical Intel machine at 17:52 UTC, PipeWire, Pulse and WirePlumber
were active with zero restarts. The default sink matched on both APIs at
volume 0.55. The installed Omarchy launcher accepts both boot overrides.
The new [Intel boot staging](../../../intel/macbookpro11/run) passed its
35-file manifest, 22 base checks and four additional mount layouts with
inert cooling fixtures. The existing Intel boot still runs the original seat.
The separate Intel candidate trial timed out at the shared lock after 480 seconds
before staging or playback. The hardware was handed back for boot testing.

## Intel temporary KDE session at 18:23 UTC

The Highwater operator ran Plasma on tty3 on the original HSW13 boot. The host
log shows Command OS Intel SteamOS 3.9.8, plasmashell and an active temporary unit.
Gamescope 3.16.30.2 initialized its nested Wayland backend. The game reported
the Iris 5100 and drew 65 of 65 frames at 1920×1080, averaging 4.057 FPS. The
log also records a V-Sync fallback, a missing FIFO protocol and a cursor warning.
This exercise does not establish smooth playback, controller behavior, the
boot-time switch or the DRM Gaming Mode path.

Handback at 18:24:55 UTC recorded tty1 and the original active seat. The next
scratch launcher check acquired the lock and exited before staging because its
preflight required the KDE runtime directory to be absent. The operators
confirmed inactive KDE with empty runtime subdirectories left over. No cleanup
of those directories was attempted. For a read-only desktop check, verify the
foreground VT, login, active services, compositor and socket together. Keep the
production switcher's portal cleanup and fallback checks intact.

| Highwater operator record | SHA-256 |
| --- | --- |
| v2bench.host | `638627f574a6acd0cb60a3a77dd301cd1c31ed6460a5c23c61fb02267c65252a` |
| v2bench.display | `d8f84baa28d56547bac08211a4a9f56b8fb9d7f473ae607f8bbd18c3c2d93517` |
| v2bench.log | `32c88bc5ef2afee50f75b9556fcf4d536c5a9204924218841927fe6b10746295` |
| handback-v2.txt | `37c385580e743c125ef47e4ed319f57ea7fe220c51d00031b19609bd91afca9b` |

## Pi 5 desktop round trip at 18:35–18:36 UTC

On boot `9e1bf80a` the installed switch units took tty1 from KDE to Omarchy
and back. The checks used the ARM64 launcher above from temporary storage.
The installed launcher stayed unchanged. No open user applications were found.
The [idle helper](../../../../tests/desktop-idle.cpp) confirmed both seats idle
and the Hyprland client list empty before leaving Omarchy.

| Active desktop on HDMI-A-2 | Focused Work and Play windows | Service and audio checks |
| --- | --- | --- |
| Initial Plasma | 1200×720 | Switch to Omarchy, Gaming Mode and Steam in a window available. Silent playback passed after the [audio fix](../../pi5/audio). |
| Omarchy, Hyprland PID 152604 | 1868×1056 | Switch to KDE and Gaming Mode available. KDE app rows disabled by design. Default ALSA and Pulse routes matched. |
| Restored Plasma | 1200×720 | Both switch units reported success. Omarchy inactive, only kde02 listening among the checked display sockets. Second silent playback passed. |

Both SSH calls exited 255 during transitions. Their cause is unresolved.
Each follow-up reacquired all reservations and rechecked identity, VT,
session and service state. Stale Hyprland socket paths remained after exit.
The final check completed at 18:36:28 UTC with temporary storage cleared,
locks closed and WirePlumber still running without restarts. Only the
approved user audio profile was retained. This exercised the switch units
directly. The launcher checks did not dispatch Steam, games or menu actions.

| Local record | SHA-256 |
| --- | --- |
| pi-round-trip2.log | `1db99ff19c8407f50b19c49cc1ba4df622b8c493acb3739cb95ae18fae5d656c` |
| pi-return1.log | `ae8e6c7fc52fba0060dc70506f49cdf40833b6f5063ce517a35151c2b8c8be86` |
| pi-round-final.log | `ca1851e5f545b89d3fd5b88d79ddc7e491e6ea83c11edb72993a5e69835162d3` |

## Omarchy Steam workspace follow-up

The first physical Pi launcher test above found the Steam window row disabled
in Omarchy. This later build routes that row to the Steam workspace. Tests
exercise the actual child arguments against stand-ins inside Bubblewrap.
They cover the original and staged Intel services, missing display endpoints,
invalid Hyprland signatures, locked sessions and old socket paths left by an
exited compositor. The Intel controller passes the display to the host
launcher only when the compositor and Xwayland sockets belong to the user.

| Updated binary or manifest | SHA-256 |
| --- | --- |
| ARM64 launcher | `0cecc6c88160a7ff9fc0d801e9da04d2f0bc9f564253d70b106f6a651f876fcd` |
| Intel launcher | `80fb8025837e620a17beefb29b1ced7471a4bbc43f661e450315b3e41593fb60` |
| Intel controller | `1a08633611bab11e9240cf9ffd7f38839066deddaebaf7d01465956703baa143` |
| Intel runtime manifest | `03c44ef229fb741b384686cb86d2f21a013cc805ce6328725c10fd8d7b7e23d4` |

Each Linux build passed 61 app checks, 262 menu checks and 72 SDL checks.
All four simulated seats passed. The Intel runtime tree passed 22 staging
checks, four publishing checks and four mount layouts. The macOS build
passed five CTest suites. These fixtures do not open the real Steam client.

## Intel Omarchy on the original HSW13 boot

At 18:48 UTC the physical Mac ran the Intel launcher from `768c0b09014`
under the shared hardware lock. The updater staged, selected and deselected
the exact executable in a private temporary store. The active desktop remained
the original Omarchy session. PipeWire, Pulse and WirePlumber showed zero
restarts. The default analog ALSA sink on front:1 matched Pulse at volume
0.55 and completed a one-second silent stereo stream.

The launcher recognized the original Omarchy service and disabled the absent
KDE switch and Gaming Mode. Work and Play painted at 2512×1500 with focus.
The default graphics environment warned that Crocus was missing. A second
test used the installed Command OS graphics environment. EGL 1.5 reported
the Iris 5100 for core, compatibility and ES profiles. Both windows passed
without the driver warning. Xwayland provided X0 and X0_ socket entries.
Only X0 matches the numeric display. With that display and the active
Hyprland instance the launcher reported Steam library available.
The test did not dispatch the client.

The updated controller uses the same graphics wrapper as KDE. The simulated
seat fixture checked the wrapper arguments and the fallback on systems without
the wrapper. The rebuilt 35-file tree passed 22 staging checks and all four
mount layouts. Both launcher binaries also passed focused Work and Play tests
on Weston at 1280×800. The first emulated Intel run exited 139 with incomplete
GL libraries. Supplying GL, GLX and GLES libraries resolved it. The test
compositor ran without window decoration plugins.

At 18:52 UTC a final guarded check on the physical Mac ran the exact
staged wrapper and launcher from temporary storage. The EGL probe selected
the Iris 5100 and the launcher passed both focus checks without warnings.
The original Hyprland PID, session 1, tty1 and cooling service remained
in place. Scratch files were removed. The boot-time controller and F12
binding were not installed on this machine.

| Updated artifact or record | SHA-256 |
| --- | --- |
| Intel controller with graphics wrapper | `d3c5921e94e66c40379e134e0c78741858836b6475696beb01cde9ead708d12e` |
| Intel runtime manifest with graphics wrapper | `72b5e578d03572ce85984434b149f8ded830f7db1536203da68170beecf8d00a` |
| intel-workspace.log | `599253186f8b8f3a344ea5ff65b74bc3f232915de2c681283e5b9f1e680109b1` |
| intel-workspace-driver.log | `6f82d3dd4dc615ede440ff6cd4b25a1a5a89cdd0488421d00cfa3afb965bc7cd` |
| intel-wrapper.log | `79efb15d52d39334486fcd00450d105ff77c3a71c3b6fd519a295d3aa6d3d3f0` |
| window2.log | `70962b6f9338d34fdd8b546c5242f5eaf4d2b64173542a015c6ba2e4e9f07016` |

## Physical checks remaining

See the [Steam desktop trials](../../physical/STEAM-DESKTOP.md) for the
signed-out client, Big Picture, thermal limits and the follow-up launch routes.

Use the machine-specific KDE entry and launcher with the existing per-user updater.
Intel also needs the [boot tree](../../../intel/macbookpro11/run) and matching
[Omarchy integration](../../../intel/src/desktop.cpp). A new launcher alone cannot
replace the legacy Intel seat. Preserve the current boot and user release for rollback.
Use the hardware owner's release window. Check WirePlumber and actual audio output
before and after the trip. Save work before switching full desktops, which closes
their windows. Check KDE → Omarchy → KDE, Steam library and Big Picture shortcuts,
Gaming Mode from each desktop, and the original desktop and open test window on return.
Record actual gamepad reconnect and sound. The older controller journey expects
`Play/Steam Gaming Mode` in row zero and will refuse this catalog. Do not bypass its
guard. Row zero now dispatches the real Gaming Mode service.
