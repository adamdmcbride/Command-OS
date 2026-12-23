# Pi 5 kernel driver source checks

From the repository root, run the [kernel replay](../../../../../../builder/drivers/README.md).
It needs the public Linux sources at `292ac9b693fa0ccb541abb54c60a8507507ce364`
and downloads 23 files. It verifies the following changes in order.

1. Apply the [r26 board patch](../../r26/command-r26.patch) only to those paths.
2. Apply the [ten V3D backports](../../../v3d/patches/series) in order, then
   the [timeline patch](../../../v3d/0001-v3d-syncobj-timeline.patch).
   Verify the nine board and seven GPU hashes with one shared scheduler file.
3. Apply the USERPTR, [board](../board-io/board.patch) and
   [joint](../board-io/combined/joint.patch) patches. Check the seven changed
   GPU paths and copy the Rust helper into lib/command_io.rs.
4. Apply [the D0 RTC fix](rtc-d0.patch), the drivers/perf changes from
   [Ian Rogers and Dom Cobley's AXI work](https://github.com/raspberrypi/linux/pull/7671)
   adapted to r28, then the [PMIC backport](pmic.patch) of
   [Sander Speetjens' v7 series](https://lists.openwall.net/linux-kernel/2026/12/01/3183).
   Verify all 27 resulting files. The hardware monitor source matches Git
   blob `dd9ab7a7e74e7ae375333b1bda815b9509a94a1a`.
5. Reverse a separate copy back to the original 23 upstream files.

The optional [AXI device tree fragment](axi-d0.dtsi) is specific to D0
silicon and disabled. Its checksum is verified without changing any device
tree. The kernel can build the AXI monitor with CONFIG_RPI_AXI_PMU=m.
This is a source subset for reviewing the drivers. It excludes the
machine's firmware, boot selectors, signed modules and installed image.
The generic Pi image uses its own kernel.
