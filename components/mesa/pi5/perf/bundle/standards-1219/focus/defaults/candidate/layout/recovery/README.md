# Boardup2 desktop selection and recovery

## Physical results from the Pi coordinator

The [nine receipt digests](pi.sha256) are relative to the coordinator's private command-build/pi-updates directory on the M3. Each actual.sha checks eleven local records. Private device logs stay there. Check both levels and the return codes. A matching digest preserves the failed first query along with the successes.

Boot 3784d4e4 used read-only projections. query01 returned the expected desktop and ES profiles, then stopped on the GPUVis tracing warning after Vulkan discovery. query02 found Rusticl. query03 exposed only the Broadcom manifest, with a clean Vulkan result. Leave other installed ICDs intact. The warning's exact producer was not established.

The comparison of query03 and query04 matters for host memory. The latter exposed /dev/udmabuf to the same user with its existing permissions. Both reported the same cache UUID and ray tracing. Host import changed from absent to present. The M5 export patch de4ef02374f7 adds GPU-cached type 2 only when opening the node succeeds. The USERPTR probe checks the type, cache operations and page alignment before requesting kernel parameter 256. Without the node, absence of the extension says nothing about that parameter.

The operator then returned to Pi OS. activate01 exchanged the graphics links and atomically published a complete new OpenCL directory. readback01 verified the previous libraries, vendor record and unchanged linker cache. Current link inode 1183921 selects mesa-next-de4ef02374f7. The original inode 1184074 remains at graphics/prior-de4ef02374f7. The installed OpenCL tree has **no compute helper receipt**. Do not pass it to compute rollback.

Boot 759628fe ran 7.4.0-rc6-command-pi5-r28-boardup2. confirm02 succeeded. default01 used fresh processes with empty selection environment and the shader cache disabled. It used the installed vendor files. No tracing warning was recorded on this boot. clients01 rechecked the desktop library paths.

| API | Observed on default01 |
| --- | --- |
| OpenGL | 4.6 core, GLSL 4.60 |
| OpenGL ES | 3.2, GLSL ES 3.20 |
| Vulkan | 1.4.370, RT and external host memory advertised, UUID cb73a534da1192990577dedb985f9ff6 |
| OpenCL | Rusticl 3.1, V3D GPU, compiler available |

KWin mapped the candidate Gallium, EGL and GBM libraries. Free CMA was 498316 KiB at closure. The checks establish provider selection and discovery. They do not demonstrate an imported-page transfer, ray workload, OpenCL dispatch, game compatibility, full conformance or a permanent change to the normal boot target.

## Isolated M5 tests

The ARM64 guest had no DRM device. The operator sequence was replayed on a synthetic root with the archived original prefix, the candidate graphics tree, compute package and vendor record. Five stop points covered the graphics exchange, temporary OpenCL directory, vendors directory, checked record and publication. Each simulated return restored the previous graphics inode and link target and removed the test vendor tree. This exercises the filesystem logic only. It does not simulate loss of storage power.

## Optional independent compute transaction

Build compute.rs beside compute.sha256 using rustc --edition=2021 -Dwarnings -C strip=symbols -O compute.rs -o compute on the matched ARM64 guest. It needs libc, libgcc_s and /usr/bin/sha256sum. It is a separate maintenance tool, never part of a runtime prefix.

For a new authorized offline operation the caller must authenticate the image, expected partition and mount, verify no nested mounts, require exclusive writer and boot custody, and capture the original inventory. The tool rejects the host filesystem. Keep its output off the image.

1. Run `compute prepare ROOT` only for a fresh selection. It validates all nine objects and stages the first missing component under opt/command-os/.rusticl-de4ef02374f7.pending. Save its one-line inode receipt externally before activation.
2. Run `compute activate ROOT RECEIPT` only after verifying the prior state again. It rechecks providers and publishes the staged component with renameat2 and RENAME_NOREPLACE. Verify the resulting record, actual loaded providers and compute workload independently.
3. Run `compute rollback ROOT RECEIPT` only for that transaction. It can restore the original absence with a damaged library. It requires the matching component, inode chain, modes, contents and vendor inventory. The pending component remains for inspection. The original parent directories are retained.
4. After an interruption, inspect both locations and the saved receipt before taking any action. If preparation failed before the receipt was recorded, leave the staged object for manual reconciliation. Do not infer the previous state from a matching filename or retry blindly. Neither helper changes firmware or the linker cache.

## Workload checks still open

Use the Pi coordinator for each separately reviewed physical check. The default discovery run disabled the shader cache. clinfo enumerated Rusticl on V3D and vulkaninfo reported V3DV headlessly. Neither exercised presentation, caching across driver changes or an application with its own driver path.

* For [host transfers](../../../runtime/host/README.md), review the exact kernel and client ABI before use. The physical client requires a separate stage and ordinary access to udmabuf. Check the 655,360 bytes against the CPU oracle, original and logical TFU clients, 31 clean reset samples, fences and [independent transfer reader](../../../runtime/followup/transfer/README.md). Check the binary identity again. The earlier tested driver differs from e7bd8399.
* The [isolated test package](../trial.sha256) contains the ray client in command-clear40. It has no host client. Keep the two separate. For rays verify the [reference](../../../runtime/README.md), 7,680 bytes including 320 hits and 320 misses plus 1,280 guards.
* Check Rusticl with the four-queue, ten-dispatch workload including its 80 guard values. Check the desktop stencil client with 121 draws and 30,976 pixels. ES requires a separate rendering test.
* The private clients pin temporary providers. Record results against those objects only. A fresh standard application with no overrides must also bind the installed objects for a default workload result. Check GPU activity and output together, and close each trial with its own reset, kernel, memory, thermal and cleanup evidence.

## Reproduction

The [M5 hashes](m5.sha256) are relative to command-build/command-os/work/binary1219.pHGnNBwD. clselect1, 2, 4 and 5 stopped before the guest job because of the memory check inherited from the large build. clselect3 completed with 27 refusals. The final clselect6 small job used a 3 GiB availability check, a 1280 MiB memory ceiling, no swap and a 980 MiB temporary workspace. Its two Rust builds matched. The operator's existing graphics helper rebuilt byte for byte. All mounts were removed and the guest remained running.

The clselect6/root fixture tested missing OpenCL, missing vendors and an empty vendors directory. Each path restored the original parent inodes even after losing the provider. All 36 refusal checks passed, including wrong provider bytes, extra inventory, an unexpected hard link, altered contents, replaced inode, invalid mode, stale receipt and wrong order. The separate compute binary digest is 569b2803eebc5a7e6cbd44aaf53d263734c1c2ba78449c88b4c646dcd6162e21. Never substitute it for the graphics selector.

The subsequent Studio 0.5.1 window opened. Its exported starter failed the Forward+ varying check (17 requested, 16 supported) and timed out. The explicit Vulkan run was skipped. The physical log SHA-256 is d654591b244ff12843455d8f3f15324d0d0fd84f09b240601f5edbd73e63ae04. This remains a separate application regression. The optional re-spirv optimizer rejects OpTypeRayQueryKHR and leaves the original module for Vulkan. This warning alone cannot identify a driver fault.
