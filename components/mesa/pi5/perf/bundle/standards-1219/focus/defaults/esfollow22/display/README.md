# Paired 1080p presentation reader

This is a secondary analysis of closed, independently reviewed Pi records.
It cannot grant hardware access or prove scanout from an FPS log.
It does not change any files or query the board. Use shasum on the host.

```sh
rustc --edition=2021 -Dwarnings --test paired.rs -o tests && ./tests
rustc --edition=2021 -Dwarnings paired.rs -o paired
./paired historical "$HOME/Developer/command-build/pi-updates"
```

Historical mode pins the six old r23 receipts. A is C (0014d64f), B is
D (3c6d12fe). Expect 334 and 335 median glmark2 scores. This rehearsal
compares arithmetic builds on one old desktop boot. It has no physical
panel observations and must never be used to claim a presentation fix.

## Future operator comparison

```sh
./paired deployment ROOT BOOT_UUID A_GALLIUM_SHA B_GALLIUM_SHA SERIES_SHA
```

Require the operator to verify a real active desktop first. Never substitute
a headless display. Retain the r23 private driver path, desktop, thermal,
power, payload, quality and cleanup guards. The operator must confirm that
only the planned variable changed and independently approve each sealed
receipt including its actual display evidence. The reader checks the
Command Mesa 27 glmark2 profile. It cannot compare against stock Pi OS
through this path.

ROOT contains A1 B1 B2 A2 B3 A3 run directories in that time order. Each
must have the original r23 actual.sha and verified.sha layout, computed
over its own new records. ROOT/series.tsv has one tab-separated row per
run in that same order, without a heading. Each row is its directory name
and lowercase SHA-256 of its verified.sha. Supply the operator's separately
verified digest of series.tsv, current full boot UUID and actual A and B
Gallium SHA-256 pins. All pins and intervals must be independently
checked before interpretation. A and B may use the same Gallium when the
experiment changes only presentation. No score determines arm identity.

The operator's live logger must supply one measured row in log/out
for each SAMPLE tick, 4 through 180 in steps of 16. Require the same
connector, physical display and desktop throughout. These are the fields
in order, separated by spaces.

```text
PANEL TICK KWIN_PID kwin_wayland gamescope-xwayland HDMI-A-N connected active 1920x1080 REFRESH_MILLIHZ EDID_SHA256
```

Use actual output and process observations. Preserve the primary DRM
connector, CRTC, active mode and EDID records and the compositor and
nested process identities for independent review. A copied label or a
static plan is insufficient. If measurements are missing, hold the
comparison. The reader additionally checks the nested process maps,
client render progress and 11 exact scene rows. A duplicate report,
wrong profile, incomplete samples or a boot change stops analysis.

The table uses printed FPS, printed mean frame time converted from ms
to microseconds, and the printed score, each aggregated independently
over three launches per arm. Lower frame times are better. ANOVA,
per-frame tails and attribution to a particular compositor cannot be
derived from these six logs. Successful analysis does not imply a win.

## Matched presentation experiment

Use the following mode only for the operator's matched comparison. It
accepts a single private Gallium digest for all six launches. Its report
is labeled OPERATOR_GAMESCOPE_VS_KWIN_SAME_DRIVER. Historical and
deployment modes retain the original nested path.

```sh
./paired matched ROOT BOOT_UUID GALLIUM_SHA SERIES_SHA
```

Use the six-run manifest and independent review above. A runs inside
Gamescope's Xwayland. B uses the KWin desktop's own Xwayland with no
Gamescope process. Both require the same clock, display, 1:1 unscaled
visible 1920×1080 client, swap mode, frame end, provider, suite, scene
settings, client CPU affinity, cooling and cache policy. Ensure the
desktop X server remains available between B runs. Retain the operator
guards, instrument both paths equally and keep independent raw process
and display records. A headless boot cannot qualify.

The following changes to the r23 observer are required. Do not generate
these records from a mode flag. Read the actual desktop, connector and
running processes at each sample. The r23 sample ticks are 4, 20, 36,
…, 180. Keep the r23 private plan and measured command-line comparison,
driver pin and client map set for both. B omits the nested launch command
and Gamescope checks. It retains /usr/bin/Xwayland verification. Report
the same KWIN_LOADED provider triplet before and after every run.

```text
SAMPLE TICK UPTIME PLAYER GS X KWIN
PANEL TICK KWIN kwin_wayland ROUTE HDMI-A-N connected active 1920x1080 REFRESH_MILLIHZ EDID_SHA256
PRESENT TICK ROUTE PLAYER PLAYER_START DRM KWIN KWIN_START DESKTOP_DPY GS GS_START X X_START CLIENT_DPY PEER OWNER LIB_INODE LIB_SHA visible 1920x1080 unscaled
```

* ROUTE is gamescope-xwayland for A and kwin-xwayland for B. Use the
  HDMI connector currently scanning out, its actual CRTC mode and EDID.
* PLAYER, GS, X and KWIN are PIDs. START values are positive process
  start ticks since boot from /proc/PID/stat field 22. Confirm executable
  inodes, user session and process lifetimes. B uses 0 for GS and
  GS_START only. Verify Gamescope is absent on B.
* DESKTOP_DPY and CLIENT_DPY are X display numbers with a leading colon.
  Use the actual client environment, X socket and compositor records.
  Direct display :0 is allowed. A must use a distinct nested display.
  PEER is the verified Xwayland PID serving the client's X connection.
  OWNER is the verified compositor PID responsible for that Xwayland,
  GS on A or KWIN on B. Use process tree, unit and socket evidence,
  including verified intermediaries where applicable. Never assume a
  wrapper's parent PID identifies the compositor.
* DRM is the client's V3D render ID from ACTIVITY. LIB_INODE and LIB_SHA
  belong to the mapped private Gallium object. Capture the client
  visibility, geometry and 1:1 presentation from actual window and
  compositor observations. If any identity cannot be verified, stop.
* Preserve the four early GS_MAP_MATCH records on A at ticks 4, 8, 12
  and 16. For B require exactly four equivalent direct map observations
  in the same order.

```text
GS_MAP_MATCH gamescope=GS xwayland=X display=CLIENT_DPY player=PLAYER tick=TICK
KW_MAP_MATCH kwin=KWIN xwayland=X display=CLIENT_DPY player=PLAYER tick=TICK
```

The tests use constructed in-memory observations for parser acceptance
and refusal only. They launch no graphics program. The verifier reads
sealed operator summaries, so genuine observations and independent
checks of their raw evidence are prerequisites. Do not treat this
comparison as a stock benchmark or hardware authorization.
