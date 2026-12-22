# Pi 5 desktop audio on SteamOS 0.5.11

The Pi boots a Steam Frame root without the headset audio graph. The stock
WirePlumber profile requires the Frame microphone tracker and VR spatializer.
The [desktop fragment](99-command-pi5-audio.conf) disables just those two components.
This removes headset microphone processing and SteamVR spatialization. The standard
ALSA, Bluetooth, capture and routing policies remain configured. Do not apply to
the Intel image or to a headset.

## Offline regression

Use an ARM64 Linux builder with Rust, GNU timeout and Bubblewrap. ROOT must
point to an extracted 20261201.6121205 filesystem with usr, opt and etc,
including SteamVR. Run from this directory in a scratch build environment.

```sh
ulimit -c 0
rustc --edition 2021 -D warnings check.rs -o "$OUT/audio-fixture"
"$OUT/audio-fixture" "$ROOT" stock
"$OUT/audio-fixture" "$ROOT" desktop
```

Run each command separately. A reproduction requires signal 11 in WirePlumber
after auto_null becomes default. A successful stock run is inconclusive. Other
failures need investigation. The desktop case should pass.
Each run uses a fresh bus, home, runtime directory, isolated network and no sound
devices. A synthetic output named like HDMI replaces auto_null. The test requires
that output to become default, a one-second silent stream to complete, and the
same WirePlumber process to stay alive.

With PipeWire 1.6.8 and WirePlumber 0.5.18, all three stock trials exited 139
after the output change. Disabling only the spatializer also reproduced the
crash. Disabling only the microphone tracker passed three times but retained a
missing LADSPA library error. Disabling both passed three times without the
loader error. The [physical check](../../../../tests/audio-check.rs) rejected
the synthetic output even with the ALSA-style name.

## Physical trial, 20 December 2026

The r28 hardware report recorded ten SIGSEGV restarts, both HDMI cards and
no /run/ladspa. There was no stack trace. The offline result alone cannot
establish the cause on the board.

In an exclusive audio window on r28 boot `9e1bf80a`, both pw-cli and pactl
initially timed out. The first check stopped before staging. A second check recorded
the timeouts, audio socket identities, both HDMI streams and the service states.
One temporary user manager ran with the desktop fragment and fresh configuration,
state and cache directories in /run/user/1000. It selected ALSA hdmi:1, serial
391 at volume 0.84. The Pulse default matched. The audio checker completed one
second of stereo silence and found the same route afterwards. The manager exited
cleanly. This trial used a temporary manager only.

The trial log ended after the manager exited. An independent postflight under
all three reservations found no temporary directory or manager left. KDE was
still on tty1. Both HDMI streams were closed, both socket inodes and server PIDs
matched, and WirePlumber was still failed with ten retries as required by the
temporary window. Both queries timed out again. The inactive graph could not be
enumerated.

### Retained user profile on the same boot

At 18:30 UTC the approved installation placed the exact fragment below in
`~steamos/.config/wireplumber/wireplumber.conf.d/99-command-pi5-audio.conf`
with mode 0600. The previously failed user service started once. PipeWire
and Pulse kept PIDs 780 and 873. WirePlumber selected ALSA hdmi:1, serial
440 at volume 0.84, with matching Pulse default. Silent stereo playback
and a delayed route check passed.

The same manager (PID 151357, zero restarts) survived the
[desktop round trip](../../modes/checks/LINUX-SEAT.md). The route matched in
Omarchy and a second silent stream completed back in KDE. This verifies
stream delivery through the audio graph. The Pi coordinator subsequently
confirmed the service was active with zero restarts on fresh r28 boot
`97c1b9c1` during the OpenCL trial. The new boot did not include a repeat
of our stream test at that point. During the [later Steam checks](../../physical/STEAM-DESKTOP.md)
on that same boot, WirePlumber still had zero restarts but the default sink
was `auto_null`. HDMI-A-2 was enabled and connected, ALSA card 1 advertised
one audio descriptor and the user had read/write access. The card offered only
the Off profile before and after Steam. The cause remains open. Require a
real hardware route and a completed stream after boot as well as service health.
On this board the earlier successful route was `hdmi:1` on ALSA card 1.
Use [audio-check --hdmi 1](../../../../tests/JOURNEY.md) after confirming the
connected port. Add `--stream` only when playback is part of the test.
Audible output and capture remain open. The only retained change
was the user fragment. For rollback remove that exact file after checking
its digest, then reload the user service in a coordinated maintenance window.
The stock profile previously crashed on this board.

### Fresh boot inspection at 22:11 UTC

On r28 boot `97c1b9c1`, DRM reported HDMI-A-2 enabled and connected.
Card 1 advertised two LPCM channels at 32, 44.1 and 48 kHz. Card 0 had
no audio descriptor. The user could read and write both control and playback
devices. Both cards reported `api.alsa.use-acp=true` and offered only Off.
There was no selectable HDMI profile. The sole sink was `auto_null`.

udev recorded initialization of the four sound devices at about 4.96 s.
The active seat began at 14.30 s and WirePlumber started at 17.80 s.
These timestamps do not establish when the monitor supplied audio data
or whether the initial ALSA probe worked. No audio-related error matched
the filtered user journal query. WirePlumber, PipeWire and Pulse stayed
active with the same PIDs and zero restarts. The inspection was read-only.
No stream or service restart was attempted.

| Evidence | SHA-256 |
| --- | --- |
| steam/followup/pi-read.log | `2d399346961212a76b184ece5c75481cc3eb2dd6afab08c5adfe553a76ac5eb3` |
| Profile | `9e3b70ae6e72e13ec787df02b2430f0aa6fd99a4dc8e4d45a8d3341f5e1c4c29` |
| ARM64 audio-check | `2abe86f4c002b89679c1301b93dcc19dc4fa911e6060323cb9d1a8c05271e20c` |
| audio-runtime2.log | `c3a9c0fefabd80f24fec8eee8161077a46aed17b2655802e9da12b53954511c0` |
| pi-final.log | `92fc2512c256fa9ffd18fe74833e83d17996c73f0f913a7184a9cd7c00566701` |
| pi-recovery2.log | `578915d965beee824cfff3d53ead129af6ebf6d19c7b08e38808dc8eaf483375` |
| pi-round-final.log | `ca1851e5f545b89d3fd5b88d79ddc7e491e6ea83c11edb72993a5e69835162d3` |

## Repeating the temporary check and rollback

During the released audio window check that the user service is still failed,
with no running manager or pending job. Verify PipeWire and Pulse are active.
Check for existing user configuration before considering an isolated test.
Use a private temporary directory under /run/user/1000 for the trial manager's
XDG_CONFIG_HOME, XDG_STATE_HOME and XDG_CACHE_HOME. Put the fragment under
`$XDG_CONFIG_HOME/wireplumber/wireplumber.conf.d/` for this process only.
Run one bounded manager as steamos. Check both defaults and
[silent playback](../../../../tests/JOURNEY.md). Stop only that manager, remove
the temporary tree and verify the original service states and release of audio
devices. Do not change system files or restart unrelated services.

After qualification an image build can install the fragment into
`/etc/wireplumber/wireplumber.conf.d/` and repeat the session checks, including
audible output and microphone capture. Remove the single fragment for rollback.
