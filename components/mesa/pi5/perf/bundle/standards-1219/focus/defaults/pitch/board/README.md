# OpenCL image array device check

This packet tests the [layer stride change](../README.md) in isolation. The two added output channels are a GPU buffer of source channels with untouched guards, and a destination image with inverted color. The kernel processes 12 pixels at nonzero X and layer origins. Each dispatch uses two of five pitch combinations, with separate checks on host padding, every image layer and both borders. The client checks the event type and completion and reads back the output only after the middle reset check. It uses the [previous hardware contract](../../next/cl/README.md) with one in-order work queue and ten dispatches.

## Offline evidence

* M5 work directory `~/Developer/command-build/command-os/work/api1221.uIUi9FfO`. Check evidence/m5.sha256 there. The exact read-only kit manifest is evidence/HARDWARE.sha, SHA-256 `337e4cfabed1d34b114aacc28e67257e56a70e42f4aaf2dee6ff438f054d59bb`. The three files are in kit1 on M5 and `~/Developer/command-build/gfx-defaults-1220/pitch-review/kit` on the M3.
* client4 compiled device twice identically and returned 64 without DRM. abi2 verified identical imports, exports and dynamic dependencies for the parent and candidate. The independent Rust reader rejected each of 800 changed words, missing or duplicate lines, bad client identity and invalid timing. The parent failed the first dispatch in exec1 on both sides of the comparison. The patched llvmpipe builds matched every word twice. The empty before.out reflects the early mismatch in before.err.
* These are CPU results. The separate no-device V3D shim in maps1 failed export with OpenCL error -5. It provides no evidence of a GPU pass. Preliminary preparation failures are retained separately, including the missing UAPI include in client3 and absent temporary directory in abi1. thin1 could not fetch an alternate CPU control. exec1 uses the original Mesa tree and toolchain.
* In a clean build directory, copy the source files and the two pinned guard headers from `standards-1219/focus/physical-cl`. Supply that folder as GUARD for the uapi subdirectory. Check input.sha plus UAPI v3d_drm.h SHA-256 `eafcaa1f22beedd040baa27912b506732bc32fed01b23a4b581148a267afbac3`. The software client requires the patched Rusticl CPU build and a private llvmpipe ICD in an environment without DRM.

```sh
sha256sum -c input.sha
g++ -std=c++17 -O2 -Wall -Wextra -Werror -I/usr/include/libdrm -I"$GUARD" device.cpp -pthread -l:libOpenCL.so.1 -ldl -o device
g++ -std=c++17 -O2 -Wall -Wextra -Werror -DCLCHAIN_SOFTWARE software.cpp -l:libOpenCL.so.1 -o reference
rustc --edition=2021 -D warnings -O --test verify.rs -o check
./check
rustc --edition=2021 -D warnings -O verify.rs -o reader
```

## Operator review

Use the Pi owner's queue and normal clocks. No standing authorization is implied. Recheck current boot, cooling, memory, device leases, manifest and complete dependency closure. Retain the installed c309f765 file. In apicl02's private read-only view bind only the staged root-owned 0644 bb850bc3 over libRusticlOpenCL.so.1 after binding the original tree. No environment override. Keep the application directory limited to the unprivileged device executable. Record the underlying candidate's inode and digest separately from the original. Require exactly that mapping before and after, normal provider identities and a single submitting client. No installed changes.

Pass both complete streams and independent parent observations to the reader.

```sh
./reader words stdout stderr status-file drm-id begin-us end-us first-csd-ns last-csd-ns
```

Require ten complete 80-word rows, 31 clean reset checks, increasing CSD time on the same client and a clean independent postflight with the original files, device state, fan and locks restored. Hold on any discrepancy. Do not substitute the later experimental map and event changes.
