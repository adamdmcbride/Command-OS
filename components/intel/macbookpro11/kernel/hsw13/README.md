# MacBookPro11,1 kernel recovery

This directory preserves the recovered Linux changes and the kernel
configuration for the December 19 Intel build. Use the [public source
replay](../hsw14/README.md) to verify both HSW13 and HSW14 without
an installed kernel. The generic Intel image builds with Valve Neptune.

The running system reported `7.4.0-rc7-command-hsw13`, build 2 from
December 17. The decompressed /proc/config.gz matches the M5 build
archive byte for byte. Its SHA-256 is
`fa550c8828b5b09b3b238f3a822c98cc46751f517ed208965fb21b65d973b9c9`.

## Inputs and verification

The M5 Command OS builder retained Linux commit
`0c2bc7e77f8a46125d6da37a048612fe7dd4be24`. The SHA-256 of the
original kernel.tgz was
`17bd7796a28fb4e09ff5bd6bb879488801470f21cf386c9ca6efc2548c70c6f2`.

The combined patch reproduces the recovered HSW4 changes for applesmc,
coretemp, intel_pstate and i915, followed by HSW5 through HSW11 and
HSW13. HSW6 includes the optional camera Kconfig fragment. HSW12 was
a Mesa change. All 40 intermediate source hashes matched the original
haswell-2751 build records. The combined patch applied and reversed on
a separate copy of the 26 affected files. Both manifests verified.

To repeat the source check on Linux, set RECOVERY to this directory's
absolute path and run the following from a disposable checkout of the
Linux commit above.

```sh
set -eu
sha256sum -c "$RECOVERY/linux-stock.sha256"
git apply --check "$RECOVERY/hsw13.patch"
git apply "$RECOVERY/hsw13.patch"
sha256sum -c "$RECOVERY/hsw13.sha256"
git apply -R "$RECOVERY/hsw13.patch"
sha256sum -c "$RECOVERY/linux-stock.sha256"
```

This check covers the recorded kernel edits. It does not reproduce
external modules, firmware or a boot image. The installed kernel,
desktop and boot configuration were left untouched.

## Offline replay

For the additional historical binary comparison, supply the original archive,
the retained HSW13 build and a new directory outside a checkout. Run as
an ordinary Linux builder user. Leave the two inputs stable during replay.

```sh
rustc --edition 2021 -D warnings -O verify.rs -o "$work/verify"
"$work/verify" "$archive" "$bzImage" "$work/hsw13-replay"
```

The verifier pins the source archive, patch, pre- and postimage manifests,
upstream config extractor and HSW13 kernel. It extracts only the affected
sources and that script. It checks 22 resolved settings, including built-ins,
modules and disabled Xe, and compares the entire embedded configuration.
Both directions require a clean dry run and exact output hashes. Git
reports of skipped patches, offsets or fuzz stop the replay.

On 20 December the builder replay passed for all 86 hunks across 26 files.
The retained bzImage SHA-256 was
`293bd9cb8a6c73cea3e5f05f276f3814ab7cb16daa790002b61b98df230d4d2a`.
The test also rejected missing and duplicate settings. Keep this check
with HSW13 until its replacement has its own matched inputs and a verified
recovery path. This result covers the saved build and does not identify
the kernel selected at the next boot.
