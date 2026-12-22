# Command Modes verification, 15 December 2026

Release `20261215.1` is a personal Pi 5 KDE launcher. The underlying
system is the existing r26 installation. No boot profile, service, driver
or distribution image was selected by this release. The tests used a
private source projection on Command-OS base `d34cf091f` and the prior
Engine and Game selection `3c40917a`.

## Exact artifacts

| File | SHA-256 | Scope |
| --- | --- | --- |
| command-modes | `ba9af4122f0583e9543f40acf4f6b35a2e30f5c6b211aa3598758e48823e5795` | Per-user active executable |
| command-modes.desktop | `2922eee9a83becff9a32a5e8aabb2edd0fd5114ae40e16bf633e78a465af0d82` | [User menu entry](user/command-modes.desktop) |
| command-update | `052692f7043f251f63a38b5c6f9bdbe522c329c0a3d7faabc9098d3e5c225d2b` | Separate updater for staging and verification |
| workspace | `fa27ddda72df8a61a5180960f1dc9b592b66f84d7f75f855fc4e5335501f0416` | Temporary editor test only |

## Build and recovery

Two separate ARM64 Debian 13 build directories produced the same executable
and updater bytes with GCC 14.2 and Rust 1.85.1. The ARM64 and macOS runs
passed 53 application checks, 211 policy and navigation checks, 21 SDL checks,
11 updater tests and eight comparison tests. AddressSanitizer and
UndefinedBehaviorSanitizer passed on the Mac. The preview renders locally
and has no live session authority.

The first VM activation test refused a group-writable scratch parent.
After restricting that test directory to its owner the same build passed
staging, activation, status and deactivation. A separate two-build test
rejected a wrong rollback pin without changing the selection, restored
the previous executable byte for byte and deactivated it. OS bundle tests
used fixtures. Neither a system update nor a recovery boot was performed.

## Physical Pi

The inventory and deployment checks used an idle KDE session driving
1920×1080 at 60 Hz. The installed executable passed eager dependency checks,
resolved the correct desktop, and painted Work then Play in a focused
1200×720 Wayland window. The KDE cache mapped by Plasma contained the
desktop identifier, display name and absolute command. The private editor
self-test preserved the unsaved line across the true command and saved
37 exact bytes. That test did not start a game.

| Available in the live menu | Unavailable at this check |
| --- | --- |
| Desktop, Files, System Settings | |
| Terminal, Projects, Text editor with nano | On-demand Omarchy profile, Linux Studio editor and Local AI |
| Steam Gaming Mode and offline Planetary shortcut | Approved Command Game route |

Availability is a preflight result. Neither Projects nor the AI launcher
creates files during discovery. No controller, keyboard or mouse was
reported by the input inventory. The checks used internal menu navigation
and a dedicated editor terminal. Physical input and audio continuity
remain unmeasured.

## Work → Play → Work

The installed launcher completed one offline Planetary Annihilation menu
round trip. The continuity check started nano in a private terminal and
verified the draft was visible while the original file remained unchanged
on disk. The launcher focused Work, selected the offline GPU entry on
Play and released SDL. The game held both session locks. The menu appeared
on V3D 7.1.10.2 using OpenGL 3.1 and Mesa 27.0.0-devel (5040b58efe).

After one normal close request to the focused game window, the game exited
with status 0. The launcher returned to Work with the original row focused.
The same editor process saved all 37 expected bytes exactly. The check
removed its temporary files and preserved the separate game profile.
Independent inspection found the same five desktop peers, 25,304 KiB
free CMA, zero CMA allocation failures and both locks released.

The embedded browser reported three GPU process exits with code 139.
Small icons overlapped text on the game's top navigation bar. Both
issues remain open. This exercise covered an offline menu
and a scratch document. It did not exercise a full match, a real project,
physical input or audio continuity.

## Parallel test reliability

On ARM64 Linux the process-exit fixture could transiently inherit an
unrelated test's file lock before exec. The original parallel suite failed
25 of 35 repetitions. A test-only gate separates child creation from
other fixture transactions. All 100 eight-thread repeats then passed,
including real lock contention and interruption checks. Rebuilding with
the release command produced the same updater SHA-256.
