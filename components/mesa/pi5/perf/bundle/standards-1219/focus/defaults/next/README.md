# Pi 5 graphics candidate and focused validation, December 20

See [verified boot and default probes](LIVE.md) for the subsequent operator deployment.

Private development package. See [compute measurements and test scope](grouping/README.md).
The operator verified the scheduling driver in isolation on boardup3. These records
do not authorize installation or establish conformance. Independent controls
on the active provider must follow any change of selection.

## Package and selection

The M5 artifact root is
`~/Developer/command-build/command-os/work/binary1219.pHGnNBwD`.
Verify each evidence/next*.sha against that root. Seven manifests cover 367
files, including scripts, binary products, references, failures and logs.
Only selected small receipts and sources are in this directory.

* `nextgroup3.sha` SHA-256 is
  `202361a6b099f62351606657ba64a320b46ebb6e6fa8ae0fa6dee241287e58c4`.
  The four deliverables have separate [release hashes](evidence/nextgroup3-run.root/release.sha).
  The archive is `nextgroup3-run.root/prefix.tar`, SHA-256
  `9f5422d6612d8081fdad96340576ee70e7f9c29e7333464a0a12a5d31a29bbd2`.
* The only two file differences are the [Vulkan library and its ICD](evidence/nextgroup3-run.root/changed).
  Gallium c6068867, GBM a3647e20, EGL 6ee60462 and the separate installed
  OpenCL prefix remain unchanged. Keep all non-Broadcom ICDs, system linker
  configuration, older rollback links and the application drirc unchanged.
* Require matching binary and actual mappings. The candidate pipeline cache
  UUID is `bcb165338ff47192a1d6d89d8c0b1d60`. The b47f8edd control is
  `fe1b3bfd5d8c09929aae19040b02cc5b`. An older de4ef023 tree was
  `cb73a534da1192990577dedb985f9ff6`. The API version is shared.
  Use the discovery executable for the new selection. provider.cpp in
  the M5 source copy checks the preceding control.

For independent operator review only, require exclusive custody, verified
backing image, an offline Command filesystem mounted separately, sufficient
space, matching installed pins, known-good recovery and no competing writes.
The helper checks tree contents and links. Its different-device check cannot
identify the image on its own. Verify SHA-256, ownership and archive member
paths before extraction. Extract just the new directory under the offline
opt/command-os, preserving owner, permissions and symlinks. Refuse collisions.
The helper paths below are relative to the verified tools directory.

| Step | Command and required state |
| --- | --- |
| Verify | `./prefix verify "$root/opt/command-os/mesa-next-3341efa89e14"` validates 8 libraries, 47 links and 2 manifests. |
| Reserve | `./selection prepare "$root"` leaves current on b47f8edd and creates prior-3341efa89e14 pointing at the new tree. |
| Switch | `./selection activate "$root"` exchanges the two links with renameat2, syncs the directory and verifies both. |
| Undo | `./selection rollback "$root"` restores b47f8edd and retains the new tree for review. This also works with the new library absent. |

Inspect current and prior targets after an interruption before doing anything
else. The two older reserves prior-b47f8edd3bfe and prior-de4ef02374f7
must still target mesa-next-de4ef02374f7 and mesa-command respectively.
The operator remains responsible for unmount, recovery, boot and independent
postflight. A failed check stops progression. Avoid blind retries.

M5 rehearsed the switch and return twice in a disposable namespace. It
rejected a live root, early and duplicate operations, a damaged object,
a wrong library and a loader override. Default and explicitly bound ICD
discovery agreed. The shim reported host=0. The real host-memory case
needs the USERPTR kernel interface and udmabuf access. The first packaging
attempt stopped on guest capacity. The second found a stale expected UUID
for the control. The final run used the independently observed b47f8edd
identity. See the [rehearsal](evidence/nextgroup3-run.root/chain).

For reconstruction use the pinned ARM64 Linux guest and the nextgroup3/root
recipe on M5. Compile the Rust helpers with Rust 2021, -Dwarnings -O
-C strip=symbols and their adjacent lists in evidence/nextgroup3.
Discovery uses ../candidate/layout/defaults.hpp and
../../physical-gl/device.hpp. The released discovery build omits OFFLINE_ONLY.
Keep the shim, software drivers, reference executables and trace programs
out of the device payload.

## Workloads for the Pi owner

First verify fresh boot, context and provider identities, counters and recovery
state. Run discovery in separate clean processes with arguments gl, es, cl
and vk. Verify the V3D render device, version, correct linked objects and
actual capability conditions. Use the operator's existing isolation, reset,
thermal and cleanup controls on each workload. Stop on driver diagnostics,
unexplained mappings or reset changes. Restore the previous selection if
the candidate cannot pass. Each new hardware row needs its own receipt.

| Scope | M5 input under the artifact root | Evidence and next check |
| --- | --- | --- |
| Vulkan 1.4 | nextgroup3-run.root | 16 focused cases and two numerical checks passed privately. Recheck default selection and targeted cases after activation. |
| [GL 4.6 and ES 3.2](gl/README.md) | nextgc1-run.root/device0 and device1, nextcheck1-run.root/read-gl | Two software references per profile, 121 draws and 102,971 pixels each. Desktop software supported 4.5 only. V3D compiled 4.6 and ES 3.2 in the shim with export diagnostics. Both hardware runs matched the reference. |
| [OpenCL 3.1](cl/README.md) | nextcheck1-run.root/cl-default and nextgc1-run.root/read-chain | Two software runs, 10 kernels, 40 events and 800 words each. The offline loader check rejected 10 wrong identities. Hardware passed with loader 146ae024 and nine installed objects. Never use nextgc1-run.root/cldevice for the installed layout. |
| [Mixed ray tracing](vk/README.md) | nextvk2-run.root/rt | Two triangle IDs, 320 hits and 320 misses, 1,280 guard words. Hardware matched all 7,680 bytes. |
| [Host import](vk/README.md) | nextvk2-run.root/host | Ten copies, 655,360 expected bytes and 332 rejected corruptions. Hardware matched the bytes and the submitting client advanced TFU time. |

The original physical stencil, compute and single-triangle passes are
separate from these new clients. Full CTS remains deferred.

## Target selection record

The Pi owner subsequently staged and selected this archive in the offline
Command image. I verified all 33 manifest entries in grstage01, gractivate01
and grverify01, including separate readback of the two symlinks. current
inode 1183923 points to mesa-next-3341efa89e14, prior-3341efa89e14 inode
1183922 to mesa-next-b47f8edd3bfe. See grouping/selection.sha relative
to pi-updates. Preserve the earlier grview01 stop. This record covers the
offline filesystem only. See [the subsequent boot and focused physical checks](LIVE.md).
