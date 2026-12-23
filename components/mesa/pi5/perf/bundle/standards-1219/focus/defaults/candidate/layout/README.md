# Pi 5 automatic selection and recovery

This is a private candidate for the operator. First stage the [isolated trial](trial.sha256). It contains test clients and is **never** a desktop prefix. The two runtime trees below are separate and must remain inactive until the inventory and private device checks pass. No hardware result follows from these ARM64 guest tests.

## Inputs and source identity

Use the [common Mesa build](../README.md), tree `f45be9fbf54982b338d59055a6c81a9e477f5d47`, patch SHA-256 `de4ef02374f76eb69ad70fbd8f215482aed8a1b53ed455ae50cb00082d8e9234`. [Five binaries](drivers.sha256) were rebuilt on the M5 with matching digests. The previous R-0665 archive is `62c7579119fc8880b011f505c2caf0586a785d69953904d7cc69bc17572a2621`, M5 sibling claude-combine18/p2/prefix.tar.zst. It provides the [support libraries and GLVND manifest](support.sha256). Keep that prefix intact.

[Artifacts](artifacts.sha256) and [record digests](evidence.sha256) are relative to M5 ~/Developer/command-build/command-os/work/binary1219.pHGnNBwD. Use only the listed generations. layout8/root and layout8/runner are the exact guest recipe and scheduling wrapper. The prior inputs and failures are retained. Only small manifests and source belong in Git.

| Object | Contents and intended use |
|---|---|
| private1220-v3/mesa-de4ef02374f7.tar | Three isolated clients and their read-only dependencies. Validate 18 files and the manifest. |
| layout5-run.root/prefix.tar | mesa-next-de4ef02374f7, 44,625,920 bytes in transit. Eight graphics libraries, 47 relative links and two local vendor records. |
| layout8-run.root/compute.tar | rusticl-de4ef02374f7, 258,723,840 bytes in transit. Nine [compute objects](compute.sha256). |
| layout8-run.root/rusticl.icd | A separate 60-byte vendor record for later review. |
| layout8-run.root/selection and prefix | Linux ARM64 helpers for the offline image owner. Require matching glibc and libgcc_s, trusted PATH and sha256sum. |

## Reproduction on an isolated Linux filesystem

Use freshly authenticated extracted inputs in a private staging area, with STOCK pointing to the old mesa-command directory and TRIAL to the extracted test directory. Run from this directory. OUT is a new empty scratch directory. No symlink should lead out of the staged directories. The caller owns the filesystem, mount, locking, free space and provenance checks.

```sh
rustc --edition=2021 -Dwarnings -C strip=symbols -O prefix.rs -o "$OUT/prefix"
rustc --edition=2021 -Dwarnings -C strip=symbols -O selection.rs -o "$OUT/selection"
(cd "$TRIAL" && sha256sum --strict -c SHA256SUMS)
"$OUT/prefix" stage "$STOCK" "$TRIAL" "$OUT/mesa-next-de4ef02374f7"
"$OUT/prefix" verify "$OUT/mesa-next-de4ef02374f7"
```

The OpenCL entry is an ELF dependency list. It contains no replacement OpenCL functions. It uses a relative RUNPATH only for its direct dependencies. The existing driver and seven libraries stay byte-identical. In a clean private directory with those eight files, reproduce the entry with the ARM64 GNU linker and the order below.

```sh
ld -shared --build-id=sha1 -z now -z relro -z noexecstack --enable-new-dtags \
  -rpath '$ORIGIN' -soname command-rusticl.so --no-as-needed -L. \
  -l:libRusticlOpenCL.so.1 -l:libLLVM.so.19.1 -l:libLLVMSPIRVLib.so.19.1 \
  -l:libclang-cpp.so.19.1 -l:libedit.so.2 -l:libtinfo.so.6 -l:libxml2.so.2 \
  -l:libz3.so.4 -o command-rusticl.so
```

Two links matched. Test [closure.cpp](closure.cpp) inside the no-device guest. All nine matching files must be mapped once, and the three function pointers must belong to the actual Rusticl library. A process which already loaded a different library with the same SONAME needs an independent check. Do not replace the OS terminal library, add this directory to the system search path or expose the first root-only compute archive from layout7.

## Discovery regression

Copy ../provider.cpp, ../../gl/profile.cpp, ../../runtime/followup/rebuild/failure.cpp, ../../../libclc/platform.cpp and defaults.hpp to one scratch directory. Apply discovery.patch there with patch -p1. The C++ tests require no selection or version environment variables and verify actual providers. The no-device loader fixture is supplied only through the interpreter for simulated V3D. The uninstrumented platform check sees Rusticl and zero devices. Never carry the fixture to hardware.

[stage.rs](stage.rs) builds the initial synthetic root from a flat input directory of the five binaries and [seven supplements](../../../libclc/extra.sha). It refuses existing roots. Its private loader configuration tests automatic discovery and missing dependencies. **Never copy the synthetic /etc tree into an image.** The later rollback test restores the original graphics-only cache before either exchange and uses the local compute entry instead. The guest recipe substitutes the versioned Rusticl directory for the initial test path in the two CL probes.

The ARM64 Linux guest had no DRM device. It passed the following checks.

* EGL and GLVND found the candidate with no vendor overrides. GL 4.6 core and ES 3.2 passed 62 state checks. Six loader checks each passed before, during and after switching, including GLX, DRI and the GBM backend.
* With Vulkan loader 1.4.309, stock and candidate both reported 1.4.370. The system record naming 1.3.354 did not cap this query. The stock UUID was 6fa88449511f51fe5a6749505fcc4bc6. The candidate UUID was cb73a534da1192990577dedb985f9ff6. RT changed from off to on and back to off. Host import remained off without the kernel prerequisite.
* Rusticl 3.1 published a kernel, rejected an injected constant-buffer fence failure and published the replacement on the same program. The shim's expected export diagnostic is retained. A physical export error must stop the trial. Omitting each of eight private dependencies individually produced its exact loader error. The restored environment had no selected CL vendor.
* The final run unpacked both runtime archives, reverified the inputs and repeated simultaneous automatic selection with matching outputs. The original graphics selector inode, prior prefix inventory and loader cache were unchanged after rollback. Missing links, duplicate selection, damaged activation, changed providers and repeated rollback were refused. Rollback also succeeded with a damaged candidate.

Earlier layout2 and layout3 checked a symlink before its target link existed. layout4 assumed the old manifest described the reported device version. layout5 measured both versions. layout6 onward require the observed versions, feature differences and cache identities. The two earlier trial packaging attempts are superseded.

## Offline selection contract

The operator must independently verify an inactive, mounted Command image, exclusive access, backups, initial provider identity, shared loader cache paths, support files, ownership, stock link text, user-session and application pins, and the recovery route. Ensure all directories are root-owned 0755 and regular runtime files root-owned 0644. Keep the root protected against concurrent writes. Verify the complete archives, extraction and ABI before enabling anything. No kernel, firmware, boot or global linker edits are needed for this transaction.

1. Stage the two new versioned directories beside mesa-command under the offline root's opt/command-os. Keep previous drivers in place. Verify the graphics tree with prefix verify and the compute inventory with compute.sha256. Stop on an unexpected existing destination.
2. The rehearsed helper takes an action and the offline root. It requires a filesystem distinct from the host root. With current pointing exactly to /opt/command-os/mesa-command, `prepare` creates graphics/prior-de4ef02374f7 pointing to the inactive candidate. Only after separate approval, `activate` atomically exchanges those two symlinks. The original remains the backup. `rollback` exchanges them back, even if the new tree is damaged. Read both links and verify identities after any interruption before deciding what to do. Never repeat blindly.
3. The CL decision is separate. Require the expected empty vendor inventory and no prior record before installing the exact rusticl.icd as a new root-owned 0644 file under etc/OpenCL/vendors. Restore absence by withdrawing only the matching new record. If any vendor already exists, stop for inventory review. The two API selections have separate commit points.
4. Validate from fresh processes, including login environment, X11, EGL, Vulkan and compute, and recheck desktop and application-specific driver pins. Check mappings and workload output on the actual GPU. Restore stock on any mismatch. No claim of physical operation, video decode support, game compatibility or conformance is made by this test.

## Ordinary-path inspection

[discovery.cpp](discovery.cpp) provides small target checks after an isolated projection or a separately reviewed activation. No hardcoded provider is passed to the loaders. The client checks the mapped objects against the candidate by file identity. It does not issue draw or compute workloads. Its output alone cannot prove submission, native execution, session health or conformance.

Build with the matched ARM64 SDK, glcorearb.h, EGL, Vulkan 1.4 and OpenCL headers. Use the existing physical-gl/device.hpp. Keep the client outside the runtime prefix.

```sh
g++ -std=c++17 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers \
    -I../../../physical-gl discovery.cpp -lGL -lEGL -l:libvulkan.so.1 -l:libOpenCL.so.1 -ldl -o discovery
```

Use fresh, independently monitored processes as UID and GID 1000 on renderD128. Each invocation takes one argument. Require a clean environment with private home and runtime paths and no selection variables. Preserve loader records, actual render device identity, kernel fault and reset checks, time and cooling limits. Reject diagnostics or alternate providers.

| Argument | Required output before DISCOVERY_OK |
|---|---|
| gl | V3D 7.1.10.2 context, OpenGL 4.6 core and GLSL 4.60 |
| es | OpenGL ES 3.2 and GLSL ES 3.20 on the same renderer |
| vk | 1.4.370, RT present. Record the real cache UUID and kernel-dependent host feature separately. |
| cl | Rusticl GPU, OpenCL 3.1 with compiler and all nine private objects matched |

In layout9 the target executable resolved through the guest loader and returned 64 without a render device on all four arms. The distinct OFFLINE_ONLY build used a test shim and surfaced all four expected results with no stderr. Do not ship the latter. The actual Command image has extra vendor records and loaders differing from the SDK binaries, so verify again on target. The archived 1.3.354 manifest is insufficient to identify the current driver.

## Physical selection and offline recovery, 2026-12-20

The [boardup2 record](recovery/README.md) covers the later desktop switch, the installed API checks, and the separate offline rehearsal. Its discovery results supersede the earlier staging status for this image. The optional [compute selector](compute.rs) is for independent future transactions only. The operator used an atomic directory move for this installation.
