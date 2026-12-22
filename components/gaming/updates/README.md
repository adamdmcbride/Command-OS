# Offline Command Modes updates

`command-update` switches the [Command Modes launcher](../modes) for one desktop user. It never starts the launcher, changes the desktop entry, modifies a service or selects a boot image. The separate OS commands stage a complete transport set only.

## Build and check

Build outside the source tree as an ordinary user. Supply `out` as a private output directory. Build a separate updater for ARM64 Linux and x86-64 Linux. Each accepts only its own launcher architecture. The macOS verifier retains its ARM64 image checks. The Linux builds use Rust 1.85.1 with edition 2021 and the standard library plus Unix `flock` and `geteuid`. There are no crate dependencies.

```sh
rustc --edition 2021 -D warnings --test main.rs -o "$out/update-tests"
"$out/update-tests"
rustc --edition 2021 -D warnings -O main.rs -o "$out/command-update"
```

Test coverage includes SHA-256 known answers, file and pin changes, ELF architecture, history, busy locks, link substitution, damaged selections, staged OS member changes and interrupted transactions. One child process exits while holding the lock immediately before switching. No test runs the supplied payload. The tests require a private local temporary directory with Unix permissions.

## Launcher releases

Use a separately trusted updater outside the store. Obtain the version and SHA-256 of the **exact final executable** from the approved release record, independently of the transferred file. This tool has no signing keys. Hashes ensure byte identity only. The ELF check screens for a matching little-endian 64-bit executable entry, so a correctly pinned but unrelated executable could still pass. Approve the actual product, dependencies, session and deployment separately.

Run as the desktop user, never with sudo. The default store is `$HOME/.local/share/command-modes`. For an isolated store, supply `--root /absolute/private/path` before each command. Use a real user-owned directory with mode 0700 on a local filesystem that supports advisory locks, directory sync and atomic renames. Staging creates missing directories. Linked ancestors, unsafe writable ancestors, linked payloads and unrecognized existing layout entries are rejected. Use private, stable inputs and keep other writers out. The directory lock serializes updater commands, not unrelated processes writing as the same user.

A version starts with an ASCII letter or digit and allows up to 48 ASCII letters, digits, dots, underscores or hyphens. Avoid trailing dots and double dots. Pins are nonzero 64-character lowercase SHA-256 hex strings. Treat every nonzero exit as a stop, including failures after the switch.

```sh
command-update status
command-update stage "$version" "$file" "$sha"
command-update activate "$version" "$sha"
command-update status "$version" "$sha"
```

Staging checks the source, copies and hashes the bytes, then verifies the stored file before publishing it. Existing versions are never overwritten. `status` rechecks the selected release and its immediate predecessor. Include the expected version and pin to verify the active selection against the external record. Keep prior release pins separately.

For a user-local shortcut use the absolute path to `$HOME/.local/share/command-modes/current/command-modes`, expanding the actual home directory when creating the shortcut. An existing process keeps its executable until it exits. Keep the system-wide profile and both on-demand units separate.

## Rollback and recovery

New [standalone builds](../../../builder/clean/README.md#launcher-updates-and-rollback)
ship a managed first release named `factory`. Use the digest from the matching
build's `command-modes.sha256` as its pin. Older images may contain a plain
`current` directory. The updater refuses to replace an unmanaged installation.

Use one of these commands as appropriate.

```sh
command-update rollback "$previous_version" "$previous_sha"
command-update deactivate "$active_version" "$active_sha"
command-update recover
```

- Rollback requires the recorded immediate predecessor and its exact approved hash. It restores that generation's history. It can recover from damaged active executable bytes when the selector and target remain intact. A missing or changed rollback target stops the switch.
- Deactivation unlinks only the attributed, pinned `current` selector. This restores the absent first-install launcher path. It retains the staged files and history for inspection. It never removes desktop shortcuts or user data.
- A generation contains the release identity, previous generation hash and exact relative launcher link. One rename switches `current` to the prepared generation. Files and directories are synced in publication order. After an interruption or uncertain reply, use `recover`, then independently check the reported release against the old and new approved records. Do not assume which side committed. Recovery keeps the visible selection, quarantines recognized pending entries as `.abandoned-N` and never completes a pending activation. If integrity checks fail, stop and inspect. Use only a known, verified rollback target. No destructive cleanup or automatic history pruning is provided.

## OS transport only

For new launcher and OS copies the updater budgets the complete payload on the destination, checks again during staging and preserves 256 MiB free at publication. Linux tmpfs also needs the pending bytes plus 512 MiB of available memory. Space measurements can change during a copy. On a failure inspect the private store and use `recover` as above. Already verified releases, status and rollback do not require space for a second payload.

```sh
command-update stage-bundle "$version" "$directory" "$manifest_sha"
command-update bundle-status "$version" "$manifest_sha"
```

Provide exactly the five files below and `bundle.sha256` in one directory. The independent manifest pin covers every byte of the manifest including the version, filenames, order and final newline. Each HASH represents the full SHA-256 of that file, followed by two ASCII spaces. Use LF endings and no extra lines.

```text
command-os-pi5-v1 VERSION
HASH  system.img.zst
HASH  image.json
HASH  command-pi5-one-shot.tar
HASH  mesa.tar.zst
HASH  recovery.json
```

For MacBookPro11,1 use `stage-intel-bundle` and `intel-bundle-status` with the same arguments. Replace the header with `command-os-macbookpro11-v1 VERSION` and the third member with `Command.efi`. Both formats require their own independently approved manifest hash. Intel transport uses `intel-bundles/VERSION`, allowing the same version to coexist with the Pi set.

The updater checks names, file types, sizes, copy hashes and staged bytes under the corresponding store. File limits are 64 GiB for the compressed disk, 1 GiB for firmware, 2 GiB for Mesa and 8 MiB per JSON receipt. Ensure space for an additional full copy and interrupted copies. No files are decoded or extracted. A trusted producer must establish that the image, partition and firmware receipts, graphics archive and recovery plan belong together before pinning.

There is no OS activation command. The app selector only accepts launcher releases. Archive contents, device compatibility, independent recovery and boot authorization still need the [standalone checks](../../../builder/standalone) and the [separate one-shot workflow](../../dual-boot). The staged files alone cannot authorize a boot change.
