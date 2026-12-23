# Patch order check

The scratch set contains the four Rusticl source files used for migration
and image limits, and the eleven V3DV files covering pipeline state and
queue submission. inputs.sha pins those source files immediately before
the changes. The Vulkan source already includes domain origin. The Rusticl
source already includes the coverage image requirements implementation.

Apply wide-interface/cl/limits.patch then features-1221/cl/migrate.patch.
Apply synchronization/vk/errors.patch, carry.patch, mixed.patch and then
features-1221/vk/points.patch. Verify the fifteen combined.sha digests,
reverse in reverse order and verify inputs.sha.

Repeat with migrate.patch before limits.patch, and points.patch before
the three Vulkan queue changes. Keep the internal ordering of queue
changes. Both orders produced byte-identical sources and both reversals
recovered all fifteen files on the M3. This verifies source composition
only. It excludes shared compiler changes and gives no build, loader,
device, or activation result.
