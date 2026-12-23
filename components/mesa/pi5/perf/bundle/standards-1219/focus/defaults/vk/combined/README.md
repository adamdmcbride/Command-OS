# Pi 5 V3DV candidate b47f8edd

The isolated driver passed the vertex regression and all five descriptor cases on the Pi. Peak FP32 scores were unchanged. This directory records the source inputs, off-board rollback rehearsal and measurements. It does not select a driver. Use the Pi owner's current inventory for any deployment.

## Recreate the candidate

Use the exact ARM64 Vulkan build of Mesa 5040b58efe5f8b3894ef58aafa6b9ea67698f25f with [the ordered three inputs](combined1.series). Apply the full de4ef02374f7 export, then [discard.patch](../static-discard/discard.patch) from 9828a113cdc and components/mesa/pi5/perf/lanes/active-lanes.patch from de9356f3405. The third input has the local M5 name packing.patch. Keep the full three files for reproduction. A worktree diff of tracked files alone omits new Mesa files.

The M5 record root is ~/Developer/command-build/command-os/work/binary1219.pHGnNBwD. Check [the build receipts](combined1.sha) and [packaging receipts](bundlepair2.sha) there. The exact recipes are combined1/display and bundlepair2/root with their respective runner wrappers. The FP32 control inputs are under ../fp32.lu73WK6t/lane1. Both guest runs completed and released their private scratch space. A trailing Mac status query used an unset directory after the first wrapper completed. A separate status check verified release.

The installed e7bd8399 control rebuilt exactly. The isolated library combined1-run.display/private.so repeated byte for byte with a reversal to e7bd8399 between builds. Its SHA-256 is b47f8edd3bfee477a213847635a464dd30dc085eacf3cea808eace6640b4f187. The vertex compiler log from the final precompile stage onwards matched the separate 75e7c8f2 control. The ordinary and discard QPU probes matched it twice. FP32 shader traces matched the standalone lane-count change for both modes. Four variants produced 96 simulated submissions with matching configurations. The 524,288 counter comparisons passed. The shim has no GPU, reports unknown parameter 4096, and cannot provide the CTS readbacks. Its failures are retained in the build receipts.

## Hardware evidence

On Command boot 343f44c7 with boardup2 the Pi owner selected the private library with loader a77b2e6d and the same 1.4.7.2 case lists. The individual vertex case passed, then all five group cases passed. The individual test occurs in the group too. Preceding smoke and local-read hardware passes belong to a different binary. This is a focused regression check.

| Record in pi-updates | QPA SHA-256 | Result |
|---|---|---|
| combinedvertex01 | bd86d159266eec853f6ff1763be876d54cff432fb70fdda71339581738a29dbf | 1/1, render activity |
| combinedgroup01 | 78004c6cf2e96e7f7f92baa687cce85298da899794a2c6a20c4bcf8b841a806b | 5/5, render and compute activity |

Both recorded clean temporary removal, zero matching kernel faults and two released locks. No general conformance result follows. Dynamic rasterizer discard and atomics feeding position still need dedicated checks.

## Offline selection and recovery

Use only the M5 bundlepair2-run.root directory with [release.sha](bundlepair2-run.root/release.sha) digest f53fecb48bf8d3015aa92ca264f9158e11cb626ba8b42fdd31c1c5df2a44c7e5. The 44,625,920-byte prefix.tar contains mesa-next-b47f8edd3bfe. The [two file differences](bundlepair2-run.root/changed) are the Vulkan library and the local ICD manifest whose absolute path points at this new prefix. Keep the old prefix, system ICD, GLVND records, Freedreno, Rusticl directory and vendor record, loader cache and environment unchanged. The seven remaining libraries and all 47 symlinks match the installed tree.

The Rust helpers compile from bundlepair2 using rustc --edition=2021 -Dwarnings -C strip=symbols -O on prefix.rs and selection.rs. Use the discovery.cpp client with headers from ../../candidate/layout and ../../../physical-gl. The Linux ARM64 selection helper needs glibc, libgcc_s and trusted sha256sum. The operator owns image identity, mount checks, locks, path and inode inventory, free space, sync and postflight. The helper alone cannot authenticate an image. Only operate on a verified, separate, offline filesystem. The checks below describe the rehearsed transaction.

1. Authenticate the four files and release digest. Require current pointing to /opt/command-os/mesa-next-de4ef02374f7, prior-de4ef02374f7 pointing to /opt/command-os/mesa-command and no pre-existing new destination or prior-b47f8edd3bfe link. Preserve the original links and inodes for recovery.
2. Extract only under the offline root's opt/command-os with root ownership and exact archive modes. Run prefix verify on the new directory, then selection prepare with the offline root as its argument. This creates the new reserve link without changing current.
3. Under the same guards, selection activate with the offline root exchanges current and prior-b47f8edd3bfe atomically. Verify both targets and inodes, original reserve and all other provider pins. Check actual state after an interruption before deciding whether to recover.
4. Run selection rollback with the offline root to exchange the two links back. Verify the original inodes, targets and providers, and synchronize the image. The inactive candidate stays in its separate directory.

The disposable Linux filesystem passed two exchanges in each direction, including rollback while the candidate library was missing. Wrong files, wrong order and replay attempts were rejected. The first rehearsal passed the default checks and correctly refused VK_DRIVER_FILES. The second retained that negative control and used a private bind mount for the prefix-local manifest. Both paths reported Vulkan 1.4.370 with cache UUID fe1b3bfd5d8c09929aae19040b02cc5b. The no-device fixture reported ray tracing and no external host memory. Recheck host import on hardware with udmabuf access. GL 4.6, ES 3.2 and Rusticl 3.1 discovery passed in the isolated fixture. The numbers above do not prove physical rollback.

## Timing replay

[Filtered rows](joined-metrics/timing.sha) contain only the numeric PAIR, GFLOPS, csd and cache_clean records from each verified log/out. In joined-metrics, check timing.sha, build timing.cpp with a C++17 compiler and run it with stackrpi03.txt stackcmd02.txt combinedspeed01.txt in that order. Compare with [metrics](joined-metrics/metrics). Five malformed inputs were rejected. Each workload includes 6 processes × 6 pairs × 2 dispatches. Warm medians omit the first pair per process. Peak GFLOPS uses the faster variant per the original scoring formula.

| Platform | Scalar / vec4 GFLOPS | Scalar warm single / dual ms | Scalar / vec4 µs outside compute per dispatch |
|---|---|---|---|
| Pi OS | 7.96 / 8.16 | 8.403 / 4.228 | 83.81 / 94.82 |
| Command e7bd8399 | 7.73 / 8.11 | 8.928 / 4.353 | 78.40 / 79.93 |
| Command b47f8edd | 7.73 / 8.11 | 8.969 / 4.352 | 77.18 / 79.66 |

The combined build removes 39 instructions from each of four FP32 programs. The aggregate scores did not improve. The warm single-chain scalar median increased by about 0.46% in this comparison. The combined elapsed time outside compute accounting was 1.15% scalar and 0.48% vec4. Subtracting aggregate compute engine time from submitted wall time is a residual that includes other work and measurement differences. It does not isolate queue latency. Cache clean counters are shown separately. Stock Pi OS has larger residuals and faster compute. Check active lane packing, shader schedules and measured GPU clocks before attributing a cause. Studio requires its own frame profiling.

## Installation follow-up

The Pi coordinator's b3activate01 and b3verify01 recorded the selector exchange and verified the new prefix. The prior de4ef02374f7 prefix remains reserved for rollback. The confirm3a receipt identified Command boot c695a882 on 7.4.0-rc6-command-pi5-r28-boardup3, a verified module tree, and KWin mappings of Gallium, GBM and EGL from mesa-next-b47f8edd3bfe. Physical recovery to the earlier selector was not exercised.

The [four-run comparison](joined-metrics/metrics4) adds stackcmd03.txt as the last argument to the same reader. The stackcmd03 operator record on this boot identifies b47f8edd and the ab5faeca loader. Across the 144 dispatches the medians were again 7.73 scalar and 8.11 vec4 GFLOPS. The warm scalar single and dual medians were 8.969 and 4.351 ms. Residuals were 77.53 and 81.81 µs per dispatch for scalar and vec4. The boot change did not resolve the measured throughput difference. The five descriptor tests above used the same library on boardup2. The boardup3 compute check does not substitute for those tests, host-memory import, RT workloads or full conformance on the new kernel.
