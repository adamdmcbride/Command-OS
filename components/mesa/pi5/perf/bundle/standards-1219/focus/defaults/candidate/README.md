# Pi 5 graphics and compute defaults

The [private assembler](../../../assemble.rs) now accepts the focus export
as its baseline. It applies [six ordered changes](../series.sha256). The
first three set ray tracing on when the prerequisites are met, gate host
memory on the kernel and preserve imported host pointers across ordinary
unmap. The fourth restricts QCOM sampler names to the correct GL profile.
The last two propagate Rusticl helper errors and stop failed transfers
being retried as allocation failures.

## Reproduction

Use a checkout of Mesa containing Git commit
`5040b58efe5f8b3894ef58aafa6b9ea67698f25f` and the full patch from the
[focus build](../../README.md). From this directory set PI5 to the
absolute components/mesa/pi5 path, MESA to the local Mesa repository,
FOCUS to that patch and WORK to a private, empty scratch directory.

```sh
rustc --edition=2021 ../../../assemble.rs -o "$WORK/assemble"
"$WORK/assemble" "$MESA" "$FOCUS" "$PI5" "$WORK/defaults"
cd "$WORK/defaults"
echo 'de4ef02374f76eb69ad70fbd8f215482aed8a1b53ed455ae50cb00082d8e9234  combined.patch' | sha256sum -c -
```

The expected source tree is `f45be9fbf54982b338d59055a6c81a9e477f5d47`.
The graphics and compute builds use separate configurations on the
same source. Reproduce the graphics targets with the [GL and Vulkan
instructions](../README.md), and Rusticl with the [libclc recipe](../../libclc/README.md).
For Rusticl use LLVM 19, the Mesa libclc inputs, static libclc and
`-Dgallium-rusticl-enable-drivers=v3d`. Keep the diagnostic shim outside
all product libraries.

| ARM64 artifact | SHA-256 |
| --- | --- |
| Gallium | `c6068867d83373411148686493c2a6dc75e9cdaee848a9be46ebe36edff47973` |
| Vulkan | `e7bd83995c5f5df680df59a97fa14e532fd7bc971b5a1835dc0043c66b38ffbe` |
| Rusticl | `c309f76578c6d3543a015e902a299722d99faf95adb32bb4234675174ec75b4f` |

## M5 ARM64 tests without a graphics device

Pair the GL change and remap correction in the order neither, GL only,
both, remap only, neither, both. Keep RT, host gating and the two helper
patches fixed throughout. Each configuration passed the 62 GL/ES profile
checks. Each rejected the inverse expectation. The 18 Vulkan device
creations tested the default, explicit RT opt-out and attempted opt-in
without descriptor indexing. All six builds matched the same 16,352
allocation mask checks. The imported-pointer fixture lost the address
on all eight original objects and preserved it across all 96 cycles per
corrected build. The simulation never pinned physical pages. The V3DV
ELF build IDs changed from `744f164d8c4d60792627f3d7aab550f34fc0f233`
to `03a52dea77215282310cc1a404a4f749324b37f0` and returned exactly.

Apply [discover.patch](discover.patch) in a temporary directory containing
a copy of the [single program probe](../runtime/followup/rebuild/failure.cpp).
Use the isolated OpenCL filesystem with one vendor record under
/etc/OpenCL/vendors pointing to /run/command-cl31/driver.so. Compare
the modified probe without RUSTICL_ENABLE or OCL_ICD_VENDORS against the
original probe with both set. Check the mapped ICD, loader and shim,
the device, compiler, successful build, injected failure and successful
rebuild. Compare stdout, stderr and exit status. Removing the only vendor
record must fail platform enumeration. The expected synthetic fence error
would disqualify a real hardware run.

## Activation scope

This creates a source candidate for review. It does not install files,
select an OS provider or change any Pi boot path. Keep the opt-out for
ray tracing and leave external host memory hidden without kernel support.
The optional migration experiment is excluded pending successful fenced
data transfers. Require target provider, kernel, workload, readback and
recovery checks before replacing a system driver. Previous physical
passes on separate libraries do not qualify this combination.

## Provider, identity and rollback

Compile [provider.cpp](provider.cpp) in the ARM64 no-device environment
with C++17, Vulkan 1.4.309 headers, -l:libvulkan.so.1 and -ldl.
Use a fresh process per test and the pinned 1.4.309 loader
`22b6ce3145007566e3e47ce1f379135ba9b83e734cba2edc2d0c3e1b28ffeea7`.
Set VK_DRIVER_FILES to one absolute JSON path, LD_PRELOAD to the
no-device shim, and MESA_SHADER_CACHE_DISABLE to true. Pass the JSON
path, loader path, expected ICD path and mode. A present test must
find the selected file by device and inode, Vulkan 1.4.370, ray tracing
on, and kernel-dependent host memory off. The missing-library mode
`absent` requires VK_ERROR_INCOMPATIBLE_DRIVER. For `mismatch`, select
the other library in the JSON and verify that the expected file is absent.

| Mode | Selected library | Pipeline cache UUID |
| --- | --- | --- |
| present | Original c3d19423 | `18e2fcbf313237b7f885ecedec731724` |
| present | Combined e7bd8399 | `cb73a534da1192990577dedb985f9ff6` |
| present | Original c3d19423 | `18e2fcbf313237b7f885ecedec731724` |

Both mismatches and the missing ICD were detected. Each positive run
retained the shim diagnostic `Unknown DRM_IOCTL_V3D_GET_PARAM 4096`.
Identity checks do not measure cache hits or performance. No frames
were drawn. A target must still resolve every device query correctly.

The six individual patch mutations were rejected by the assembler.
The exported patch matched both independently assembled build trees.
The original Mesa tree `966a7e2b2749fb526dcb15ecf857e0d697ad181e`
was recovered. Both OpenCL default runs matched their explicit controls
including the intentional error and recovery. The missing vendor test
failed at platform enumeration as expected.

The M5 retains 411 verified records at
`~/Developer/command-build/command-os/work/binary1219.pHGnNBwD/standardDefaults1.receipts`,
SHA-256 `9cd6434667773fee6a98e1eefab7a29e89f23dea10cc1f6f4271675ca6a2058b`.
Successful trials are pairing1, autocl2 and select2. The first OpenCL
script omitted four reverse operations in a disposable source copy.
The first selection script stopped extracting Mac file ownership in the
guest. Both earlier results are retained. The corrected runs completed
rollback, and the temporary mounts were empty on return.
