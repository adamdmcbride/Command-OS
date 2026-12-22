# Game quiet mode

`command-game-quiet` pauses desktop background work that a game does not need
and resumes exactly that work when the game exits. It is a C++20 program with
no dependencies. Nothing calls it unless it is installed at
`/usr/local/bin/command-game-quiet`.

```sh
command-game-quiet start [--watch PID] [--dry-run]   # pause; with --watch, resume when PID exits
command-game-quiet stop [--holder PID]               # resume what start paused
command-game-quiet run -- GAME [ARGS...]             # start, run the game, stop
command-game-quiet reconcile                         # resume if every recorded game has exited
command-game-quiet status                            # print the state file, or "not paused"
```

## What is paused

The list is fixed in the source, in this order. `stop` resumes in reverse
order, so the activity daemon resumes before the clients that call it.

| Work | systemd unit (`freeze`) | Process in the KDE login scope (`SIGSTOP`) |
| --- | --- | --- |
| Discover update notifier | `app-org.kde.discover.notifier@autostart.service` | `DiscoverNotifier` |
| Baloo file indexer | `kde-baloo.service`, `app-baloo_file@autostart.service` | `baloo_file`, `baloo_file_extractor` |
| Baloo search runner | `plasma-baloorunner.service` | `baloorunner` |
| KRunner | `plasma-krunner.service` | `krunner` |
| Calendar reminders | `app-org.kde.kalendarac@autostart.service` | `kalendarac` |
| System monitor daemon | `plasma-ksystemstats.service` | `ksystemstats` |
| GNOME indexers, if installed | `localsearch-3.service`, `tracker-miner-fs-3.service` | |
| PackageKit update checks | system `packagekit.service` | |
| Omarchy inside KDE (Hyprland nested in KWin) | system `command-kde-inner.service` | |
| KDE activity manager | `plasma-kactivitymanagerd.service` | `kactivitymanagerd` |

Units are paused only when they are loaded, active and not already frozen.
Units somebody else froze stay frozen after `stop`. The Omarchy unit is
paused only when the game PID is known (`--watch` or `run`) and the game is
not inside it. No unit is frozen if it contains the game, this program or
its caller.

Add entries to `~/.config/command-game-quiet/extra`, one per line, such as
`user foo.service`, `system bar.service` or `proc baz`. Extra system units also
need the game PID. The never-pause rule below also applies to these entries.

### Never paused

A name is refused, even from the extra list, if it contains any of these
strings: pipewire, wireplumber, pulseaudio, kwin, dbus, NetworkManager,
wpa_supplicant, iwd, connman, bluetooth, bluez, obex, kded, ksecretd, kwallet,
secret, xdg-desktop-portal, xdg-document-portal, xdg-permission-store, polkit,
kglobalaccel, ksmserver, maliit, ibus, fcitx, inputplumber, Xwayland, Hyprland,
gamescope, steam, konsole, yakuake, terminal, ghostty, alacritty, kitty, foot,
kate, kwrite, nano, vim, emacs, code, dolphin, systemd, sshd, login,
command-kde-console, command-seat (the MacBook's KDE), command-omarchy-console, command-modes or
command-game-quiet. `kded6` is excluded on purpose: it hosts Plasma's network
secret agent and display configuration. `plasmashell` is not on the default
list. It holds notifications and the panel. Measure it before adding it
through the extra file.

## How it pauses

**User units** are frozen with `systemctl --user freeze`, which uses the
cgroup v2 freezer. The Pi runs systemd 257. The KDE console sets
`XDG_RUNTIME_DIR=/run/command-kde` and starts a private session bus with
`dbus-run-session`. For user units, the program therefore calls `systemctl`
with `XDG_RUNTIME_DIR=/run/user/UID` and without `DBUS_SESSION_BUS_ADDRESS`.
Otherwise it would reach the private KDE bus instead of the user manager.

**The KDE console's own daemons** need the second mechanism. A read-only look
at the live Pi on 2026-12-18 found `command-kde-console.service` running
Plasma without its systemd startup. `kwin_wayland`, `plasmashell`,
`kactivitymanagerd`, `kded6` and `ksecretd` all share one login scope,
`/user.slice/user-1000.slice/session-30.scope`. Every `plasma-*.service` user
unit was inactive. Freezing that scope would also freeze kwin, and a desktop
user cannot move processes out of it. For the exact process names in the
table, the program therefore sends `SIGSTOP` and later `SIGCONT`. The rules
are strict:

- the process must belong to this user and be in a `session-*.scope`, not in a
  user unit;
- its name must match exactly;
- it must not be already stopped, and it must not be the game, this program or
  its caller;
- the program records its PID and kernel start time, and `SIGCONT` is sent
  only if both still match.

The cleaner long-term step is to start Plasma in the KDE console with its
systemd startup. Its daemons then become the `plasma-*` user units in the
table, and the fallback finds nothing to stop.

**System units** (`packagekit.service`, `command-kde-inner.service`) are frozen
with `systemctl --no-ask-password freeze`. Install
[61-command-game-quiet.rules](61-command-game-quiet.rules). It lets the
`steamos` account freeze and thaw only those two units. Without the rule, the
freeze is refused and recorded as failed, and the game still starts.

## Crash safety

The state is in `/run/user/UID/command-game-quiet/state`, beside the user
manager it describes. A file lock serializes every command.

- **Write before acting.** Each unit or process is appended to the state file
  and fsynced before it is frozen or stopped. A crash at any point leaves a
  record of everything that might be paused. A record for something that was
  never paused costs one harmless thaw.
- **`start` is idempotent.** A second `start` pauses nothing new. After a
  crashed `start`, it finishes the list without pausing anything twice.
- **`stop` is idempotent.** It thaws everything recorded, in reverse order. It
  deletes the state only after every thaw has been tried. A second `stop`
  finds nothing to do. A failed freeze is never thawed.
- **Game exit.** `start --watch PID` and `run` leave a detached watcher. It
  waits on a pidfd on Linux or kqueue on macOS, without polling, and runs
  `stop` when the game exits. On SIGTERM or SIGHUP, as at desktop logout, it
  also runs `stop` first. The watcher records its PID in the state file.
- **More than one game.** Each `--watch` PID is recorded as a holder.
  `stop --holder PID` resumes only when no other recorded game is still
  alive. A plain `stop` always resumes everything.
- **Lost watcher.** Only SIGKILL defeats the watcher. `reconcile` resumes
  everything when every recorded game has exited.
- **`run` holds the game at a pipe until quiet mode is on.** The game
  therefore loads on a quiet desktop. If `run` dies first, the closed pipe
  still releases the game.

## Hooks

| Where games start | Hook |
| --- | --- |
| Command Modes Play ([session.cpp](../modes/session.cpp)) | **Wired.** After the game launcher starts, `play()` calls `command-game-quiet start --watch <pid>`. After it returns, `play()` calls `stop --holder <pid>`. Both calls go through the launcher's bounded `query()` and are skipped if the tool is missing. |
| [command-os-pi-game](../overlay/usr/local/bin/command-os-pi-game) | **Wired.** The client command becomes `command-game-quiet run -- <client>` when the tool is installed. `run` forwards SIGTERM, so the wrapper's `stop()` still ends the client. |
| A Steam game | Launch option: `/usr/local/bin/command-game-quiet run -- %command%` |
| A desktop icon | `Exec=/usr/local/bin/command-game-quiet run -- <game command>` |
| The MacBookPro11,1 | **Wired the same way.** The boot file puts the tool at `/run/command-os/bin/command-game-quiet` ([intel/macbookpro11/run](../../intel/macbookpro11/run)). `command-play` looks for it beside itself, Command Modes looks in `/usr/local/bin` then `/run/command-os/bin`, and the Gaming Mode session reads its path from `switch.env`. The polkit rule names `deck`. Steam launch option there: `/run/command-os/bin/command-game-quiet run -- %command%`. |
| [command-os-session](../overlay/usr/local/bin/command-os-session) | **Not wired.** It starts the Steam client and Big Picture, which stay open as a desktop. Quieting for the whole Steam session would pause the desktop while no game runs. Use the Steam launch option per game instead. |

When the Modes launcher starts Steam while Steam is already running, the
launcher only passes a link and returns immediately. Quiet mode then ends at
once. Use the Steam launch option for those games.

## Paused on the Pi today

On 2026-12-18 the Pi showed the following through read-only
`systemctl --user list-units`, `systemctl is-active` and `/proc`. Its GPU test
was running then.

- `kactivitymanagerd` (PID 9955 in `session-30.scope`) would be stopped by
  the process fallback.
- None of the user units in the table was active. Baloo, KRunner, the Discover
  notifier and `packagekit.service` were not running. `kde-baloo.service` is
  enabled but inactive, because this KDE start runs no XDG autostart.
- `command-kde-inner.service` (Omarchy inside KDE) was inactive.
- Left running: kwin_wayland, plasmashell, kded6, ksecretd, pipewire,
  pipewire-pulse, dbus-daemon, dbus-broker, the xdg portals and dconf.

`start --dry-run` prints the same list without pausing anything. It has not
been run on the Pi.

## Tests

```sh
out=$(mktemp -d)
cmake -S . -B "$out" && cmake --build "$out" && ctest --test-dir "$out" --output-on-failure
```

[tests/run-tests.sh](tests/run-tests.sh) needs no desktop. A
[stub systemctl](tests/systemctl) on `PATH` keeps a fake unit table and
records every freeze and thaw in order. A fake `/proc` tree describes real
`sleep` processes that stand in for desktop daemons, so stopping and
continuing them uses real signals. The tests cover:

- freeze and thaw order;
- `start` twice and `stop` twice;
- units that are inactive, missing or frozen by somebody else;
- a crash between a freeze and the next state write (the stub SIGKILLs the
  program right after the freeze), then `stop`, or a resumed `start`;
- the never-pause list, including requests from the extra list;
- never freezing the unit that contains the game;
- the process fallback, which skips processes in a user unit, another user's
  processes and near-matching names;
- PID reuse;
- resuming when the watched PID exits and when the watcher gets SIGTERM;
- `run` exit status passthrough, two holders, `reconcile`, and a failed
  freeze that must not be thawed.

## Measuring on the Pi

[measure-quiet.sh](measure-quiet.sh) compares the same running game with and
without quiet mode. Start the game without quiet mode and let it reach a
steady scene. Then run:

```sh
measure-quiet.sh GAME_PID 30 /path/to/frame-times.log
```

The script measures 30 seconds normally. It then runs
`command-game-quiet start --watch GAME_PID`, waits 3 seconds, measures 30
seconds again and stops quiet mode. It prints one line per measurement, such
as `off cpu_desktop_pct 2.41` or `quiet cpu_desktop_pct 0.30`.

| Measurement | Source |
| --- | --- |
| `cpu_desktop_pct` | utime + stime of this user's processes outside the game's process tree, as a percentage of one core |
| `cpu_total_pct` | busy time from `/proc/stat` across all 4 cores |
| `mem_available_mb`, `desktop_rss_mb` | `MemAvailable` and the desktop processes' summed `VmRSS` |
| `cma_free_mb`, `cma_total_mb` | `CmaFree` and `CmaTotal` from `/proc/meminfo`: the contiguous memory the GPU and display use |
| `desktop_wakeups_per_s` | voluntary + involuntary context switches of the desktop processes per second |
| `interrupts_per_s` | total interrupts from `/proc/stat` per second |
| `frame_ms_mean`, `frame_ms_p99` | frame times the game appended to the frame log during each window |

Run the comparison three times on the same scene, alternating the order once,
and keep the Pi at the same temperature. The Pi is memory-bandwidth bound, so
the main expectation is fewer wakeups and a steadier p99 frame time rather than
a large change in average CPU use. Freezing work does not release its memory,
and RSS and CMA figures should stay about the same. A meaningful memory change
would point to work that should be stopped instead of paused.

## Not yet verified on the Pi

- The Linux code path has not run: the real `/proc`, the pidfd watcher and
  `systemctl --user freeze` against systemd 257. The tests ran on macOS only.
- The polkit verbs `freeze` and `thaw` for `manage-units` need confirming with
  the rule installed.
- Stopping `kactivitymanagerd` while kwin and plasmashell keep running needs
  checking: the desktop must stay responsive, and plasmashell may wait up to
  25 seconds for a D-Bus reply. Also check that Alt+Tab back to the desktop
  during a game still works.
- Freezing nested Omarchy needs checking: KWin must keep the frozen Hyprland
  client connected for the length of a game.
- The [measurement plan](#measuring-on-the-pi) itself has not been run.

## Prior art

Feral's [GameMode](https://github.com/FeralInteractive/gamemode) changes the
CPU governor, process priority, I/O priority and screensaver while a game
runs. It does not pause desktop services. That is why this is a separate small
tool, and why it can run beside GameMode.
