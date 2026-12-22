# Steam on the two physical desktops, 20 December 2026

These tests started Steam with a disposable home on the active desktop. They
did not sign in, start games, install a launcher, change boot files or use the
dedicated Gaming Mode VT. The [seat report](../modes/checks/LINUX-SEAT.md)
covers desktop switching separately.

## Raspberry Pi 5

On SteamOS 0.5.11 build 20261201.6121205, kernel r28, boot `97c1b9c1`,
KDE and Xwayland drove HDMI-A-2. With the three hardware locks held and
Wayland idle, the installed GPU and Steam wrappers ran the ARM64 factory
client with `-inhibitbootstrap -nobootstrapperupdate` for this trial only.

* `steam://open/main` opened a 700×440 sign-in window. Sending
  `steam://open/bigpicture` to that client left it at sign-in for 70 seconds.
* A fresh `-gamepadui` launch reached a 1920×1080 Big Picture window with
  Steam and eight web helpers. Three consecutive samples matched, two seconds
  apart. The window lacked direct X input focus. Controller input, a signed-in
  library and return via the UI remain unverified.
* Stopping the isolated units removed the clients. The original KWin, Plasma,
  audio processes, Steam channel and WirePlumber configuration survived.
  [Audio](../pi5/audio/README.md) was already on Dummy Output before Steam
  and remained there. The connected HDMI card offered only Off.

### Boardup2 follow-up

The Pi update coordinator's read-only inspection on boot `3784d4e4`
found HDMI-A-2 connected and enabled, ALSA card 1 selected for HDMI
stereo, and the two PCM devices closed. The native client, helper and
Steam library were present. On confirmed boot `759628fe` KWin loaded
Mesa `mesa-next-de4ef02374f7`. The default sink remained
`alsa_output.platform-107c706400.hdmi.hdmi-stereo` with zero WirePlumber
restarts. This supersedes the Dummy Output observation for these boots.
Neither inspection streamed audio or launched Steam. Leave the active
profile alone. The next trial checks a one-second silent stream against
the connected card, followed by a disposable Big Picture launch.

| Coordinator record under pi-updates | SHA-256 |
| --- | --- |
| hdmi02/log/out | `02a153ebd247b857eaa25af81e552a2846ca89e6373643d6b3f00ae4ce785bd0` |
| default01/log/out | `807ac9ea4cfe4206e7df4dc36775cdf7af2695d746f2a429ad2892e8d2b06d7b` |

## Intel MacBookPro11,1

SteamOS 3.9.8 build 20261208.2, kernel HSW13, ran the original Omarchy
session on tty1. The shared hardware lock, idle checks and thermal monitoring
covered the trials. The first launch requested the main window. An update
filled the 4,017,268 KiB temporary filesystem during extraction. The 85°C
stop triggered while the updater was running. Temperature reached 93°C while
waiting for shutdown. The first process counter used incorrect flags.
Separate observations found two Steam processes, no helpers and no window.
The first cleanup failed. Stopping the specific temporary unit and verifying
it was dead allowed removal of the scratch directory. All temporary space
was recovered and the CPU was at 64°C. The original desktop, clocks and
cooling stayed in place.

The factory-client retry used `-gamepadui` with the trial-only bootstrap
flags, a private 2.5 GiB home, 192 MiB private temporary filesystem, cgroup
limits and a 75°C stop. With a 65% CPU quota the process reached eight web
helpers before an 80°C sample triggered shutdown. No visible window was
confirmed on that run. The transient unit stopped, silent ALSA playback
passed and the session, clocks and cooling were preserved.

A 30% quota on one CPU also tripped a health check, after two Steam
processes appeared. A subsequent 45% run paused only the private client
unit at 67°C. This produced a 2560×1600 Big Picture window, two Steam
processes and eight web helpers. A 76°C reading stopped the trial after a
single match. Direct X focus was absent. Silent playback and cleanup passed.

With a 30% quota in 10 ms periods and pauses starting at 65°C, the regular
`steam://open/main` test reached a 704×440 sign-in window with eight web
helpers. Exit status 3 records the need for sign-in. The private unit was
stopped, ALSA silent playback passed and the original Omarchy seat, cooling
and clocks were unchanged at handback. All CPU limits and pauses were
confined to the test unit. No such settings are part of the launcher.

The same 30% settings reproduced the 2560×1600 Big Picture window with
one Steam process and nine web helpers. The next reading reached 76°C.
The 75°C stop ended the trial before three consecutive matches. Direct
X focus was absent on both runs. Startup is repeatable. Sustained use,
controller input and normal UI exit remain open. The last cleanup passed
at 19:59:37 UTC with an ALSA stream, the original desktop and clocks,
67°C and 6,390,308 KiB available memory. The machine was released.

Before retesting, coordinate the cooling budget and a lower rendering
load with the Mac owner. Keep the temperature stop in place. Verify a
stable window and input separately. Recheck free space before any ordinary
client update. The system partition had about 3 GiB free during these runs.
The installed HSW13 seat lacks the desktop switch and dedicated Gaming Mode
services. The staged tree still requires a separate boot test.

## Source and repeatable checks

The follow-up launcher requests `steam://open/main` directly on KDE. The
old Pi shortcut started the nested Gamescope launcher with `-f -gamepadui`.
The new Intel Omarchy controller selects `-gamepadui` for a fresh Big Picture
launch and a URI for a running Steam client owned by the same user. The
[Linux seat fixture](../modes/checks/LINUX-SEAT.md) verifies both KDE routes,
both Omarchy workspace requests and the Intel controller's cold and warm
arguments. Both Linux targets passed 61 application, 262 menu and 72 SDL
checks each. Five local CTest suites passed. The first staging test reported
success even though the builder lacked the Mac's base seat unit. After
including `components/intel/macbookpro11/command-seat.service`, a clean run
passed 22 checks and all four mount layouts. The 35-file tree matched the
first manifest and the staged controller passed the same seat tests. These
are offline results.

Build the [read-only observer](../../../tests/steam-window.cpp) and fixture
on Linux with Xlib headers. Run the fixture only on a disposable X server.

```sh
g++ -std=c++20 -O2 -Wall -Wextra -Werror tests/steam-window.cpp -lX11 -o "$out/steam-window"
g++ -std=c++20 -O2 -Wall -Wextra -Werror -DSTEAM_WINDOW_FIXTURE tests/steam-window.cpp -lX11 -o "$out/fixture"
xvfb-run -a "$out/steam-window"
xvfb-run -a "$out/fixture"
```

On ARM64 and emulated x86-64, an empty Xvfb reported `none`. The fixture
reported desktop, sign-in, big-picture and other once each. It ignored a
browser with a matching title and hidden or offscreen Steam windows. Only
fixed categories, geometry and direct focus are printed. A matching X class
and English title alone cannot establish process identity, successful
authentication, rendered content or working input.

Private records are under `work/session-checks-1220-u2GsPu/steam/`. Keep
the raw logs and binaries out of Git.

| Record | SHA-256 |
| --- | --- |
| pi-real.log | `68ffc9e7a1c0f9b345533b3ff6a350f22ea1cad515baa8a46c7c674cffb472e3` |
| pi-direct2.log | `d7c97e3e19b2ea49292c807fc6d9d947829f4b24a8e8554ac9d7f5c35b636137` |
| pi-steam-post.log | `d38d9d12211dc9f8e7b4df24a5c7d2aa8da8a1e0d3d968957d39994f5ca9f585` |
| mac-live-proof.log | `46c4d1d4f47e5ed65fbd10b48ea998de686a8709382829cd1ebfb7693cf74e33` |
| mac-safe-clean.log | `218ad12f2d8b91a4e957b9cf6163c8d37640529cd19188783619637781fcc754` |
| mac-factory.log | `0430801fabe664db771d827c3f7a6b577c26fed6667956deca607ceefaac974f` |
| mac-cool.log | `65a431792afefc519958b5e5981805243b77d3af46cd54b1c44ab52f176ae772` |
| mac-paced.log | `f662a8a053d4729f7d7a08ccff703ee90a1692bf19141ee46f1365e65e4b7d0e` |
| mac-library.log | `1805606c5f70339c0e5b096389e4e46c2356e7d70865b5ac2d2bd35c77f38ce0` |
| mac-stability.log | `6eff16e04cf155a66b2fd54d5c93c8ba325f98e73e820bbbce4765d9baff96aa` |
| ARM64 launcher | `4f8a419b2a0e96b4ecba899f54f8a341905adc0d0018401a7d19ec497b4748dc` |
| x86-64 launcher | `1a6aaf6e824202f094ada53449a78511b917fd89d28890fbf38b525c0013b7cd` |
| Intel controller | `1de4ee71a4a9319495a184aa08b3eab5eb834733f6b2838ce3986b4c352ca4d0` |
| Intel tree MANIFEST | `08d3fda90324c9f9287c8d371814d3548ddfaa867fc9dfb72ae8be7562239510` |
| candidate/packaged.log | `1588180f4be672c3ae340fc7e3fb350bbfc12e2e0c392261053671365e176cc0` |

## Follow-up on Intel with the cooling service

At 21:57 UTC, the existing cooling request brought the fan to about
6,200 RPM. The native 2560×1600 window appeared in five samples. Hyprland
reported a foreground Steam window owned by the temporary unit, even though
direct X focus read zero. Repeated cooling pauses broke the consecutive
sample count and the next 76°C reading stopped the unit. The original
desktop, clocks and audio were preserved.

At 22:00 UTC the same seat ran nested Wayland Gamescope on the Iris 5100
with `-f -w 1280 -h 800 -W 1280 -H 800 -r 30`. After four startup pauses,
five fresh Big Picture observations spanned nine seconds without a pause.
The CPU readings for those five samples were 64–65°C. Hyprland reported
the Gamescope window in the test unit as active. The Xwayland observer
inside the nested display reported 1280×800. This checks the window and
outer focus. Input delivery, achieved FPS and game performance remain open.
Cleanup confirmed ALSA playback, the same WirePlumber and Omarchy session,
58°C and release of the cooling and hardware locks.

Both tests used a disposable profile, the installed factory client, a
30% CPU quota with a 10 ms period, a 3,800 MiB memory ceiling, a pause at
68°C and a 75°C stop. The initial observer command had a quoting error
and exited before launch. The corrected run used a separate observation
counter to prevent counting a stale window sample twice.

The optional [Intel entry](../../intel/macbookpro11/run/README.md#steam-big-picture-at-800p)
uses the same Gamescope size and rate request with the normal Steam profile.
It requests maximum fan speed for the session. It does not include the test
quotas, automatic pauses or update suppression. Two builds produced the same
36-file manifest. The stage suite passed 22 checks, four mount layouts passed
and both desktops passed the seat fixture on both architectures. The fixture
rejects missing or inactive cooling and a second client. The menu entry has
not been booted or installed on the laptop.

| Record under `steam/followup` | SHA-256 |
| --- | --- |
| mac-fan2.log | `7015816589a7f0eb80a0d14f5f8735af707756b69e29a7bdc589f762bda514e3` |
| nested2.log | `27073e6e3d7030e1b333bf33014cf0949e208fdb341a83a7361b46737cff0faa` |
| packaged.log | `2f464b9107b7a200b6a8edf178927d474e70b886abbe2b8557e4673402cd01e5` |
| final800.tar.xz | `500ac7ede1659fb15e5e8749507a86c16bed233a5090e1e8f611f8892de1cc5a` |
| Intel controller | `47a04491844cecc0cd0a4fd21e9d8d71dfcc74b8e0db8867c0347ca5586dca21` |
| Intel tree MANIFEST | `4003d56fe481c40d8587a2f7d6b3f966566cc801779549a496c99952c0d90363` |

## Extended Intel 800p check

The first attempt stopped at the first Big Picture sample with unverified
foreground focus. Cleanup passed. The retry allowed up to six seconds for
an initially empty foreground to become the Gamescope window. A different
foreground application still stops the test. Only fresh window observations
count. A cooling pause resets the count and elapsed interval.

At 22:19 UTC the factory client started under the same limits as the
short 800p run. After four pauses, 15 consecutive observations over
32 seconds showed 1280×800 Big Picture inside the active Gamescope window.
The CPU readings at those samples were 59–67°C. The render device was
the Iris 5100. Direct X focus still read zero. This verifies foreground
presentation on Omarchy. The test sent no input and did not sign in.
It used the launch arguments directly, without installing the staged entry.

The audio checker correctly rejected the built-in analog output when asked
for HDMI card 1. Normal silent ALSA playback passed after Steam exited.
The original tty1 session, audio services, CPU and GPU limits and cooling
were intact. Scratch space was recovered. The cooling request and hardware
lock were released at 22:20:28 UTC with the CPU at 60°C. The separate
[38-file tree](../pi5/sessions/switch/README.md#check-the-destination-before-closing-the-desktop)
adds desktop switch checks to the earlier 36-file build. The Intel
controller hash is unchanged.

| Record under `steam/followup/duration` | SHA-256 |
| --- | --- |
| duration.log | `302cf905ebc4d879536be98660318637455dc57ceeebd9a5602198d8bdd400fa` |
| duration2.log | `88498055c8d1313a4d12ce3801e637702de0083576700537bbfd315c84ad059b` |
| guarded1220.log | `da122a10f25f51c7dbe4d6e6ff56b8cdde3ea95093199581860f298bc07d862e` |

At 23:30 UTC the guarded HSW13 retest cooled from 70 to 58°C and
stopped before staging. The generated lock check used a single dollar
sign in the process path. The revised check accepted a held descriptor
and rejected a closed one on Linux. No new client result was recorded.
The SSH process exited and both locks were released before the HSW14 hold.

The [window observer](../../../tests/steam-window.cpp) now reports
the window manager's active toplevel separately from X input focus. The
isolated X server fixture on ARM64 and emulated x86-64 produced four visible categories with only
Big Picture active. It excluded the unrelated, hidden and off-screen
lookalikes. Earlier physical logs recorded only the direct focus field.
The matching fixture output SHA-256 is
`21ee2c4ce16528bcafaf69aad5c59987944735c4e735600b1f3f4bb61912c66f`.

At 23:47 UTC the Mac coordinator confirmed the original HSW14 image
with the Omarchy seat and cooling active on tty1. This boot predates
the [optional desktop package](../../intel/macbookpro11/run/hsw14/README.md).

## HSW14 and boardup2 follow-up, 21 December

On Intel boot `8dca6742`, the first transport stopped on quoting before
the harness ran. The corrected run ended at 00:08:52 UTC. The installed
Omarchy seat lacked the KDE switch and Gaming Mode units. Nested stock
Gamescope selected Iris 5100 with the HasVK ICD, 1280×800 and a 30 Hz
request. The 30% CPU quota used 10 ms periods. This trial paused at
65°C, earlier than the HSW13 trial. The client reached 79 matching
foreground observations from second 52 to 257, all active with direct
X focus zero. The highest logged temperature was 67°C. There were
39 pauses. Seven consecutive matches over 13 seconds was the longest
interval. The 31-second requirement failed at the time limit, status 4.
The private unit stopped and both locks closed. The same desktop, audio,
cooling and frequency limits remained. Audio route checks passed, without
playback. No client update, sign-in or dedicated VT was tested.

On Pi boot `759628fe`, the active KDE seat on HDMI-A-2 and the default
stereo route to card 1 passed a one-second silent LPCM test at 48 kHz.
The temporary ARM64 Steam profile reached five consecutive Big Picture
matches. Three reported samples showed 1920×1080, active=1, focus=0.
The client needed a bounded service stop after the shutdown grace period.
The final check at 00:16:42 UTC found no Steam client, the original KDE
processes and WirePlumber PID 780 with zero restarts, the same sink and
both locks closed. KWin still loaded mesa-next-de4ef02374f7. No kernel
faults or CMA allocation failures appeared. This covers the desktop
window and silent routing. Audibility, input, UI exit, authenticated use
and the separate Gaming Mode VT remain open.

| Private log | SHA-256 |
| --- | --- |
| steam/followup/duration/hsw14-offline/result.log | `20e39d2f272e00ebd812110348bf7c5707e5a87e2f2eedb0968144ffdc751828` |
| pi-updates/steam-hdmi-7596a/log/out | `d5c6f29003832cc0a6a5d1c6e2fa932133dcf7b14cef0c5e8a3a9e9a6b4f2574` |

### Intel startup and CPU placement on 21 December

On HSW14 the CPU controller exposed accounting without enforcing the
requested CFS quota. The first sampler stopped on absent period counters.
The replacement records unavailable counters separately, compares aggregate
CPU time with CLOCK_MONOTONIC and checks every visible thread using
sched_getaffinity and sched_getattr. One trial stopped before launch because
the machine stayed above the 58 °C admission threshold. Later, a helper
changed its CPU set from 0 to 0–3 while retaining a maximum clamp of 260.

The 00:44:36 UTC trial used a transient system unit running as deck with
AllowedCPUs=0. The effective CPU set was verified before starting the
workload. Gamescope initialized the Wayland backend and tried Xwayland on
`:0`. The log recorded `crocus: driver missing` twice and an Xwayland
startup failure. The compositor continued using a CPU core without starting
Steam. Only the trial unit was stopped. At 00:46:15 UTC the original
seat, audio, clocks and cooling were intact, both locks released and the
scratch files removed. This result measures neither Big Picture heat nor
frame rate. The 31-second uninterrupted window and the Gaming Mode VT
remain unverified.

In the tested wlroots source, `xwayland/sockets.c` tries both sockets before
choosing a display number and moves to the next number on bind failure.
The later error in `xwayland/server.c` follows a startup pipe hangup. Mesa's
`src/gallium/auxiliary/target-helpers/drm_helper.h` emits the Crocus message
from a target built without that driver. The exact library Xwayland loaded
was not captured. Future trials should check the selected libraries and
stop at startup failure. The private log hashes are
`7ff2935b1806d17b5e0dbfb77683ed1e377a5fcbe906e33685876893be20adb6`
(main) and `3bc2a28786c0cc648fed183ed94b8d08743d840894cd65042474b587022062a7`
(startup and stop).

### Intel Joint V on HSW14

The coordinator confirmed that the managed launcher `381f3e73` painted
focused Work and Play windows in both KDE and Omarchy. The test restored
the original Omarchy seat. It used an optional KDE profile. On the
original seat, the Omarchy console, KDE switch and Steam Gaming Mode
units queried by the follow-up were absent. Modes exposed the Steam
library and correctly marked the dedicated Gaming Mode unavailable.

At 05:47:59 UTC on December 21, boot `3bb19269`, the guarded trial selected
the active Hyprland socket using the running QuickShell instance, its
display, the compositor lock and IPC peer credentials. It left stale
sockets alone. Both graphics library sets matched their pins. A disposable
800p30 Wayland session selected the Iris 5100. The nested observer ran
30 times. The idle animation or screen lock guard ended the test before
a verified Big Picture window or a complete frame rate sample. No
animation was dismissed. The two initial XCB connection warnings were
retained. No Crocus startup failure appeared in the filtered diagnostics.

The trial lasted 67 seconds including preparation and teardown. The
transient unit used about 35.5 CPU seconds in the first 37 seconds on CPU
0 with maximum task clamp 260. The peak package temperature was 49 °C.
All eight throttle counters were zero before and after. There were no
thermal pauses during this partial startup. This cannot establish the
temperature or pacing of a running Steam UI. At 05:49:06 UTC the unit
and temporary profile were gone, tty1, clocks, cooling and audio matched
the starting state, and both locks and SSH were released.

| Private evidence | SHA-256 |
| --- | --- |
| Trial body | `2b91abdad7da15472393bb235f24688b40880bd8b0b6c8a4b1a82cefbf2926c3` |
| Probes | `d8bcdcf3fbdcfb6b590b922d42d61f7f9036ed1c08f75de6ddc36d94cce4baba` |
| Result | `c938bce608af03df6dc3638541b3edd1c82daa288f64484cc7cb1686f15e7854` |
| Transport | `a21c100f5c3484fa5e210e22b054a2019eca163c2b666ddfdb066e43afb0e0af` |

On the same Intel boot, a second 800p30 attempt ended at 06:47:16 UTC
on December 21. Both initial Wayland idle checks passed. The nested
observer sampled six times before the animation guard ended startup.
The unit used 8.84 CPU seconds over roughly 10 seconds. The entire
check took 40 seconds. Peak and final package temperature were 49 °C,
with zero throttle counts. No Big Picture window or continuous
31-second run was verified. The disposable home and unit were removed,
tty1, cooling, clocks and audio checked, and both locks released.

The result SHA-256 was
`000e66123d662de13b99c900d5bd8bc4340bbb73c1653b47e20159ad9ed8feee`.
The trial, probes and transport log hashes matched the table above.
For a supervised retry, [require a fresh idle cycle](../../../tests/JOURNEY.md#confirm-compositor-idle-before-switching-desktops)
before launch. Both prior checks established a minimum idle period
without measuring how close the session was to its next screensaver.

### Pi read-only inventory on boardup3

On boot `4181ce08`, the coordinator's `desktop4181a` check found KDE running
and Omarchy loaded but inactive on the 3341efa8 graphics build. WirePlumber
PID 800 had zero restarts and HDMI stereo was selected. The account had
write access to uinput. There were zero udev joystick event nodes and no
unknown event nodes. No controller event was read or generated. All three
locks were released. Private log SHA-256
`9411498deb951a636fdf20faf6bc75af5cc554ec1c08b895312d9573c031fe7c`.

The first inventory used two incorrect console unit names. The coordinator's
corrected `desktop4181b` check found the Steam and play instances of
`command-gaming@.service` and the gaming, back, KDE and Omarchy instances of
`command-desktop-switch@.service` loaded and inactive. Both templates matched
source. Modes was executable under `~/.local/share/command-modes/current/`
with its selector and shortcut present. The check did not verify the selected
launcher digest or start a session. All three locks closed. Private log
SHA-256 `a0b7cd53db165861b5a9066277c14bd5060ed6495c69d0bcb05f238cd9b8883d`.

The live `command-os-session` digest matched the source at `5f14a05d0e9`.
The live `command-os-steam` digest
`b08a930019b23d8eacc46b145640421436489b760067ec5d35fb00c34d8db8b0`
matched `9dafd8cd6ce`. That version predates the manifest checker and
the cold Big Picture URI conversion to `-gamepadui`. The newer wrapper
depends on `/usr/local/bin/command-steam-check`. Verify both together on a
disposable root before any separately approved deployment. This inspection
did not start Steam, activate a unit or update the installed files.

The installed `switch-desktop` and `command-play` matched `04bc1dcfb63`.
The installed `command-gaming-session` matched `fcc54d5ac6b`. The standard
paths for `command-desktop-ready`, `command-update` and `command-steam-check`
were unavailable to the read-only check. The newer scripts have different
dependencies. Recheck paths, permissions, the active graphics wrapper,
Gamescope location and any existing `switch.env` before staging anything.
The existing configuration and the user's launcher selection must be
preserved for recovery.

### Offline Pi maintenance rehearsal

In an isolated Frame overlay, four scripts from Git matched the four
installed hashes above. The ten-file candidate from `5f14a05d0e9` added
the Steam checker, launcher updater, readiness checker, two profile tools
and the clean image's `switch.env` to those four replacements. The test
assumed the six additional paths were absent. Their true state on the Pi
still needs verification. No user store, executable from a user home,
systemd unit, driver or boot files were packaged.

The final network-isolated run verified 14,473 client entries, eight links
and preservation of a test file and binary identity across repeat setup.
A stand-in at the Steam executable boundary received `-gamepadui` from a cold
Big Picture URI. The checker warned about space for future updates in the
scratch filesystem. The updater reported an empty disposable store.
Removing the fixture additions and restoring the four scripts reproduced
their original hashes. This check covers launcher arguments and file
restoration only. It ran no Steam UI, DRM session or controller test.

| Private Linux builder artifact in `pi-candidate18` | SHA-256 |
| --- | --- |
| `desktop.tar.xz` (879,360 bytes) | `0b1d34ac5f5416bd3c346390b85f5d87c405d48470f4d0524aee1514f4754ec1` |
| `payload.sha256` | `76a9f921f675b823f96a584a0f810999794a2cfdf78582f419c777bbad4df14c` |
| `final.log` | `96e68c920616f4b2c17c58086a289bd825d97a834be6bdd70baeee0e95423038` |

### Pi nested Gamescope on boardup3

On December 21 the coordinator ran `gscolor01` on boot `4181ce08`, KDE,
V3DV `3341efa8`. The isolated Gamescope binary built from the
[public sources](../../../builder/clean/inputs.hpp) with patches 0001–0003
was `fdddc14053688797a17a84edcae8dd0ddb5bfcc9412f9b21a103ffafe1d6e725`.
It used the Wayland backend, automatic composition, 640×360 input and output,
the existing pinned ICD, `V3D_DEBUG=disable_tfu` and private Xwayland display
`:1`. Three observations verified the live process mappings.

The [GLX client](../pi5/gamescope/tests/nested-readback.cpp) drew two panels
and exchanged their colors after 60 swaps. It reported direct V3D 7.1.10.2,
120 swaps, 384/384 correct back-buffer pixels, a viewable window at all
12 checks and zero GL or X errors. The compositor and client exited zero.
Postflight found no new V3D faults or CMA failures. The desktop recovered
and locks closed. The software-rendered Xvfb control matched the colors and
returned 16 as expected. An incorrect display size returned 11.

Build the client inside the pinned ARM64 Frame root with
`g++ -std=c++17 -O2 -Wall -Wextra -Werror nested-readback.cpp -lX11 -lGL -o nested-readback`.
The private test bundle contained only the compositor, its 12 scripts and
the probe. No desktop default changed. This checks the client's own pixels
before each sampled swap. HDMI output, frame rate, Steam, controller input
and the dedicated Gaming Mode VT require separate evidence.

| Artifact | SHA-256 |
| --- | --- |
| `nested-readback` | `1483312357959b7e64f393eb413760ca5077e28561a43eab91ace9ba667238a2` |
| `nested.tar` (13,936,640 bytes) | `b8ba326963de27a2521a38c49017f6b4255707bb73c8b1db1e35faf71febc732` |
| `gscolor01/log/out` | `8968ef1a6e9e7700cc0d6a17fc826b11d8ac6242f29cc20e39c046c14c2892ba` |
