# Steam startup and game profiles

These tools implement the storage, client verification and game isolation work from the [Armada comparison](../../../reports/design/armada-command-os-2026-12-20.md). The [physical Steam trials](../physical/STEAM-DESKTOP.md) used earlier launch paths.

## Before starting Steam

The Intel SteamOS 3.9.8 launcher checks for a line beginning with
`# OOBE Inhibit` in `~/.local/share/Steam/Steam.cfg` and can remove both
Steam directories on a factory reset. The updated Intel checker refuses
that profile before starting Steam. It checks this location even with a
custom XDG data directory. An unreadable, non-regular or larger than 1 MiB
configuration also stops the check. Back up the profile and review the
setup state before proceeding. This covers calls through the checker.
Direct vendor launches and older installed controllers remain separate.

The Pi image builders compile `command-steam-check` for ARM64 with a static C++20 compiler. The Intel [runtime packager](../../intel/macbookpro11/run/README.md) builds it for x86-64. Run `command-steam-check client` as the desktop user with the client's HOME, XDG_DATA_HOME and TMPDIR. It inspects available space and file counts on the Steam and temporary filesystems, groups shared devices and budgets memory for tmpfs. No client starts in this mode.

* A fresh client needs 4 GiB for the update estimate. An existing installation needs 256 MiB and gets a warning if update space is low. Temporary files need 128 MiB. Keep 256 MiB free per filesystem and 512 MiB RAM in addition to tmpfs writes. The updater can exceed these estimates.
* Intel recognizes both `steamrt64/steam` and `ubuntu12_32/steam`. The launcher also budgets any growth of Valve's local recovery copy, currently up to 427,499,592 bytes. See the [optional image build](../../../builder/clean/README.md#optional-intel-steam-client) for first use from public client packages.
* The new Intel controller checks before changing workspaces and repeats the check inside the new launch environment. Command Modes also guards cold Steam requests on KDE and the original Intel Omarchy seat. If no system helper is installed, the menu requires a regular executable owned by deck at `/home/deck/.local/bin/command-steam-check` with no group or other write permission. The old controller's direct hotkeys do not pass through the menu. The new Pi bootstrap requires its matching helper.
* On Pi the factory archive has no `.installed` manifest. The launcher serializes first use, reads an escaped GNU tar listing, budgets expanded bytes plus allocation overhead and checks every staged entry before publishing it. It verifies owners, types, sizes, executable bits, link targets and required components. It then streams the regular files again from the factory archive in order, comparing the staged bytes in 64 KiB chunks. This adds a decompression pass on first setup. It requires no second expanded copy. Verify the source archive independently. A destination created during staging wins. Existing profiles are preserved.
* Cold ARM Big Picture uses `-gamepadui`. Running clients retain the URI. Keep display library preloads disabled pending a reproducible hotplug failure.

## Per-game opt-in

Build the Rust helper with `-DCOMMAND_SESSION_TOOLS=ON` in [modes](../modes/CMakeLists.txt), or from the repository root with `rustc --edition 2021 -D warnings -O components/gaming/profile/main.rs -o "$OUT/command-game-profile"`. Place it alongside `command-play` or in `~/.local/bin`. Use `command-play --windowed --profile /absolute/profile -- /absolute/game [args...]`. For direct use run `command-game-profile PROFILE -- /absolute/game [args...]`.

Use one `key=value` line for each field below. The helper interprets no shell commands. Set SteamAppId in the launch environment. Omitting `--profile` keeps ordinary launches unchanged.

| Field | Required value |
| --- | --- |
| app | Positive decimal SteamAppId matching the environment |
| executable | Exact absolute game path, a native ELF for the selected driver ABI |
| library | Absolute path to libvulkan_broadcom.so on ARM64 or libvulkan_intel_hasvk.so on i686 or x86-64 |
| library_sha256 | Library digest |
| icd | Absolute ICD manifest path matching any existing Vulkan selection |
| icd_sha256 | Manifest digest |
| runtime_sha256 | Operator-supplied digest of the runtime build receipt |
| reason | Why this game needs this profile |

Use lowercase SHA-256 values. The helper checks the library and manifest bytes, ABI and existing Vulkan variables. The runtime digest is an input to cache identity. The operator must verify that receipt and confirm the manifest and actual loaded driver agree. The helper separates Mesa, DXVK and VKD3D caches by game, ABI, runtime, driver and environment, preserving explicit cache overrides. Reverting the inputs recovers the previous cache path. This direct ELF path does not wrap a Proton script, install compatibility tools or change global preferences.

Build `vulkan.cpp` with a matching Linux C++20 compiler, Vulkan headers and `-ldl` for each ABI. The tool lists the loader and driver mappings and queries physical devices without creating a logical device. Exit 0 means a single non-CPU device reported Vulkan 1.3, descriptor indexing and 8-bit storage buffers. Exit 1 means a check was missing. Exit 2 means the result was ambiguous or unavailable. Verify device identity independently. These three checks alone cannot qualify DXVK, Proton or a game.

## Standard Proton and WoW64

Use a separate profile for each Windows game. Keep the eight fields above,
set `executable` to the game's absolute Windows executable path in the
Linux runtime, and add three fields.

| Field | Value |
| --- | --- |
| Exactly one of `proton` or `proton_wow64` | Absolute launcher path. Use `proton` for x86-64 PE32+ or `proton_wow64` for i386 PE32 running through WoW64. |
| `proton_sha256` | Digest of the launcher file |
| Exactly one of `runtime_receipt` or `runtime_files` | Absolute path to the runtime build receipt or file list whose bytes match `runtime_sha256` |

Run the command below with `run` or `waitforexitandrun`. Select a
verified runtime using the native 64-bit graphics driver for both paths.
For ARM64 the runtime must also supply working x86 translation. A game
requiring a separate 32-bit Vulkan loader needs a different driver setup.
The profile checks the receipt file itself. Verify the installed runtime
against its contents separately. Native and Sarek profiles can also
supply `runtime_receipt` to check the digest at launch.

These two standard profiles leave DXVK selection to Proton. Their cache
keys separate PE architecture, launcher, runtime, driver and FEX settings.
The Linux integration test uses a fixture launcher and Vulkan provider.
It checks argument forwarding, cache separation, explicit overrides,
changed receipts, invalid PE combinations and conflicting launcher keys.

### Check runtime libraries at launch

For a verified build, set `runtime_files` in place of `runtime_receipt`.
This checks both the list and every listed file inside the game runtime
before launching. It also works with native and Sarek profiles. Include
the exact DXVK DLLs used for the game's architecture. On ARM64 include
the selected FEX interpreter and corresponding host and guest thunks if
they are visible in the launch environment. Keep separate lists for
Steam's bundled runtime and a system runtime.

Check the actual prefix before choosing DLLs. In the
[ARM64 Omarchy run](../pi5/compat/games/README.md#december-21-omarchy-arm64),
CachyOS Proton 11 populated the 64-bit Windows system directory from
`dxvk/aarch64-windows` even for an x86-64 game. The DLLs in
`dxvk/x86_64-windows` differed. The WoW64 directory used
`dxvk/i386-windows`. Compare D3D9, D3D11 and DXGI with the deployed
files and verify the runtime logs for each build. A checksum of an
unused DLL can pass without identifying the code the game runs.

Generate the list from a known good installation with absolute paths
as they will appear in the container. In this example `files` is a Bash
array of those paths and `list` is a new absolute output path.

```bash
set -euo pipefail
test "${#files[@]}" -gt 0
(set -C; sha256sum -- "${files[@]}" > "$list")
printf 'runtime_files=%s\nruntime_sha256=%s\n' "$list" "$(sha256sum < "$list" | cut -c1-64)"
```

Use the two printed fields in the game profile. Keep the trusted hashes
independent of subsequent launches. Each UTF-8 line needs a lowercase
SHA-256, two spaces and one unescaped absolute path. Spaces in names
are supported. The limit is 128 unique paths, 64 KiB of manifest text
and 512 MiB of regular file data in total. A missing or changed file
blocks launch. Changing the list selects another cache. Restoring the
list and files recovers the previous cache if other inputs match.
Existing receipt-only profiles keep their old behavior and cache keys.

This checks file contents before launch. It cannot identify libraries
opened later by a game or a nested container. Verify driver mappings
and rendered frames separately.

### Use a verified DXVK configuration for one game

Include the configuration in the `runtime_files` list. Add
`dxvk_config=/absolute/path/to/game.conf` to the profile, using the
exact same path as in the list. Use a single filename without commas
or semicolons. The launcher sets `DXVK_CONFIG_FILE` for that process
tree and separates the cache for this choice. It refuses a conflicting
`DXVK_CONFIG_FILE` or any inline `DXVK_CONFIG` and skips automatic Sarek
selection. Removing the profile field stops the injection. Restore the
previous file list and its digest to reuse the original cache.

For example, a targeted i386 Wine 11.10 test on Iris77 with DXVK 3.2.1
used `dxvk.enablePresentTiming = False` with a private 256 MiB command
arena. On December 21 the hardware operator reported 200 D3D11 presents
and 32 D3D9 presents. The two changes were tested together. This helper
only selects the file. It does not resize an arena, change driver defaults
or install a rule. The profile tests verify propagation through a stand-in
Proton launcher. A real Proton game still needs separate verification.

## Opt-in Proton fallback

The [clean builds](../../../builder/clean/README.md) put both helpers in
`/usr/local/bin`. The Intel runtime links its launcher to the same profile
helper. For a standalone Linux build, install Vulkan development headers and
build the session tools together. Keep the probe beside the real profile binary.

Only use this rule **inside the game's runtime**, with an independently verified
Proton build that ships Sarek and understands `PROTON_DXVK_SAREK`. Command does
not install Proton or Sarek. Use the eight fields above, with `executable` set
to the absolute x86-64 PE32+ game path and the ICD and library for the native
64-bit probe. Add `sarek_proton` with the absolute Proton launcher path and
`proton_sha256` with the SHA-256 of that file. Verify the complete runtime
against the receipt separately. Use a direct invocation such as

```bash
command-play --windowed --profile "$profile" -- "$proton" waitforexitandrun "$game" "$@"
```

Only `run` and `waitforexitandrun` are supported. Mismatched app IDs, paths,
launcher or driver pins, and 32-bit games stop a Sarek launch. A valid
profile runs the sibling checker with `--expect-driver "$library"`. Exit 10
requests Sarek for that process when one integrated GPU from the expected
vendor fails a feature check and the mapped driver matches the selected file's
device and inode. That request gets its own cache key. Multiple GPUs, driver
mismatches during probing, software devices, probe failure or a five-second
timeout leave the choice to Proton. Explicit Sarek, WineD3D and device filter
settings take precedence. Omit the profile to remove Command's selection.

The probe describes the loader environment at launch. Wine, FEX or another
container may select a different driver later. Verify mappings and frames in
the actual game before adopting a rule. No games have a default Sarek rule.

## Client verification on 21 December 2026

In a network-isolated Frame 0.5.11 root, the unprivileged ARM64 launcher
verified 14,473 entries and 2,558,344,488 regular file bytes. The second
preparation preserved the executable and a user marker. Changing the first
byte of `steam.sh` in a disposable copy failed the comparison. Restoring the
file passed. Synthetic tests on ARM64 and emulated x86-64 also refused
truncated and overlong streams. No Steam account or game was used.

## Evidence from 20 December 2026

| Environment | Result |
| --- | --- |
| Linux ARM64 builder | The factory Frame 0.5.11 archive (`835e745be9524f2a21140984ae6c20e5b49d1b0ac34acf3d3544a67e13713df2`) expanded to 14,473 entries below the root and 2,558,344,488 bytes. Preparation and repeat use preserved the existing client. Staging fixtures exercised interrupted copies, changes to links and extra files. |
| Game profile | Synthetic tests covered all three ABIs. A native ARM64 `env` launch with a Broadcom library and fixture ICD produced keys `28a04c25`, `a5652e1d` and `28a04c25` and preserved an explicit Mesa cache override. This verifies path selection only. |
| Desktop fixtures | The four-seat fixture, 46 switch checks and 24 Intel packaging checks passed. Substituting the ARM source wrapper correctly failed the Intel comparison. Controller reconnection was tested virtually. Six macOS CTest targets passed. |
| Physical Intel HSW13 | At 22:56 UTC the early storage check refused both the actual home with 1,757,523,968 bytes free and a 2.5 GiB scratch home. The data volume needed 4,563,402,752 bytes. Steam did not start. |
| Physical Intel Iris 5100 | At 23:04 UTC both probes mapped their own loader and matching HasVK under `/opt/command-os/graphics`. The 32-bit driver hash began `1cc48cdf` and 64-bit `0013465f`. Each reported Vulkan 1.2, descriptorIndexing=0 and storageBuffer8BitAccess=0, exit 1. Cleanup preserved tty1, audio, cooling and clocks. |
| Release records | `2896b2fd867` prefers SteamOS Holo package data when present and hashes the Omarchy image even without a sidecar. Ten tests passed on macOS, native ARM64 Linux and emulated x86-64 Linux. Both Linux CLIs agreed on a synthetic 1,209-package record. Existing records may show new rows. Review differences before adopting a baseline. |

Private Intel logs under `steam/followup/duration/armada` have SHA-256 `9361617e8375ed4674120bbc6fd5b761e775c6d72b94ecf4613316b0b5a9df52` for `preflight.log` and `852dcefc5825ec5ee1f7306804aec6594f3f5a592e5731051de04a367f5ddd86` for `pair/paired.log`.

The Intel update lead subsequently verified the installed SteamOS package count and list hash against pacman. HSW13 reported 1,209 packages, KWin 6.7.3-1.7, Plasma 6.7.3-2.1, Gamescope 3.16.30.2-2 and Omarchy SFS SHA-256 `86f2aeaa04fd351f8ef108e0423de6fa8f10852a088a830ef4f5ddfad9b49ca3`. Both per-game ABI profiles reached the matching HasVK drivers and reproduced the missing features. With archived benchmark caches removed, the fresh Steam storage check passed at 23:17 UTC with 8.1 GiB free. No Steam client started in that check.

The four-session test for `faef960d82d` rejects a missing or group-writable user checker, exercises failed cold requests before dispatch on Intel KDE and legacy Omarchy, and preserves warm workspace requests. ARM64 and emulated x86-64 each passed 262 menu and session checks, 94 dummy SDL checks and 61 application checks. Fontconfig lacked a default configuration in the isolated SDL tests. They do not assess typography.

At 23:19 UTC the Intel lead verified the user installation of launcher `2a6c50fe6fee3f4dd37daa3c1d6d6a36b684c9dfb47855ffb618b31f77536db1` with previous generation `94d30fbe`. The scratch rollback succeeded. Work and Play painted focused 2512×1500 Wayland windows on Omarchy. The installed checker, updater, game profile helper, launcher, Steam checker and desktop entry matched their receipts. The original session was preserved. The installed HSW13 seat still lacks the integrated KDE switch and Gaming Mode units.

The [desktop journey](../../../tests/JOURNEY.md) still needs a physical connected HDMI route on Pi, integrated Intel desktop switching, real input and display changes, signed-in game launch and return. Measure actual driver selection and cache reuse under Steam before enabling game-specific defaults. Launcher rollback covers only the launcher. Full OS boot and recovery remain separate tests.
