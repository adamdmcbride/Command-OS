# Desktop journey tests

## Current launcher and audio

The controller script below is for the older Pi launcher. Its row-zero guard intentionally
refuses the new Gaming Mode entry, which can change the foreground console. Never override
that guard. The current [seat tests](../components/gaming/modes/checks/LINUX-SEAT.md)
exercise both architectures without dispatching a switch. See the
[physical Steam trials](../components/gaming/physical/STEAM-DESKTOP.md) for
the read-only Xwayland observer and signed-out Big Picture checks.

Run the [audio check](audio-check.rs) as the UID 1000 desktop user from the host.
First verify that pipewire, pipewire-pulse and wireplumber user services are running.
If any is down, record its result and restart count and stop. Contacting its socket
could activate it. Capture the default before and after each desktop trip.

```sh
rustc --edition 2021 -D warnings --test tests/audio-check.rs -o "$OUT/audio-tests"
"$OUT/audio-tests"
rustc --edition 2021 -D warnings -O tests/audio-check.rs -o "$OUT/audio-check"
"$OUT/audio-check"
"$OUT/audio-check" --stream
```

The two APIs must agree on an unmuted ALSA or Bluetooth sink. The optional stream
sends one second of stereo silence to the selected PipeWire serial and rechecks
the route afterwards. Virtual or unfamiliar routes require separate verification.
Listen for actual game sound separately. This test never changes volume or output.

On Pi 5 use `audio-check --connected-hdmi` to resolve a single active DRM
connector to its VC4 card by name. It checks the port's stereo 48 kHz LPCM
descriptor and existing physical default. Add `--stream` only during an
audio window. The tool repeats discovery around playback. A dummy sink or
missing route still fails. It cannot select a profile or restart a service.

For a manual HDMI check, match the physical ALSA card before accepting a
stream. Find the connected card using `/proc/asound/cards` and the monitor's
audio descriptors in `/proc/asound/card*/eld*`. On the tested Pi the second
connector used ALSA card 1. Run `audio-check --hdmi 1` to check the existing
route, and `audio-check --hdmi 1 --stream` for a silent playback test during an
audio window. This requires an ALSA PCM sink with `api.alsa.path` equal to
`hdmi:1` or `hdmi:1,0`. Bluetooth, analog audio and the other HDMI connector
cannot satisfy this check. Recheck the card number on each machine and boot.

## Legacy Pi journeys

Two end-to-end acceptance tests for the Pi 5's two desktops, KDE Plasma and Omarchy.
They come from Codex's Dec 15 acceptance test: one project shared between the desktops, and a trip through Command Modes using only a controller.
Each test prints one line, `PASS <test>: …` or `FAIL <test>: …`, listing every check with its reason and the log path.

| Test | What it covers |
| --- | --- |
| [`same-project.sh`](same-project.sh) | One project folder used from KDE and from Omarchy across the real desktop switch, with nothing lost |
| [`controller-journey.sh`](controller-journey.sh) | Command Modes driven by a virtual gamepad: Play, a game entry, exit, unplug, replug, Desktop |

## Running them

Copy `tests/` to the Pi and run the tests as `steamos`, with KDE Plasma on the screen and nothing else using the GPU:

```sh
tests/same-project.sh --detach          # prints the log path; its last line is the verdict
tests/controller-journey.sh --detach
```

`--detach` keeps a test running if SSH drops. The Pi's WiFi once went silent during switch testing on 18 December. Without `--detach` a test runs in the foreground and prints its verdict to stdout. Progress goes to stderr and the log.
Each log is `/tmp/<test>-log-XXXXXX` and is kept as evidence.
The exit status is 0 only for PASS.

Run the tests one at a time. Both refuse to start if:

- KDE Plasma is not on the screen;
- a desktop switch is in progress;
- a GPU test is running. These match `kwin_wayland --virtual`, `claude-combined` or `gpu-turn`. Override the pattern with `JOURNEY_BUSY_PATTERN` or skip the guard with `JOURNEY_ALLOW_BUSY=1`.

`same-project.sh` also refuses if KDE has open apps beyond the bare session. The real switcher closes every KDE window. Set `JOURNEY_ACCEPT_KDE_CLOSE=1` to accept that.
`controller-journey.sh` refuses if Command Modes is already open or Work (`command-kde-inner.service`) is not idle.

Offline check, on any machine:

```sh
python3 -I tests/lib/virtual-pad.py --self-test
bash -n tests/same-project.sh tests/controller-journey.sh tests/lib/journey.sh   # bash 5
bash components/gaming/machines/test-machines.sh   # bash 5: the machine settings and their journey names
```

## Safety

- **Files.** The tests touch only their own throwaway folders: `~/Documents/claude-journey-<8 random>/` (shared with Omarchy) and `/tmp/claude-journey-XXXXXX`, or `/tmp/claude-journey-pad-XXXXXX` for the controller test. Cleanup removes a folder only if its path matches that exact pattern, it is a real directory and the test user owns it. The logs stay.
- **Processes.** The tests stop only processes they started, by PID. These are nano in a private tmux server, the lock holder, `inotifywait`, the launcher and the pad helper.
- **Input devices.** The only device is the uinput pad. It is destroyed on `quit`, on `unplug`, and by the kernel when the helper exits for any reason.
- **Restoring the desktop.** Both tests record the starting desktop. An exit trap switches back to KDE if the test stopped elsewhere.
- **Timeouts.** Every wait and external command has a deadline of 60 s or less (`wait_for`, `step` in [`lib/journey.sh`](lib/journey.sh)). A failed step ends the test through the same cleanup.
- **Steam never starts.** The controller test binds a dummy game over Steam's launcher path inside the launcher's own mount namespace. The real file is never written. Before exec, a wrapper inside that namespace checks with `cmp` that the path is the dummy, and refuses with status 97 otherwise.

## `same-project.sh`: what each check proves

The test makes `notes.txt` (saved) and `draft.txt` in the throwaway project. It opens `draft.txt` in GNU nano inside a private tmux and types a line without saving. It holds an exclusive `flock` on `notes.lock` and starts a host `inotifywait` on the folder.

The real switcher **closes every KDE window**: `switch-desktop` stops `command-kde-console.service`, and Command Modes warns "KDE windows close". An unsaved draft inside a KDE app would be lost by design. So the test holds its unsaved draft in the user's login scope, outside the desktop's session scope. That is the only place unsaved work survives a switch.

| Check | Proves |
| --- | --- |
| `start-kde` | KDE on screen and ready (`kde02` socket, plasmashell in the KDE session scope), no other test, no extra KDE apps |
| `kde-side` | Saved file written, unsaved line visible in nano and not on disk, lock taken |
| `switch-omarchy` | `command-desktop-switch@omarchy.service` (as Command Modes starts it) brought Omarchy up: console active, `command-os-session status` reports `display_ready` with a compositor PID, and the switch unit finished with `Result=success` |
| `capsule` | The commands ran inside `command-omarchy-session --run`: the Omarchy root (`/usr/share/omarchy`) and the guest home `/home/steamos` |
| `same-folder` | The capsule's `~/Documents/claude-journey-…` has the same device:inode as the host folder. It is the shared bind, not a copy |
| `capsule-owner`, `capsule-create` | Inside the capsule, KDE's file is `1000:1000:600`. A file created in Omarchy is owned by `steamos` on the host, not by an overflow UID |
| `capsule-read` | Omarchy reads KDE's saved line |
| `unsaved-private` | Omarchy sees only the saved draft. KDE's unsaved line never reached the disk |
| `lock-shared` | KDE's `flock` is honoured inside the capsule (`flock -n` fails) |
| `capsule-edit` | Omarchy edits the file in place (append) |
| `live-capsule` (warn only) | Through `nsenter` into the running Hyprland's user and mount namespaces, the live desktop sees the same edit. This is a warning, not a failure, because joining may be refused |
| `watcher` | Host `inotifywait` saw `MODIFY notes.txt` and `CREATE omarchy-new.txt` from Omarchy |
| `host-owner`, `same-bytes` | On the host the file is still `steamos`, mode 600, the same inode, and byte-identical (SHA-256) to what the capsule saw |
| `switch-kde` | `command-desktop-switch@kde.service` brought KDE back, with Plasma ready |
| `unsaved-held` | The same nano PID is alive and still shows the unsaved line |
| `lock-holder` | The lock survived both switches |
| `kde-sees-edit` | `notes.txt` is exactly KDE's line followed by Omarchy's line |
| `draft-saved` | Ctrl-S then Ctrl-X saved exactly the unsaved line plus `draft-v1`, and nano exited |
| `cleanup` | The project folder is gone |

The test does not cover Omarchy's own default umask (the capsule inherits the test's 077), KDE apps such as Kate or Dolphin (none qualifies on the Pi), or audio and display continuity.

## `controller-journey.sh`: what each check proves

The test creates a virtual Xbox 360-layout pad with [`lib/virtual-pad.py`](lib/virtual-pad.py), which uses raw uinput ioctls and needs no `evdev` module. It starts the installed Command Modes on the KDE Wayland display, with plasmashell's session environment, inside `bwrap` so that Play's first row runs a dummy game. Command Modes reports its state on stderr: `Command Modes Play child N started|returned clean`, `Command Modes return mode=M row=R` and `--check-desktop`. Its open file descriptors show when it holds the pad. `kdotool` is not installed, and the qdbus6 KWin API has no active-window query, so input focus is proven by behaviour: Command Modes acts on a button only when its window has input focus (`SDL_WINDOW_INPUT_FOCUS` in `main.cpp`).

Only A, B, LB and RB are pressed, and A is never sent twice without a verified result. Command Modes starts at Desktop, row 0. One LB wraps to Play. One RB from Play wraps to Desktop. One lost tap therefore leaves Desktop's "Return to desktop", where A only closes Command Modes, or Play's dummy row. Work's "Switch to Omarchy" row is never one tap away, and it would also need a second, confirming A.

| Check | Proves |
| --- | --- |
| `start-kde` | KDE on screen, Work idle, Command Modes not running, uinput writable |
| `pad` (`pad-udev` warn) | The uinput pad exists, and udev tagged it `ID_INPUT_JOYSTICK=1` |
| `route` | `--check-desktop` in the same namespace reports the KDE desktop, the expected catalog order (three modes; Desktop row 0 "Return to desktop"; Play row 0 "Steam Gaming Mode"), and the dummy Play entry as available |
| `launcher-pad` | Command Modes opened this pad's event node |
| `open-play` | LB, A opened Play and started its first entry |
| `released` | While the game runs, Command Modes logged the child and holds no `/dev/input` device. SDL and the controller are released |
| `game-exit` | The game's normal exit returned `clean`, and the menu came back on Play |
| `pad-after-play` | The new menu window reopened the pad |
| `unplug` | Destroying the device removed its node, and Command Modes let it go |
| `replug` | A new device (new node) was opened by the running Command Modes |
| `focus` | A on the replugged pad started Play again. The returned window has input focus, and the new pad drives it |
| `game-exit-2` | Second clean return |
| `desktop` | RB, A chose Desktop's "Return to desktop". Command Modes exited with status 0 after exactly two game starts |
| `kde-intact` | KDE is still on screen. Omarchy and Work are idle |
| `pad-removed` | The virtual pad is gone at the end |

The test does not cover a physical controller, the Steam or Planetary launchers themselves, Steam Input, the Work and Omarchy rows, or audio.

## Confirm compositor idle before switching desktops

Build [desktop-idle.cpp](desktop-idle.cpp) in a disposable Linux directory
with the Wayland client development files and staging protocols installed.
Use the active desktop's Wayland environment. The tool observes idle events
without reading input. It does not switch sessions or request a lock.

```sh
xml=/usr/share/wayland-protocols/staging/ext-idle-notify/ext-idle-notify-v1.xml
wayland-scanner client-header "$xml" idle-client.h
wayland-scanner private-code "$xml" protocol.c
cc -c protocol.c -o protocol.o
g++ -std=c++20 -O1 -Wall -Wextra -Werror desktop-idle.cpp protocol.o -lwayland-client -o idle
# KDE, with the separate KDE application checks
timeout 18 ./idle
# Omarchy, using the active compositor's IPC socket and seat controller PID
timeout 18 ./idle "$hypr_socket" "$compositor_pid"
```

Require exit zero. The seat must report at least 12 seconds idle. Omarchy
also requires a matching IPC peer and an empty client list. A timeout,
ambiguous seat, resumed activity or unverified client state blocks a switch.
Check ownership, exclusive reservations, unlocked foreground session, user
processes and app scopes separately. Idle alone cannot rule out unsaved work.
Recheck the active desktop after each transition, even if SSH disconnects.

For a supervised startup test on an already unlocked desktop, a long idle
period can put the screensaver just seconds away. Use the additional
check immediately before launch while the operator is present.

```bash
timeout 50 ./idle --fresh "$hypr_socket" "$compositor_pid"
```

Let the seat idle for a second. Within 30 seconds the operator should
move the pointer once, then leave it still for at least 13 seconds.
The probe requires a compositor idle and resume pair, then a new
12.25-second notification after at least 12 seconds on its own clock.
It reads no key or pointer data. It cannot distinguish who resumed the
seat, predict the next lock or establish permission to launch anything.
Recheck the foreground session, idle animation, lock state, client list
and machine health. Abort on changes throughout the trial.

To test both paths offline, use the build directory above with
`desktop-idle-test.cpp` and the Wayland server development files.
Each case uses a private socketpair with a synthetic compositor. No
desktop or input device is needed. The timeout case takes 30 seconds.

```bash
wayland-scanner server-header "$xml" idle-server.h
g++ -std=c++20 -O1 -Wall -Wextra -Werror desktop-idle-test.cpp protocol.o -lwayland-server -o server
timeout 43 ./server ./idle --fresh
```

The nine cases cover ordinary idle, a fresh resume followed by idle,
missing and multiple seats, reversed events, duplicate idle, activity
during the final check, premature idle and a seat that never resumes.

## What the tests rely on

Checked read-only on the Pi on 18 December 2026 (r26, kernel 7.4.0-rc6), as `steamos`:

| Need | Found |
| --- | --- |
| Python without `evdev` | `/usr/bin/python3` 3.14.3. `import evdev` fails, so the helper uses `fcntl.ioctl` and `struct` |
| uinput access | `/dev/uinput` `crw-rw-r--+ root input` with ACL `user:steamos:rw-`. `steamos` is in `input` |
| uinput ABI | `/usr/include/linux/uinput.h` defines `UI_DEV_SETUP` and `UI_ABS_SETUP`. `struct input_event` is 24 bytes. The helper's self-test passed on the Pi and the Mac |
| SDL | `sdl2-compat 2.32.64` on `sdl3 3.4.2`. Command Modes links `libSDL2-2.0.so.0` |
| Watcher | `/usr/bin/inotifywait` 4.23.9.0 |
| Editor holder | `/usr/bin/nano` 8.7.1, `/usr/bin/tmux` 3.6a, terminfo `tmux-256color` |
| Locks and namespaces | `flock` and `nsenter` (util-linux 2.41.3), `/usr/bin/bwrap`, `setpriv`, `max_user_namespaces` 63833 |
| Desktop query | `qdbus6` (no `qdbus`, no `kdotool`), `loginctl`, `busctl`, `systemctl` |
| Switcher | `/usr/local/lib/command-os/switch-desktop`, both `command-desktop-switch@{kde,omarchy}.service` loaded |
| Omarchy | `/usr/bin/command-omarchy-session`, `/usr/local/bin/command-os-session`, and the Omarchy root with bash, stat, flock and sha256sum |
| Command Modes | `~/.local/share/command-modes/current/command-modes` → release `20261218.2`. Its strings contain the log lines above |
| Play row 0 | `~/.local/share/command-gaming-mode/command-gaming-mode` exists. `command-battle` (Command Game) is absent |

## On the MacBook (Intel)

The tests take every machine-specific value from the machine settings in
[`components/gaming/machines/`](../components/gaming/machines/), which the speed comparison also uses.
`lib/journey.sh` loads them from `lib/machines/` (a copy) or from `../components/gaming/machines`.
`COMMAND_MACHINE=pi5|macbookpro11` picks the file. Without it, the lib reads
`/sys/class/dmi/id/product_name` or `/proc/device-tree/model`. Without a settings file the lib uses
its built-in Pi values. `pi5.env` gives exactly those, which `test-machines.sh` checks.

On the MacBookPro11,1 the tests run as `deck` on x86_64, with these settings:

* the KDE console `command-seat.service` and its socket `/run/command-kde/kde02`
* `/run/command-os/bin` first on the path, and `command-os-session` there
* Command Modes and the Play entry under `/home/deck/.local/share`
* the capsule home `/home/deck`

Work is not installed, so the "Work idle" condition holds by itself. Copy the settings with the tests:

```sh
tar cf - tests -C components/gaming machines | ssh command-mbp 'mkdir -p ~/claude-mbp && tar xf - -C ~/claude-mbp &&
  mv ~/claude-mbp/machines ~/claude-mbp/tests/lib/ && ~/claude-mbp/tests/same-project.sh --detach'
```

**Not run on the MacBook.** Only the offline checks above have run. These are assumptions to check on the Mac:

* the KDE socket name `kde02` and `command-os-session` in `/run/command-os/bin`
* `KDE_BASE_EXTRA` empty: the MacBook's bare KDE session has the same processes as the Pi's
  (`guard_kde_windows`)
* Command Modes' catalog order, which the controller test expects: Desktop, Play, Work
* `/dev/uinput` writable for `deck`
