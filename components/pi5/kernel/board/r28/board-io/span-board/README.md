# Pi 5 boardup3 USB trial

Offline candidate only. Build the [boardup2 recipe](../combined/internal-index/README.md)
in fresh private directories. Use the same r28 source, USERPTR, board and joint
patches and command_io.rs. Add only [span.patch](../usb-end/span.patch) to
the kernel source. Set the release suffix to -boardup3. In a separate copy
of internal-index apply release.patch with patch -p1 --fuzz=0. This adjusts
the Rust generator and the C++ synthetic boot verifier. Neither is an installer.

## M5 results

The ARM64 build with LLVM 19 included the change from
bdeff3afc8a4b556125205295124fd2eebec2d61b93b05eba25ccd9b36ae219c to
2856426c6ba4cad3406647349e6ac9ccaf31c77949e4bc2f3061e16df7d4f691
in drivers/usb/host/xhci-ring.c. W=1 checked V3D and the changed object.
The full build retained eight unrelated warnings. Rust formatting was
unavailable during Kbuild. Both module trees contained 137 files and
123 modules with matching vermagic and signer metadata. Both DTBs passed
the HVS comparison. The original source hashes matched after reversal.

Using the original external initrd and a disposable synthetic disk on QEMU
virt, the stock kernel, trial and stock again each checked 274 module
tree files and loaded eleven modules. The wrong release was rejected.
The trial verified 34 early index files, the stock runs 20. This checks
startup and fallback logic. It does not exercise Pi firmware or physical USB.

Private M5 receipts under ~/Developer/command-build/pi-kernel-r27/spanboard.oP8sRQIB

| File | SHA-256 |
|---|---|
| verified.sum | 8139e7f88deb8f08753bd1d8ec0f6eabfefab91aad09be11db49ed91020e701d |
| k1.result/files.sha | f974c598ad5e524e21e91b992a120e4092eeb6717b6950f01316084580e7f69a |
| k1.result/kernel8.img | d12096406a1112a49f052afff0ac815caf419a1c3285a67102b5e93c2101abfb |
| k1.result/modules.tar.zst | 1a873eec6d1e7c07a87db1c3597c74cca9c9e0d4de79e70d95b7a79b3609e29a |
| Updated inner.rs | b0abb9b02db2853b2821faa31d5e20fbb2986d14b57375203557222ec4a23f44 |
| Updated switch.cpp | e9b8bae701ab8f007895e9ca082b697727aa561dc2528f23be55b328bdd2897d |

The 27,414,023-byte kernel exceeds the last known remaining boot space.
Keep Pi OS recovery, original Command files and boardup2 intact. The Pi
owner needs a separate capacity and recovery review, matched signed
modules and [hardware controls](../usb-final/README.md#physical-comparison-still-required).
Compare boardup2 and boardup3 on the same USB controller, cable, drive,
link rate, fixture and userland. Use the [read-only benchmark](../bounded-reads/README.md)
and check for transfer errors, resets and changed contents. Keep the
full stock OS comparison separate from the isolated kernel comparison.
