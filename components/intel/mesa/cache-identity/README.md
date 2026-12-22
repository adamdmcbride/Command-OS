# Intel graphics cache identity

This offline Rust tool derives a relative cache directory for one app,
one driver and one x86 ABI. It reads the selected library files and
checks their ELF class, machine, object type and SHA-256 against caller
supplied expectations. It never loads a library, creates a cache, launches
a game or changes a driver selection.

Use an independent build record for the expected hashes. A hash computed
from the same file at launch would not establish which build was intended.
The ELF check verifies architecture and type only. Matching the files
does not establish what a process mapped or whether its caches were used.

## Interface

From the Command OS repository, with WORK set to a scratch directory, run

```sh
src=components/intel/mesa/cache-identity/identity.rs
rustc --edition=2021 -D warnings --test "$src" -o "$WORK/identity-tests"
"$WORK/identity-tests"
rustc --edition=2021 -O -D warnings "$src" -o "$WORK/identity"
"$WORK/identity" "$ABI" "$APP" "$BUILD" "$RUNTIME" HASVK_HSW_VA64=1 \
    -- hasvk "$ICD_SO" "$ICD_SHA256"
"$WORK/identity" "$ABI" "$APP" "$BUILD" "$RUNTIME" \
    -- crocus "$CROCUS_DRI" "$DRI_SHA256" "$GALLIUM" "$GALLIUM_SHA256"
```

* ABI must be `i686` or `x86_64`. Resolve each process independently.
  A launcher and its game may use different ABIs.
* APP identifies the game or application. BUILD identifies the driver
  build with its source, ordered patches and toolchain. Use an immutable
  record digest for production. RUNTIME identifies the native environment
  or the exact Proton, DXVK and vkd3d combination.
* Pass effective compiler options as separate `NAME=VALUE` arguments.
  The tool sorts them, preserves empty values and rejects duplicates.
  It does not infer the settings from the current process.
* The HasVK path names the library, not its JSON descriptor. In this
  split Crocus build the DRI symlink leads to a small frontend. The
  Gallium backend has to match separately. A Gallium-only replacement
  must invalidate that namespace.

On success the first line contains `cache=intel-v1/ABI/BACKEND/DIGEST`.
The following lines identify the verified entry and, for Crocus, the
Gallium library. Invalid inputs produce a nonzero status without a cache
path. A launcher can append the relative path below a user cache root
and use distinct subdirectories for each cache format. For a mixed ABI
process tree, one setting inherited from the parent is insufficient.
The [current lab wrapper](../iris67/graphics.cpp) still sets its own
fixed cache root. This change does not wire the tool into that wrapper
or any installed launcher.

## Existing coverage and offline evidence

The [release tests](../../../release/tests.rs) cover changes in the
direct graphics installation. [Staging](../iris67/stage.rs) checks
the selected ELF files and records installation hashes. The
[Iris76 verifier](../iris76/check.rs) checks the device pipeline cache
UUID across address profiles. These checks alone do not verify the
per-app directory used by a game.

[Recorded profiles](profiles.tsv) were produced from archived Linux
binaries on the control Mac with APP set to `project4` and RUNTIME set
to `native`. No device was contacted during this comparison.

| Backend | Profile a | Profile b |
| --- | --- | --- |
| HasVK | Iris77 runtime tree `5edae0616c3b46a5a16dfe4f5f1e8b3e44f48d95` with `HASVK_HSW_GRID_LANES=1024` | Iris77 robust tree `6a728cab7bfef6b9e5beddd43270693bbdf42cda` with `HASVK_HSW_ROBUST_GRID=1` |
| Crocus | Driver pair from the Iris67 fix kit with no settings | The same pair with the input `MESA_DEBUG=flush` |

For Crocus, BUILD was the SHA-256 of [BUILD58.sha256](../iris67/BUILD58.sha256).
The DRI frontend hash came from the separate transfer manifest. The
profile change exercises option identity, without assuming the debug
flag changes compiled code. The backend replacement check uses a test
fixture.

Both architectures returned to the first key after switching from a to
b and back. The eight unique profile keys were distinct. Four swapped
ABI checks and two stale HasVK checks failed as expected. These are file
and key checks. A hardware run still needs to verify the actual process
mappings, cold and warm cache behavior, pixels and frame times through
the intended launcher. No driver, session or boot configuration changed.
