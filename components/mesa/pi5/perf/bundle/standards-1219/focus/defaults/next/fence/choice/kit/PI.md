# Studio upload test on the Pi 5

The regular patched player completed a 640×360 demo1 run under
borderless Gamescope on boardup3, boot 0492d1de, using the installed
Vulkan provider 8bb810b7. The original and patched runs used CPUs 0–1
at nice 15, the same X11 image settings and Adaptive Graph throughput.
Each player's actual loader, display dependency and V3DV mapping file
matched byte for byte. The [control records](current.sha) and
[candidate record](upload.sha) are relative to pi-updates.

| Run | Player | FPS | p99 ms | Worst ms | Calls / draws | Peak °C |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| afcmdstudio01 | 9857c3f2 | 544.98 | 4.645 | 10.494 | 3278 / 3278 | 53.45 |
| afcmdstudio02 | 9857c3f2 | 548.82 | 4.720 | 9.970 | 3297 / 3297 | 54.00 |
| afupload01 | 13b649c4 | 549.75 | 4.595 | 11.285 | 3295 / 3295 | 54.55 |

The candidate was 0.52% above the mean of two earlier controls. Its
worst frame took longer than either control's. One trial without order
reversal cannot establish an improvement. This workload records draws,
not worker choices. It does not establish that a staging allocation
was avoided. Keep the regular player as the control.

The candidate supervisor differed at three checks. It pinned the new
player and added explicit checks on the new manifest and the derived
launcher. The measured automatic launcher hash matched the [offline
prediction](launcher.sha). Each player and Gamescope exited zero. The
candidate recorded zero V3D faults, other kernel faults and failed CMA
allocations, automatic step_wise cooling on return and closed locks.
Recheck the operator's actual.sha and verified.sha inside each run
before interpreting command.log or command.maps. No changes to the
system driver or player selection are part of this experiment.
